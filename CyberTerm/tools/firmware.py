"""Offline checks shared by compile, plan, migrate, release and device operations."""
import argparse
from functools import reduce
import hashlib
import json
from operator import xor
from pathlib import Path
import re
import struct
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
LOCAL = ROOT / ".cyberterm"
FLASH_SIZE = 16 * 1024**2
LEGACY_APP = 3 * 1024**2
APP = 4 * 1024**2
LAYOUT_VERSION = "ct_16m_ota4m_v1"
PARTITIONS_CSV = ROOT / "CyberTerm/firmware/CyberTerm/partitions.csv"
PARTITION = "fa6af7e15a821c0a02e7652837367638dce3574475e03b625c08ab6014457600"
LEGACY_MONO_PARTITION = "ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9"
LEGACY_42C_PARTITION = "4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9"
LEGACY_42C_BOOTLOADER = "8d43366a78d2b1dda31a27dd18c7b59af95e40520006ff3a12460bcdd031100c"
UNIFIED_BOOTLOADER = "84bb365666003b051f564d04380d0cf5d9d85c420ddafe9fc863071b49e49bfc"
BOOT_APP0_SHA256 = "f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0"
STEM = "CyberTerm.ino."
TARGETS = {
    "Mono": ("CyberTerm", "CT_RLCD_MONO", "FlashSize=16M,PSRAM=opi,FlashMode=qio,PartitionScheme=custom"),
    "4.2C": ("CyberTerm-4.2C", "CT_RLCD_42C", "FlashSize=16M,PSRAM=opi,FlashMode=qio,PartitionScheme=custom"),
}
TAG = b"CTFW1|"
IDENTITY = re.compile(rb"CTFW1\|(V[0-9]+\.[0-9]+(?:\.[0-9]+)?(?:-dev)?)\|(Mono|4\.2C)\|([0-9a-f]{40}|unknown)\|([01])\|([01])([01])([01])?([01])?\x00")

_PART_TYPES = {"app": 0x00, "data": 0x01}
_PART_SUBTYPES = {
    0x00: {"factory": 0x00, **{f"ota_{i}": 0x10 + i for i in range(16)}, "test": 0x20},
    0x01: {"ota": 0x00, "phy": 0x01, "nvs": 0x02, "coredump": 0x03, "nvs_keys": 0x04,
           "efuse": 0x05, "undefined": 0x06, "esphttpd": 0x80, "fat": 0x81, "spiffs": 0x82, "littlefs": 0x83},
}


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def version_tuple(version):
    m = re.fullmatch(r"V(0|[1-9]\d*)\.(0|[1-9]\d*)(?:\.(0|[1-9]\d*))?(?:-dev)?", version or "", re.ASCII)
    check(m is not None, f"Invalid firmware version: {version}")
    return int(m[1]), int(m[2]), int(m[3] or 0)


def is_unified_version(version):
    return version_tuple(version) >= (2, 6, 0)


def expected_capacity(version):
    return APP if is_unified_version(version) else LEGACY_APP


def expected_partition(board, version):
    if is_unified_version(version):
        return PARTITION
    return {"Mono": LEGACY_MONO_PARTITION, "4.2C": LEGACY_42C_PARTITION}[board]


def _parse_size(token):
    token = token.strip()
    if token.lower().startswith("0x"):
        return int(token, 16)
    mult = 1
    if token[-1:] in ("K", "k"):
        mult, token = 1024, token[:-1]
    elif token[-1:] in ("M", "m"):
        mult, token = 1024 * 1024, token[:-1]
    return int(token, 10) * mult


def parse_partitions_csv(path=PARTITIONS_CSV):
    """Parse and validate an ESP-IDF CSV partition table."""
    entries = []
    for raw in Path(path).read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        cols = [c.strip() for c in line.split(",")]
        check(len(cols) >= 5, f"Malformed partition CSV row: {raw}")
        name, ptype_s, sub_s, off_s, size_s = cols[:5]
        flags_s = cols[5] if len(cols) > 5 else ""
        check(0 < len(name.encode("ascii")) <= 16, f"Invalid partition name: {name}")
        ptype = _PART_TYPES[ptype_s] if ptype_s in _PART_TYPES else _parse_size(ptype_s)
        sub_map = _PART_SUBTYPES.get(ptype, {})
        subtype = sub_map[sub_s] if sub_s in sub_map else _parse_size(sub_s)
        offset = _parse_size(off_s)
        size = _parse_size(size_s)
        flags = 1 if flags_s == "encrypted" else (_parse_size(flags_s) if flags_s else 0)
        check(offset >= 0x9000 and size > 0 and offset + size <= FLASH_SIZE,
              f"Partition {name} out of 16 MiB Flash bounds")
        check(offset % 0x1000 == 0 and size % 0x1000 == 0, f"Partition {name} not 4 KiB aligned")
        if ptype == 0x00:
            check(offset % 0x10000 == 0 and size % 0x10000 == 0, f"App partition {name} not 64 KiB aligned")
        entries.append(dict(name=name, type=ptype, subtype=subtype, offset=offset, size=size, flags=flags))
    check(len(entries) > 0, "Empty partition CSV")
    ordered = sorted(entries, key=lambda e: e["offset"])
    for prev, cur in zip(ordered, ordered[1:]):
        check(prev["offset"] + prev["size"] <= cur["offset"],
              f"Partition overlap: {prev['name']} and {cur['name']}")
    return entries


def compile_partitions_csv(path=PARTITIONS_CSV):
    """Build the exact 3072-byte ESP-IDF binary partition table + MD5 footer."""
    entries = parse_partitions_csv(path)
    body = bytearray()
    for e in entries:
        label = e["name"].encode("ascii")
        body.extend(struct.pack("<HBBII16sI", 0x50AA, e["type"], e["subtype"],
                                e["offset"], e["size"], label, e["flags"]))
    md5 = hashlib.md5(body).digest()
    body.extend(b"\xEB\xEB" + b"\xFF" * 14 + md5)
    check(len(body) <= 3072, "Partition table exceeds 3072 B")
    body.extend(b"\xFF" * (3072 - len(body)))
    return bytes(body)


def config(board):
    directory, flag, options = TARGETS[board]
    return dict(directory=directory, flag=flag,
                fqbn="esp32:esp32:esp32s3:" + options + ",USBMode=default,CDCOnBoot=cdc",
                capacity=APP, layout=LAYOUT_VERSION, partition=PARTITION)


def folder(board):
    return LOCAL / "build" / TARGETS[board][0]


def revision():
    def git(*args):
        return subprocess.check_output(["git", "-C", str(ROOT), *args], stderr=subprocess.DEVNULL).strip()
    try:
        return git("rev-parse", "HEAD").decode(), bool(git("status", "--porcelain"))
    except (OSError, subprocess.CalledProcessError):
        return "unknown", True


def identity(app, board):
    """Read only a complete tag in the application's mapped DROM segment."""
    check(208 < len(app) <= APP and app[0] == 0xe9 and 0 < app[1] <= 16
          and app[12:14] == b"\x09\x00" and app[23] == 1
          and app[32:36] == b"\x32\x54\xcd\xab", "Not an ESP32-S3 application")
    check(hashlib.sha256(app[:-32]).digest() == app[-32:], "Bad application SHA256")
    offset, checksum = 24, 0xef
    match = None
    for index in range(app[1]):
        check(offset+8 <= len(app)-32, "Truncated segment")
        address, size = struct.unpack_from("<II", app, offset)
        offset += 8
        check(offset+size <= len(app)-32, "Bad segment length")
        data = app[offset:offset+size]
        checksum = reduce(xor, data, checksum)
        if index == 0:
            check(0x3c000000 <= address < 0x3e000000, "Missing DROM")
            match = IDENTITY.search(data)
        offset += size
    check((offset | 15) == len(app)-33 and app[-33] == checksum, "Bad segment checksum")
    check(match and app.count(TAG) == 1, "Missing, malformed or duplicate firmware identity")
    version, actual, commit, dirty, ping, scp, sshd, tunnel = [s.decode() if s is not None else None for s in match.groups()]
    check(actual == board, "Firmware target mismatch")
    check(len(app) <= expected_capacity(version), "Application exceeds partition capacity")
    feats = {"CT_FEATURE_PING": int(ping), "CT_FEATURE_SCP": int(scp)}
    if sshd is not None:
        feats["CT_FEATURE_SSHD"] = int(sshd)
    if tunnel is not None:
        feats["CT_FEATURE_TUNNEL"] = int(tunnel)
    return dict(board=actual, version=version, commit=commit, dirty=dirty=="1", features=feats)


def _parse_build_props(raw):
    props = {}
    for item in (raw or "").split(","):
        if "=" in item:
            k, v = item.split("=", 1)
            props[k.strip()] = v.strip()
    return props


def inspect(directory, board, *, study=False):
    app = (directory / (STEM+"bin")).read_bytes()
    meta = identity(app, board)
    opts = json.loads((directory/"build.options.json").read_text(encoding="utf8"))
    target = config(board)
    check(opts["fqbn"] == target["fqbn"], "Unexpected board FQBN")
    props = _parse_build_props(opts.get("customBuildProperties", ""))
    flags = props.get("compiler.cpp.extra_flags", "").split()
    check([f for f in flags if f.startswith("-DCT_SSH_STUDY")] ==
          (["-DCT_SSH_STUDY=1"] if study else []), "SSH study cannot be used as application firmware")
    has_build_info = "-DCT_USE_BUILD_INFO=1" in flags
    has_legacy_git = ("-DCT_GIT_REV=" + meta["commit"] in flags
                      and "-DCT_GIT_DIRTY=" + str(int(meta["dirty"])) in flags)
    check([f for f in flags if f.startswith("-DCT_RLCD_")] == ["-D"+target["flag"]+"=1"]
          and (has_build_info or has_legacy_git)
          and "-DCT_USE_RESOLVED_FEATURES=1" in flags, "Build flags mismatch")
    check(props.get("upload.maximum_size") == str(APP), "Unexpected upload.maximum_size property")
    args = (directory/"flash_args").read_text().split()
    check(args[-2:] == ["0x10000", STEM+"bin"], "Unexpected app offset or file")
    part = (directory/(STEM+"partitions.bin")).read_bytes()
    check(len(part)==3072 and digest(part)==PARTITION, "Unexpected partition layout")
    if PARTITIONS_CSV.is_file():
        check(part == compile_partitions_csv(PARTITIONS_CSV), "Built partition table differs from partitions.csv")
    elf = digest((directory/(STEM+"elf")).read_bytes())
    check(app[176:208].hex()==elf, "ELF and image differ")
    meta.update(fqbn=opts["fqbn"], offset=0x10000, capacity=APP,
                partition_layout=LAYOUT_VERSION, partition=PARTITION,
                size=len(app), bin=digest(app), elf=elf, map=digest((directory/(STEM+"map")).read_bytes()),
                options=digest((directory/"build.options.json").read_bytes()),
                flash_args=digest((directory/"flash_args").read_bytes()))
    return app, meta


def seal(board, cli):
    import features  # The X5 image check runs without the host feature resolver.
    import ssh_profile
    directory = folder(board)
    _, meta = inspect(directory, board)
    ssh_mode = "Server" if meta["features"].get("CT_FEATURE_SSHD") else "Client"
    meta["ssh_profile"] = ssh_profile.audit_build(directory, ssh_profile.profile(ssh_mode, board))
    check((meta["commit"], meta["dirty"]) == revision(), "Source changed during build")
    gen_dir = LOCAL / "gen" / directory.name
    resolved_path = gen_dir / "FeatureResolved.h"
    if not resolved_path.is_file():
        resolved_path = features.RESOLVED_PATH
    resolved = resolved_path.read_text(encoding="utf8")
    for key, value in meta["features"].items():
        check(f"#define {key} {value}" in resolved.splitlines(), "Resolved features differ from image")
    build_info_path = gen_dir / "BuildInfo.h"
    if build_info_path.is_file():
        bi_lines = build_info_path.read_text(encoding="utf8").splitlines()
        check(f"#define CT_GIT_REV {meta['commit']}" in bi_lines
              and f"#define CT_GIT_DIRTY {int(meta['dirty'])}" in bi_lines,
              "BuildInfo.h differs from image")
    core = LOCAL/"data/packages/esp32/hardware/esp32/3.3.12/platform.txt"
    check(core.is_file(), "Missing ESP32 platform")
    meta.update(cli=cli, core="3.3.12", platform=digest(core.read_bytes()))
    tmp = directory/"manifest.tmp"
    tmp.write_text(json.dumps(meta, indent=2, sort_keys=True)+"\n", encoding="utf8")
    tmp.replace(directory/"manifest.json")


def verified(directory, board, *, current=False):
    app, meta = inspect(directory, board)
    record = json.loads((directory/"manifest.json").read_text(encoding="utf8"))
    check(all(record.get(k)==v for k,v in meta.items()), "Stale or mixed build artifacts")
    check(record.get("cli") and record.get("core")=="3.3.12" and record.get("platform"),
          "Incomplete toolchain record")
    if current:
        check(not meta["dirty"] and meta["commit"]!="unknown" and revision()==(meta["commit"],False),
              "Requires current clean source and a matching clean build")
    return app, record


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["config","seal","check-partitions"])
    parser.add_argument("board", nargs="?", choices=TARGETS)
    parser.add_argument("--cli")
    args = parser.parse_args()
    try:
        if args.action=="check-partitions":
            raw = compile_partitions_csv(PARTITIONS_CSV)
            check(digest(raw)==PARTITION, "partitions.csv SHA256 differs from pinned PARTITION constant")
            print(f"OK {LAYOUT_VERSION} {len(raw)}B {PARTITION}")
        elif args.action=="config":
            check(args.board, "Board required")
            print(json.dumps(config(args.board)))
        elif args.action=="seal":
            check(args.board and args.cli, "Board and Arduino CLI version required")
            seal(args.board, args.cli)
    except (OSError, KeyError, ValueError, IndexError, RuntimeError) as exc:
        sys.exit(f"Firmware check failed: {exc}")
