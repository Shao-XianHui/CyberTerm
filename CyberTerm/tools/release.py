"""Validate, stage or publish a pair of independently measured RLCD applications."""
import argparse
from datetime import date
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import ct
import firmware
import features

OUT = ct.ROOT / "build"
END = "<!-- end-releases -->"
LEGACY_APP, APP = firmware.LEGACY_APP, firmware.APP
FLASH, RAM, SRAM = 16 * 1024**2, 320 * 1024, 512 * 1024
WEBSITE_FW = ct.ROOT / "website/js/firmware.js"


def version_key(v):
    ct.check(re.fullmatch(r"V(?:0|[1-9]\d*)(?:\.(?:0|[1-9]\d*)){1,2}", v, re.ASCII),
             "Expected Vmajor.minor or Vmajor.minor.patch")
    return tuple(map(int, v[1:].split("."))) + ((0,) if v.count(".") == 1 else ())


def app_budget(v):
    return APP if version_key(v) >= (2, 6, 0) else LEGACY_APP


def row(v, day, image, program, ram, previous, board=None, *, published=False):
    size = len(image)
    cap = app_budget(v)
    ct.check(208 < size <= cap and 0 < program <= size and 0 < ram <= RAM, "Invalid resource sizes")
    ct.check(image[:1] == b"\xe9" and image[12:14] == b"\x09\x00" and image[23] == 1
             and ct.digest(image[:-32]) == image[-32:].hex(), "Invalid ESP32-S3 app or checksum")
    delta = "—" if previous is None else f"{size-previous:+,}"
    label = f"[{v}](CyberTerm-{v}.bin)"
    used, free = f"{size/cap:.2%}", f"{cap-size:,}"
    if board:
        info = firmware.identity(image, board)
        ct.check(info["version"] == v and not info["dirty"] and info["commit"] != "unknown",
                 "Version or revision mismatch")
        status = "正式" if published else "候选"
        if published and board == "4.2C" and version_key(v) < (2, 6, 0):
            # Historical <= V2.5 4.2C rows retain the verified 8 MiB factory slot alongside the 3 MiB compile budget.
            factory = 8 * 1024**2
            used += f" / {size/factory:.2%}"
            free += f" / {factory-size:,}"
        label = (f"[{v} {board}](CyberTerm-{v}-{board}.bin) {status} "
                 f"{info['commit']} {features.format_summary(info['features'])}")
    return (f"| {label} | {day.isoformat()} | {size:,} | {delta} | "
            f"{used} | {free} | {size/FLASH:.2%} | {program:,} | {ram:,} | "
            f"{ram/RAM:.2%} | {ram/SRAM:.2%} | {ct.digest(image)} |")


def check_table(folder, *, require_published=False):
    doc = (folder / "README.md").read_text(encoding="utf-8")
    ct.check(doc.count(END) == 1, "Missing or duplicate release marker")
    lines = doc.split(END)[0].rstrip().splitlines()
    start = next(i for i, line in enumerate(lines) if line.startswith("|---|"))
    files = set()
    last, pending = None, None
    last_published_ver = None
    candidate = False
    previous = dict.fromkeys(firmware.TARGETS)
    published_images = {}
    for line in lines[start+1:]:
        cells = [value.strip() for value in line.strip("|").split("|")]
        ct.check(len(cells) == 12, "Unexpected release table format")
        label = cells[0].split("]")[0].lstrip("[").split()
        v = label[0]
        key = version_key(v)
        board = label[1] if len(label) > 1 else None
        if board:
            ct.check(key >= (2, 1, 0) and board in firmware.TARGETS, "Unexpected target")
            filename = f"CyberTerm-{v}-{board}.bin"
        else:
            ct.check(key < (2, 1, 0), "New firmware needs an explicit target")
            filename = f"CyberTerm-{v}.bin"
        image = (folder / filename).read_bytes()
        published = (not board) or (") 正式 " in cells[0])
        if pending:
            ct.check(board == "4.2C" and pending == (v, cells[1], published, pair_key(image, board)),
                     "4.2C companion missing or incompatible")
            pending = None
        else:
            ct.check(not candidate, "Only the last pair may be a candidate")
            ct.check(last is None or key > last, "Versions must increase")
            ct.check(board != "4.2C", "Missing Mono companion")
            if board:
                candidate = not published
                pending = (v, cells[1], published, pair_key(image, board))
        program, ram = (int(c.replace(",", "")) for c in cells[7:9])
        expected = row(v, date.fromisoformat(cells[1]), image, program, ram, previous[board or "Mono"], board, published=published)
        ct.check(line == expected, f"Release row or image mismatch for {v}")
        files.add(filename)
        last = key
        if published:
            last_published_ver = v
            published_images[ct.digest(image)] = (filename, len(image))
        if not candidate:
            previous[board or "Mono"] = len(image)
    ct.check(not pending, "Incomplete board pair")
    ct.check(not (require_published and candidate), "Unpublished candidate pair")
    ct.check(files == {p.name for p in folder.glob("*.bin")}, "Unlisted firmware in build/")
    if last_published_ver and "**当前正式版为 " in doc:
        ct.check(f"CyberTerm-{last_published_ver}-Mono.bin" in doc and f"CyberTerm-{last_published_ver}-4.2C.bin" in doc,
                 f"build/README.md header does not match latest published version {last_published_ver}")
    return doc, last, previous


def check_website_sync(folder=OUT, website_fw=WEBSITE_FW):
    """Verify every published release image in build/README.md is listed in website/js/firmware.js."""
    if not website_fw.is_file():
        return
    doc = (folder / "README.md").read_text(encoding="utf-8")
    lines = doc.split(END)[0].rstrip().splitlines()
    start = next(i for i, line in enumerate(lines) if line.startswith("|---|"))
    js = website_fw.read_text(encoding="utf-8")
    for line in lines[start+1:]:
        cells = [value.strip() for value in line.strip("|").split("|")]
        if ") 候选 " in cells[0]:
            continue
        sha = cells[11].lower()
        size = int(cells[2].replace(",", ""))
        m = re.search(rf'["\']?{re.escape(sha)}["\']?\s*:\s*\{{([^}}]+)\}}', js, re.S)
        ct.check(m is not None, f"Published image {cells[0]} ({sha[:12]}) missing from website/js/firmware.js")
        ct.check(re.search(rf"\bsize\s*:\s*{size}\b", m[1]) is not None,
                 f"Website allowlist size mismatch for {cells[0]} ({size} B)")


def pair_key(image, board):
    meta = firmware.identity(image, board)
    return meta["commit"], meta["features"]


def build_metrics(image, board=None):
    directory = firmware.folder(board) if board else ct.BUILD
    # The app descriptor binds these section sizes to this binary, even after another sketch builds.
    elf = directory / "CyberTerm.ino.elf"
    ct.check(ct.digest(elf.read_bytes()) == image[176:208].hex(), "ELF and image differ")
    opts = json.loads((directory / "build.options.json").read_text(encoding="utf-8"))
    allowed_fqbns = {
        "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,FlashMode=qio,"
        "PartitionScheme=app3M_fat9M_16MB,USBMode=hwcdc,CDCOnBoot=cdc",
        "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,FlashMode=qio,"
        "PartitionScheme=app3M_fat9M_16MB,USBMode=default,CDCOnBoot=cdc",
        "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,FlashMode=qio,"
        "PartitionScheme=custom,USBMode=default,CDCOnBoot=cdc",
    }
    if board:
        allowed_fqbns = {firmware.config(board)["fqbn"]}
    ct.check(opts["fqbn"] in allowed_fqbns, "Unexpected board")
    packages = ct.LOCAL / "data/packages/esp32"
    size = packages / "tools/esp-x32/2601/bin/xtensa-esp-elf-size.exe"
    if not size.is_file():
        alt = packages / "tools/esp-x32/2601/bin/xtensa-esp-elf-size"
        if alt.is_file():
            size = alt
    output = subprocess.check_output([str(size), "-A", elf.name], cwd=directory, text=True)
    platform = (packages / "hardware/esp32/3.3.12/platform.txt").read_text(encoding="utf-8")
    totals = []
    for name in ("recipe.size.regex=", "recipe.size.regex.data="):
        pattern = next(line[len(name):] for line in platform.splitlines() if line.startswith(name))
        totals.append(sum(int(n) for n in re.findall(pattern, output, re.MULTILINE)))
    return totals


def check_v14_budget(size, ram):
    """Compare like-for-like with the published V1.3 application, never the ELF size."""
    for metric, actual, baseline in (("Image", size, 1_935_360), ("Static RAM", ram, 89_368)):
        limit = baseline * 105 // 100
        ct.check(0 < actual <= limit, f"{metric}: {actual} B outside V1.4 budget (max {limit} B)")


def stage_pair(folder, v, day):
    doc, last, previous = check_table(folder, require_published=True)
    key = version_key(v)
    ct.check(key >= (2, 1, 0) and (last is None or key > last), "Version must be new")
    entries, images = [], {}
    defaults = features.parse_file(features.EXAMPLE_PATH)
    for board in firmware.TARGETS:
        app, record = firmware.verified(firmware.folder(board), board, current=True)
        ct.check(record["features"] == defaults, "Expected default features")
        program, ram = build_metrics(app, board)
        entries.append(row(v, day, app, program, ram, previous[board], board))
        images[f"CyberTerm-{v}-{board}.bin"] = app
    update_table(folder, doc, entries, images)


def check_source(commit):
    ct.check(not firmware.revision()[1], "Dirty checkout")
    same = subprocess.run(["git", "-C", str(firmware.ROOT), "diff", "--quiet", commit,
                           "HEAD", "--", "CyberTerm/firmware"]).returncode
    ct.check(same == 0, "Firmware source changed since staging")


def _sync_release_header(doc, v):
    """Sync the current-formal-release lead line in build/README.md when promoting a pair."""
    return re.sub(
        r"\*\*当前正式版为 \[V[^\]]+\]\([^)]+\)。\*\* 每个版本同时提供 \[Mono 黑白板\]\(CyberTerm-V[^)]+-Mono\.bin\)和 \[4\.2C 三色板\]\(CyberTerm-V[^)]+-4\.2C\.bin\)",
        f"**当前正式版为 [{v}](../docs/CHANGELOG.md)。** 每个版本同时提供 [Mono 黑白板](CyberTerm-{v}-Mono.bin)和 [4.2C 三色板](CyberTerm-{v}-4.2C.bin)",
        doc,
        count=1,
    )


def publish_pair(folder, v, day):
    """Promote the last accepted pair without rebuilding or replacing either binary."""
    doc, last, previous = check_table(folder)
    ct.check(last == version_key(v) and last >= (2, 1, 0), "Expected the latest staged version")
    lines = doc.split(END)[0].rstrip().splitlines()
    entries = []
    defaults = features.parse_file(features.EXAMPLE_PATH)
    for board, line in zip(firmware.TARGETS, lines[-2:]):
        cells = [value.strip() for value in line.strip("|").split("|")]
        ct.check(cells[0].startswith(f"[{v} {board}]") and ") 候选 " in cells[0], "Expected a candidate pair")
        ct.check(day >= date.fromisoformat(cells[1]), "Release date precedes staging")
        app, record = firmware.verified(firmware.folder(board), board)
        ct.check(record["features"] == defaults, "Expected default features")
        if not entries:  # check_table already proved the pair shares one commit.
            check_source(record["commit"])
        ct.check(app == (folder/f"CyberTerm-{v}-{board}.bin").read_bytes(), "Original build required")
        program, ram = build_metrics(app, board)
        ct.check([f"{program:,}", f"{ram:,}"] == cells[7:9], "ELF resources differ from staged values")
        entries.append(row(v, day, app, program, ram, previous[board], board, published=True))
    update_table(folder, doc, entries, {}, publish_version=v)


def update_table(folder, doc, entries, images, *, publish_version=None):
    head, tail = doc.split(END)
    if not images:
        head = head.rstrip().rsplit("\n", 2)[0] + "\n"
    if publish_version:
        head = _sync_release_header(head, publish_version)
    updated = head + "\n".join(entries) + "\n" + END + tail
    table = folder / "README.md"
    scratch = folder.parent / ".cyberterm/tmp"
    scratch.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=scratch) as tmp:
        draft = Path(tmp)
        for old in folder.glob("*.bin"):
            (draft/old.name).write_bytes(old.read_bytes())
        for name, app in images.items():
            (draft/name).write_bytes(app)
        (draft/table.name).write_text(updated, encoding="utf-8", newline="\n")
        check_table(draft, require_published=not images)
        created = []
        try:
            for name, app in images.items():
                target = folder/name
                with target.open("xb") as stream:
                    created.append(target)
                    stream.write(app)
                ct.check(target.read_bytes() == app, "Copy mismatch")
            ct.check(table.read_text(encoding="utf8") == doc, "Table changed during staging")
            (draft/table.name).replace(table)
        except Exception:
            for target in created:
                target.unlink()
            raise
    print("\n".join(entries))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--candidate")
    mode.add_argument("--publish", help="Promote both hardware-accepted images in the local release table")
    parser.add_argument("--boards", nargs=2)
    mode.add_argument("--check-v14", action="store_true", help="Check a local V1.4 candidate without publishing")
    args = parser.parse_args()
    try:
        if args.check_v14:
            app = ct.application()
            program, ram = build_metrics(app)
            check_v14_budget(len(app), ram)
            print(f"V1.4 budget OK: image {len(app)} B, program {program} B, static RAM {ram} B")
            print(f"SHA256 {ct.digest(app)}")
        elif args.candidate or args.publish:
            ct.check(args.boards == list(firmware.TARGETS), "Explicit Mono and 4.2C required")
            if args.candidate:
                stage_pair(OUT, args.candidate, date.today())
            else:
                publish_pair(OUT, args.publish, date.today())
        ct.check(check_table(OUT)[1] is not None, "Empty release table")
        check_website_sync(OUT, WEBSITE_FW)
        print("OK: build/README.md, release images and website allowlist")
    except (OSError, ValueError, RuntimeError, IndexError, KeyError, StopIteration, subprocess.CalledProcessError) as exc:
        sys.exit(f"Release error: {exc}")
