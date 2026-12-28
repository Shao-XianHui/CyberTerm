"""Read-only audit of <board>-<ping><scp> build evidence. See tools/README.md."""
import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = next(p for p in Path(__file__).resolve().parents if (p/"cyberterm.ps1").is_file())
sys.path.insert(0, str(ROOT/"CyberTerm/tools"))
import firmware as fw


def audit(path, board, settings, revision, before):
    esp = fw.LOCAL/"data/packages/esp32"
    tool = esp/"tools/esp-x32/2601/bin"
    def run(name, *options):
        return subprocess.check_output([str(tool/f"xtensa-esp-elf-{name}.exe"), *options, "CyberTerm.ino.elf"],
                                       cwd=path, text=True, errors="replace")
    if before:
        app = (path/"CyberTerm.ino.bin").read_bytes()
        opts = json.loads((path/"build.options.json").read_text(encoding="utf8"))
        flags = opts["customBuildProperties"].split()
        fw.check("-DCT_GIT_DIRTY=0" in flags and "-DCT_GIT_HASH="+revision[:7] in flags, "Wrong baseline")
        fw.check(opts["fqbn"]==fw.config(board)["fqbn"], "Unexpected FQBN")
        fw.check(fw.digest((path/"CyberTerm.ino.elf").read_bytes())==app[176:208].hex(), "Wrong ELF")
        fw.check(fw.digest((path/"CyberTerm.ino.partitions.bin").read_bytes())==fw.PARTITION, "Partition")
    else:
        app, meta = fw.verified(path, board)
        fw.check(not meta["dirty"] and meta["commit"]==revision, "Wrong build revision")
        fw.check(list(meta["features"][k] for k in ("CT_FEATURE_PING","CT_FEATURE_SCP"))==list(map(int,settings)), "Features")
    features = (path/"FeatureResolved.h").read_text(encoding="utf8").splitlines()
    for key, value in zip(("PING","SCP"), settings):
        fw.check(f"#define CT_FEATURE_{key} {value}" in features, "Wrong feature header")
    sizes = run("size", "-A")
    platform = (esp/"hardware/esp32/3.3.12/platform.txt").read_text(encoding="utf8")
    def total(prefix):
        regex=next(line[len(prefix):] for line in platform.splitlines() if line.startswith(prefix))
        return sum(map(int,re.findall(regex, sizes, re.MULTILINE)))
    program, ram = total("recipe.size.regex="), total("recipe.size.regex.data=")
    log = (path/"build.log").read_text(encoding="utf8")
    fw.check(f"Sketch uses {program} bytes" in log and f"Global variables use {ram} bytes" in log, "Size mismatch")
    fw.check(fw.digest(app) in (path/"plan.log").read_text(encoding="utf8"),"Wrong plan")
    nm=run("nm", "-C", "-S", "--defined-only")
    text=(path/"CyberTerm.ino.map").read_text(encoding="utf8",errors="replace")
    linked=text.split("Linker script and memory map",1)[1].split("Cross Reference Table",1)[0]
    hits=[l for l in linked.splitlines() if re.search(r"0x0*[34][0-9a-f]{7}\s+0x[1-9a-f]",l)]
    counts={}
    color=board=="4.2C"
    for obj, token, enabled in [("ST7305_U8g2","ST7305_U8g2::",not color),("ST7306","CT::ST7306::",color),
                                ("Ping","CT::Ping::",settings[0]=="1"),("Scp","CT::Scp::",settings[1]=="1")]:
        count=sum(obj+".cpp.o" in l for l in hits)
        symbols=sum(token in l for l in nm.splitlines())
        counts[obj]=[count,symbols]
        if before and obj=="Scp" and not enabled and count==2 and "_GLOBAL__sub_I_Scp_cpp" in linked:
            # V2.0 included profiles before the feature guard; report startup overhead separately.
            fw.check(not symbols and any(".ctors" in l and "Scp.cpp.o" in l for l in hits), "Unexpected SCP code")
            continue
        fw.check(bool(count)==enabled and bool(symbols)==enabled,f"{path}: {obj} map/nm = {count}/{symbols}")
    fw.check(not re.search(r"cst836|lvgl",nm,re.I),"Unexpected touch/UI library")
    fw.check(("::refresh()::stripe" in nm)==color, "Wrong strip buffer")
    if not color:
        fw.check(not re.search(r"packStripe|Ink::mark|TerminalColor::red",nm), "Unexpected color code")
    return dict(board=board,features=settings,size=len(app),free=fw.APP-len(app),program=program,ram=ram,
                sha256=fw.digest(app),linked=counts)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive",type=Path)
    parser.add_argument("revision")
    parser.add_argument("--baseline",action="store_true")
    args=parser.parse_args()
    for board in fw.TARGETS:
        for settings in ("00","01","10","11"):
            path=args.archive/f"{board}-{settings}"
            print(json.dumps(audit(path,board,settings,args.revision,args.baseline)), flush=True)
