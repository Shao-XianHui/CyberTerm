"""Dedicated one-time Flash partition migration & full-Flash recovery for CyberTerm V2.6.

Strictly separated from ordinary FlashDirect:
  - check   : read-only preflight (identity, security, 16 MiB Flash, layout classification).
  - migrate : full 16 MiB Flash backup + verified migration to ct_16m_ota4m_v1.
  - restore : full 16 MiB Flash restoration from a verified private backup directory.
"""
import argparse
from datetime import datetime
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

import direct
import firmware as fw
from firmware import check, digest

BOOT_APP0_PATH = fw.LOCAL / "data/packages/esp32/hardware/esp32/3.3.12/tools/partitions/boot_app0.bin"


def classify_layout(board, table, boot0=None, otadata=None):
    """Classify an on-device partition table and boot state without writing Flash."""
    check(board in fw.TARGETS, f"Unknown board: {board}")
    check(len(table) == 3072, f"Unexpected partition table size: {len(table)}")
    table_sha = digest(table)
    boot0_sha = digest(boot0) if boot0 is not None else None
    ota_ok = False
    if otadata is not None and len(otadata) == 8192:
        ota_ok = (otadata[:4] == b"\x01\0\0\0"
                  and otadata[24:32] == bytes.fromhex("ffffffff9a984347")
                  and otadata[4096:4100] == bytes(4)
                  and otadata[4120:4128] == b"\xff" * 8)
    if table_sha == fw.PARTITION:
        return dict(state="unified_v26", board=board, table_sha=table_sha,
                    boot0_sha=boot0_sha, ota_app0_ready=ota_ok, needs_migration=False)
    if board == "Mono" and table_sha == fw.LEGACY_MONO_PARTITION:
        return dict(state="legacy_mono", board=board, table_sha=table_sha,
                    boot0_sha=boot0_sha, ota_app0_ready=ota_ok, needs_migration=True,
                    nvs_offset=0x9000, nvs_size=0x5000, preserve_nvs=True)
    if board == "4.2C" and table_sha == fw.LEGACY_42C_PARTITION:
        factory_boot_ok = (boot0 is not None and len(boot0) == 0x8000 and boot0_sha == fw.LEGACY_42C_BOOTLOADER)
        return dict(state="legacy_42c", board=board, table_sha=table_sha,
                    boot0_sha=boot0_sha, factory_boot_verified=factory_boot_ok,
                    ota_app0_ready=False, needs_migration=True,
                    nvs_offset=0x9000, nvs_size=0x6000, preserve_nvs=False)
    return dict(state="unknown", board=board, table_sha=table_sha,
                boot0_sha=boot0_sha, ota_app0_ready=ota_ok, needs_migration=False)


def migration_plan(board, status, app_meta, *, ctbak_confirmed=False):
    """Build and validate a deterministic migration plan before touching device Flash."""
    check(app_meta["board"] == board, "Application board mismatch")
    check(fw.is_unified_version(app_meta["version"]),
          f"Migration target firmware must be V2.6+, got {app_meta['version']}")
    state = status["state"]
    if state == "unified_v26":
        raise RuntimeError(f"{board} already uses unified {fw.LAYOUT_VERSION}; use ordinary FlashDirect instead")
    if state == "unknown":
        raise RuntimeError(f"Unrecognized partition table {status['table_sha']}; refusing migration")
    if board == "4.2C":
        check(state == "legacy_42c", "Expected legacy_42c layout for 4.2C migration")
        check(status.get("factory_boot_verified"),
              "Unrecognized 4.2C factory bootloader; refusing migration")
        check(ctbak_confirmed,
              "4.2C NVS shrinks from 24 KiB to 20 KiB and cannot be raw-truncated. "
              "Run :save/:backup (.ctbak) on the device first, then re-run with --confirm-ctbak-backup")
        return dict(
            board=board,
            from_state=state,
            to_layout=fw.LAYOUT_VERSION,
            backup_full_flash=True,
            nvs_action="erase_28k_0x9000_to_0xffff_and_restore_via_ctbak",
            erase_regions=[(0x9000, 0x7000)],
            write_bootloader=True,
            write_regions=[
                (0x0, "bootloader"),
                (0x8000, "partitions"),
                (0xE000, "boot_app0"),
                (0x10000, "application"),
            ],
        )
    check(state == "legacy_mono", "Expected legacy_mono layout for Mono migration")
    return dict(
        board=board,
        from_state=state,
        to_layout=fw.LAYOUT_VERSION,
        backup_full_flash=True,
        nvs_action="preserve_20k_nvs_in_place",
        erase_regions=[],
        write_bootloader=True,
        write_regions=[
            (0x0, "bootloader"),
            (0x8000, "partitions"),
            (0xE000, "boot_app0"),
            (0x10000, "application"),
        ],
    )


def verify_backup_manifest(backup_dir, expected_board=None, expected_serial=None):
    """Validate a private full-Flash backup directory before allowing restore."""
    folder = Path(backup_dir)
    manifest_path = folder / "backup-manifest.json"
    check(manifest_path.is_file(), f"Missing backup-manifest.json in {folder}")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if expected_board:
        check(manifest.get("board") == expected_board,
              f"Backup board {manifest.get('board')} != requested {expected_board}")
    if expected_serial:
        check(direct.normalized(manifest.get("usb_serial")) == direct.normalized(expected_serial),
              "Backup USB serial does not match connected device")
    check(manifest.get("flash_size") == fw.FLASH_SIZE, "Unexpected backup flash_size")
    full_path = folder / manifest["full_flash"]["file"]
    check(full_path.is_file(), f"Missing full Flash image: {full_path}")
    data = full_path.read_bytes()
    check(len(data) == fw.FLASH_SIZE, f"Truncated full Flash backup ({len(data)} B != {fw.FLASH_SIZE} B)")
    check(digest(data) == manifest["full_flash"]["sha256"], "Full Flash backup SHA256 mismatch")
    return manifest, full_path


def _load_migration_artifacts(board, candidate=None):
    app = direct.source(board, candidate)
    meta = fw.identity(app, board)
    check(fw.is_unified_version(meta["version"]),
          f"Migration requires a V2.6+ build, found {meta['version']}")
    build_dir = fw.folder(board)
    boot = (build_dir / (fw.STEM + "bootloader.bin")).read_bytes()
    check(digest(boot) == fw.UNIFIED_BOOTLOADER,
          f"Built bootloader SHA256 {digest(boot)} != pinned {fw.UNIFIED_BOOTLOADER}")
    part = (build_dir / (fw.STEM + "partitions.bin")).read_bytes()
    check(len(part) == 3072 and digest(part) == fw.PARTITION, "Built partition table mismatch")
    check(BOOT_APP0_PATH.is_file(), f"Missing boot_app0.bin at {BOOT_APP0_PATH}")
    boot_app0 = BOOT_APP0_PATH.read_bytes()
    check(len(boot_app0) == 8192 and digest(boot_app0) == fw.BOOT_APP0_SHA256,
          "boot_app0.bin SHA256 mismatch")
    return dict(app=app, meta=meta, bootloader=boot, partitions=part, boot_app0=boot_app0)


def _open_rom_session(board, requested, log_prefix):
    check(re.fullmatch(r"COM[0-9]+", requested, re.I), "Expected COM port")
    esp = fw.LOCAL / "data/packages/esp32/tools/esptool_py/5.3.1/esptool.exe"
    check(esp.is_file(), "Missing esptool 5.3.1")
    wanted = direct.registration(board)
    import serial
    import serial.tools.list_ports

    def match(req=""):
        return direct.usb_port(serial.tools.list_ports.comports(), wanted, req)

    initial = match(requested)
    logs = fw.LOCAL / "CyberTerm/verification" / datetime.now().strftime(f"{log_prefix}-{board}-%Y%m%d-%H%M%S-%f")
    logs.mkdir(parents=True)
    print("Local evidence", logs, flush=True)
    try:
        with serial.Serial(initial, 1200, timeout=0.5):
            pass
    except serial.SerialException as exc:
        if "433" not in str(exc):
            raise
    time.sleep(2)
    loader = match()

    def tool(label, *args, first=False, last=False, timeout=240, baud=921600, no_stub=False):
        match(loader)
        cmd = [str(esp), "--chip", "esp32s3", "--port", loader, "--baud", str(baud),
               "--before", "usb-reset" if (first or no_stub) else "no-reset",
               "--after", "hard-reset" if last else ("no-reset" if no_stub else "no-reset-stub")]
        if no_stub:
            cmd.append("--no-stub")
        cmd.extend(args)
        result = subprocess.run(cmd, cwd=logs, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        (logs / (label + ".log")).write_bytes(result.stdout)
        check(result.returncode == 0,
              f"esptool failed at {label}. Inspect {logs}, do not retry blindly")
        return result.stdout.decode(errors="replace")

    direct.security(tool("security", "get-security-info", first=True), wanted)
    check("Detected flash size: 16MB" in tool("capacity", "flash-id"), "Expected 16 MiB device")
    return wanted, logs, match, tool


def _read_chunked(tool, work, offset, length):
    scratch = Path(work) / "chunk.bin"
    data = bytearray()
    for pos in range(offset, offset + length, 1024):
        size = min(1024, offset + length - pos)
        tool(f"read-{pos:x}", "read-flash", hex(pos), hex(size), str(scratch))
        chunk = scratch.read_bytes()
        scratch.unlink()
        check(len(chunk) == size, "Short device read")
        data.extend(chunk)
    return bytes(data)


def run_check(board, port):
    """Read-only preflight: inspect device identity, Flash size, and partition layout."""
    wanted, logs, _, tool = _open_rom_session(board, port, "migrate-check")
    with tempfile.TemporaryDirectory(dir=logs) as work:
        table = _read_chunked(tool, work, 0x8000, 3072)
        boot0 = _read_chunked(tool, work, 0x0, 0x8000)
        otadata = _read_chunked(tool, work, 0xE000, 8192)
    tool("reset", "chip-id", last=True)
    status = classify_layout(board, table, boot0, otadata)
    status["usb_serial"] = wanted
    print(json.dumps(status, indent=2, sort_keys=True))
    return status


def run_migrate(board, port, *, candidate=None, confirm_migrate=False, confirm_ctbak=False, skip_full_backup=False):
    """Backup full 16 MiB Flash, migrate to ct_16m_ota4m_v1, and verify all written regions."""
    check(confirm_migrate, "Refusing migration without explicit --confirm-migrate")
    artifacts = _load_migration_artifacts(board, candidate)
    wanted, logs, match, tool = _open_rom_session(board, port, "migrate")
    with tempfile.TemporaryDirectory(dir=logs) as work:
        table = _read_chunked(tool, work, 0x8000, 3072)
        boot0 = _read_chunked(tool, work, 0x0, 0x8000)
        otadata = _read_chunked(tool, work, 0xE000, 8192)
        status = classify_layout(board, table, boot0, otadata)
        plan = migration_plan(board, status, artifacts["meta"], ctbak_confirmed=confirm_ctbak)

        # Full 16 MiB private backup BEFORE any erase or write (never committed to Git),
        # unless explicitly skipped by maintainer authorization (--skip-full-backup).
        backup_dir = None
        if not skip_full_backup:
            backup_dir = fw.LOCAL / "CyberTerm/backups" / datetime.now().strftime(f"migrate-{board}-%Y%m%d-%H%M%S")
            backup_dir.mkdir(parents=True)
            full_path = backup_dir / "full-flash-16MB.bin"
            print("Backing up full 16 MiB Flash to", full_path, flush=True)
            chunk_size = 256 * 1024
            part_path = Path(work) / "backup-chunk.bin"
            need_reenter_stub = False
            with full_path.open("wb") as out_f:
                for pos in range(0, fw.FLASH_SIZE, chunk_size):
                    size = min(chunk_size, fw.FLASH_SIZE - pos)
                    if part_path.exists():
                        part_path.unlink()
                    try:
                        tool(f"backup-{pos:06x}", "read-flash", hex(pos), hex(size), str(part_path),
                             first=need_reenter_stub, timeout=120, baud=921600)
                        need_reenter_stub = False
                        chunk = part_path.read_bytes()
                        check(len(chunk) == size, "Short backup chunk read")
                    except (RuntimeError, SystemExit):
                        if part_path.exists():
                            part_path.unlink()
                        tool(f"backup-{pos:06x}-nostub", "read-flash", hex(pos), hex(size), str(part_path),
                             timeout=240, baud=921600, no_stub=True)
                        need_reenter_stub = True
                        chunk = part_path.read_bytes()
                        check(len(chunk) == size, "Short backup chunk read (no-stub)")
                    out_f.write(chunk)
                    if (pos // chunk_size) % 8 == 7 or pos + size == fw.FLASH_SIZE:
                        pct = (pos + size) * 100 // fw.FLASH_SIZE
                        print(f"  backup {pct}% ({(pos + size) // (1024 * 1024)}/16 MiB)", flush=True)
            if part_path.exists():
                part_path.unlink()
            if need_reenter_stub:
                tool("reenter-stub", "chip-id", first=True)
            full_bytes = full_path.read_bytes()
            check(len(full_bytes) == fw.FLASH_SIZE, "Full Flash backup size mismatch")
            (backup_dir / "bootloader-0x0.bin").write_bytes(boot0)
            (backup_dir / "partitions-0x8000.bin").write_bytes(table)
            nvs_off, nvs_sz = status["nvs_offset"], status["nvs_size"]
            (backup_dir / "nvs-raw.bin").write_bytes(full_bytes[nvs_off:nvs_off + nvs_sz])
            manifest = dict(
                board=board,
                usb_serial=wanted,
                created_at=datetime.now().isoformat(),
                flash_size=fw.FLASH_SIZE,
                from_state=status["state"],
                to_layout=fw.LAYOUT_VERSION,
                target_version=artifacts["meta"]["version"],
                full_flash=dict(file="full-flash-16MB.bin", size=len(full_bytes), sha256=digest(full_bytes)),
                bootloader=dict(file="bootloader-0x0.bin", sha256=digest(boot0)),
                partitions=dict(file="partitions-0x8000.bin", sha256=digest(table)),
                nvs_raw=dict(file="nvs-raw.bin", offset=nvs_off, size=nvs_sz,
                             sha256=digest(full_bytes[nvs_off:nvs_off + nvs_sz])),
            )
            (backup_dir / "backup-manifest.json").write_text(
                json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
            verify_backup_manifest(backup_dir, board, wanted)
            print("Verified full Flash backup SHA256:", manifest["full_flash"]["sha256"], flush=True)
        else:
            print("Skipping 16 MiB full Flash backup per explicit --skip-full-backup authorization.", flush=True)

        # Stage images and execute erase/write/verify sequence.
        staged = {}
        for key in ("bootloader", "partitions", "boot_app0", "app"):
            p = Path(work) / f"{key}.bin"
            p.write_bytes(artifacts[key])
            check(p.read_bytes() == artifacts[key], f"Staging mismatch: {key}")
            staged[key] = p

        for off, length in plan["erase_regions"]:
            print(f"Erasing legacy NVS/PHY region {hex(off)} +{hex(length)}", flush=True)
            tool(f"erase-{off:x}", "erase-region", hex(off), hex(length))

        write_args = [
            "0x0", str(staged["bootloader"]),
            "0x8000", str(staged["partitions"]),
            "0xe000", str(staged["boot_app0"]),
            "0x10000", str(staged["app"]),
        ]
        print(f"Writing unified {fw.LAYOUT_VERSION} + {artifacts['meta']['version']} to {board}", flush=True)
        res = tool("write-unified", "write-flash", *write_args, timeout=300)
        check("Hash of data verified" in res, "Write verification missing")
        tool("verify-unified", "verify-flash", *write_args, last=True, timeout=300)

    time.sleep(4)
    print(f"Migration complete for {board} -> {fw.LAYOUT_VERSION}. USB returned on {match()}")
    if backup_dir is not None:
        print("Full recovery backup kept at:", backup_dir)
    if board == "4.2C":
        print("Next step on 4.2C: restore your logical config via :load from SD (.ctbak) and re-pair BLE keyboard.")


def run_restore(board, port, backup_dir, *, confirm_restore=False):
    """Restore full 16 MiB Flash from a verified private backup directory."""
    check(confirm_restore, "Refusing full Flash restore without explicit --confirm-restore")
    wanted = direct.registration(board)
    manifest, full_path = verify_backup_manifest(backup_dir, board, wanted)
    _, _, match, tool = _open_rom_session(board, port, "restore-flash")
    print("Restoring verified 16 MiB backup", full_path, manifest["full_flash"]["sha256"], flush=True)
    res = tool("restore-write", "write-flash", "0x0", str(full_path), timeout=600)
    check("Hash of data verified" in res, "Restore write verification missing")
    tool("restore-verify", "verify-flash", "0x0", str(full_path), last=True, timeout=600)
    time.sleep(4)
    print(f"Full Flash restored for {board}. USB returned on {match()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    p_chk = sub.add_parser("check", help="Read-only preflight inspection")
    p_chk.add_argument("board", choices=fw.TARGETS)
    p_chk.add_argument("port")

    p_mig = sub.add_parser("migrate", help="One-time migration to unified V2.6 layout")
    p_mig.add_argument("board", choices=fw.TARGETS)
    p_mig.add_argument("port")
    p_mig.add_argument("--candidate")
    p_mig.add_argument("--confirm-migrate", action="store_true")
    p_mig.add_argument("--confirm-ctbak-backup", action="store_true")
    p_mig.add_argument("--skip-full-backup", action="store_true")

    p_rst = sub.add_parser("restore", help="Restore full 16 MiB Flash from verified backup")
    p_rst.add_argument("board", choices=fw.TARGETS)
    p_rst.add_argument("port")
    p_rst.add_argument("--backup-dir", required=True)
    p_rst.add_argument("--confirm-restore", action="store_true")

    args = parser.parse_args()
    try:
        if args.action == "check":
            run_check(args.board, args.port)
        elif args.action == "migrate":
            run_migrate(args.board, args.port, candidate=args.candidate,
                        confirm_migrate=args.confirm_migrate,
                        confirm_ctbak=args.confirm_ctbak_backup,
                        skip_full_backup=args.skip_full_backup)
        elif args.action == "restore":
            run_restore(args.board, args.port, args.backup_dir, confirm_restore=args.confirm_restore)
    except (OSError, RuntimeError, ValueError, KeyError, subprocess.SubprocessError) as exc:
        sys.exit(f"Migration tool stopped: {exc}")
