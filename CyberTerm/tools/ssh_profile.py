"""Offline LibSSH library selection and isolated STEP 01 measurements."""
import argparse
import json
import re
from pathlib import Path
import tempfile
from zipfile import ZipFile

import firmware as fw

PACKAGE = "LibSSH_ESP32-5.10.0"
SHA = "e1b6ab338ff2087ab4427363350849416c371f90ae675d1304c6b78721e5b9e3"
SERVER_REV = 2
CONFIGS = {"src/libssh_esp32_config.h", "src/libssh/libssh_esp32_config.h"}


def profile(mode, board):
    fw.check(mode in ("Client", "Server", "Empty", "Probe"), "Unknown SSH profile")
    target = fw.config(board)
    kind = "client" if mode == "Client" else "server"
    revision = 1 if kind == "client" else SERVER_REV
    lib = f"libraries/ssh-client/{PACKAGE}"
    directory = target["directory"]
    study = mode in ("Empty", "Probe")
    if kind == "server":
        lib = f"libraries/ssh-server-r{revision}/{PACKAGE}"
        if study:
            directory = f"ssh-study/{directory}/{mode}-{SHA[:12]}-r{revision}"
    return dict(board=board, mode=mode, kind=kind, sha=SHA, revision=revision, library=lib,
                directory=directory, server=kind == "server", study=study, debug=False)


def verify(spec, prepare=False):
    archive = fw.LOCAL / "downloads" / (PACKAGE+".zip")
    fw.check(fw.digest(archive.read_bytes()) == SHA, "LibSSH archive checksum mismatch")
    root = fw.LOCAL/spec["library"]
    excluded = {"src/scp.c"}
    flags = ["DEBUG_CALLTRACE"]
    if not spec["server"]:
        excluded.update(("src/bind.c", "src/server.c", "src/bind_config.c"))
        flags.append("WITH_SERVER")
    files = {}
    with ZipFile(archive) as z:
        for entry in z.infolist():
            name = entry.filename.removeprefix(PACKAGE+"/")
            if entry.is_dir() or name in excluded:
                continue
            if not name.startswith("src/") and name != "library.properties":
                continue
            data = z.read(entry)
            if spec["server"] and name == "src/session.c":
                # bind_accept_fd can leave session->socket NULL on allocation
                # failure. Make the ownership check safe on that path too.
                body = b"socket_t ssh_get_fd(ssh_session session) {\n  if (session == NULL) {"
                fw.check(data.count(body) == 1, "Unexpected ssh_get_fd implementation")
                data = data.replace(body, body.replace(b"== NULL)", b"== NULL || session->socket == NULL)"))
            if name in CONFIGS:
                for flag in flags:
                    setting = ("#define "+flag+" 1").encode()
                    fw.check(data.count(setting) == 1, "Unexpected config "+name)
                    data = data.replace(setting, ("#undef "+flag).encode())
            files[name] = data
    required = CONFIGS | {"library.properties", "src/session.c", "src/channels.c"}
    fw.check(required <= files.keys(), "Incomplete LibSSH archive")
    if prepare and not root.exists():
        root.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=root.parent) as tmp:
            dest = Path(tmp)/PACKAGE
            for name, data in files.items():
                path = dest/name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            (dest/(spec["kind"]+".ready")).write_text(SHA+"\n", encoding="ascii")
            dest.rename(root)
    marker = root/(spec["kind"]+".ready")
    fw.check(marker.is_file() and marker.read_text().strip().lower() == SHA,
             "Missing LibSSH profile. Run Init -BuildOnly")
    actual = {p.relative_to(root).as_posix() for p in (root/"src").rglob("*") if p.is_file()}
    fw.check(actual == set(files)-{"library.properties"}, "Unexpected LibSSH source set")
    for name, expected in files.items():
        data = (root/name).read_bytes()
        if name in CONFIGS:
            data, expected = data.rstrip(), expected.rstrip()
        fw.check(data == expected, "Modified LibSSH file "+name)


def audit_build(folder, spec):
    """Prove the selected headers, C units and live symbols agree with the profile."""
    commands = json.loads((folder/"compile_commands.json").read_text(encoding="utf8"))
    expected = "/.cyberterm/"+spec["library"]+"/src"
    units = set()
    remote = False
    for row in commands:
        path = row["file"].replace("\\", "/")
        if "/LibSSH_ESP32-" in path:
            fw.check(expected+"/" in path, "Mixed SSH source directory")
            units.add(path.split(expected+"/", 1)[1])
        elif path.endswith("/sketch/Remote.cpp"):
            remote = True
            flags = [arg for arg in row["arguments"] if arg.startswith("-DCT_SSH_STUDY")]
            fw.check(flags == (["-DCT_SSH_STUDY=1"] if spec.get("study") else []),
                     "Unexpected SSH study macro")
            fw.check("-D"+fw.config(spec["board"])["flag"]+"=1" in row["arguments"],
                     "Unexpected SSH board")
        includes = [arg.replace("\\", "/") for arg in row["arguments"]
                    if arg.startswith("-I") and "LibSSH_ESP32-" in arg]
        if not includes and "/LibSSH_ESP32-" not in path and not path.endswith("/sketch/Remote.cpp"):
            continue
        fw.check(len(includes) == 1 and includes[0].endswith(expected), "Mixed SSH headers")
        fw.check(not any(arg.startswith(("-DWITH_SERVER", "-UWITH_SERVER", "-DDEBUG_CALLTRACE"))
                         for arg in row["arguments"]), "Unexpected SSH config override")
    fw.check(remote and "channels.c" in units and "scp.c" not in units, "Missing or unsafe SSH units")
    for unit in ("server.c", "bind.c", "bind_config.c"):
        fw.check((unit in units) == spec["server"], "Unexpected SSH unit: "+unit)
    link = (folder/"CyberTerm.ino.map").read_text(errors="replace")
    fw.check("Linker script and memory map" in link, "Missing linker map")
    linked = link.split("Linker script and memory map", 1)[1]
    symbols = set(re.findall(r"^\s*0x[0-9a-f]+\s+(\w+)\s*$", linked, re.M))
    fw.check("ssh_connect" in symbols, "Missing outbound SSH")
    fw.check(("ct_ssh_probe" in symbols) == (spec["mode"] == "Probe"), "SSH profile mismatch: ct_ssh_probe")
    need_server = spec["mode"] in ("Probe", "Server")
    for symbol in ("ssh_bind_accept_fd", "ssh_handle_key_exchange"):
        fw.check((symbol in symbols) == need_server, "SSH profile mismatch: "+symbol)
    fw.check("ssh_bind_listen" not in symbols, "Unexpected SSH listener")
    return dict(spec, compile_db=fw.digest((folder/"compile_commands.json").read_bytes()))


def study(spec, record):
    fw.check(spec["server"], "Use the normal plan for client images")
    folder = fw.LOCAL/"build"/spec["directory"]
    fw.check(not (folder/"manifest.json").exists(), "Study cannot be a flash candidate")
    _, meta = fw.inspect(folder, spec["board"], study=True)
    result = dict(profile=audit_build(folder, spec), image=meta,
                  probe_source=fw.digest((fw.ROOT/"CyberTerm/experiments/ssh-reuse/CtSshProbe.h").read_bytes()))
    path = folder/"study.json"
    if record:
        fw.check((meta["commit"], meta["dirty"]) == fw.revision(), "Source changed during study")
        path.write_text(json.dumps(result, indent=2, sort_keys=True)+"\n", encoding="utf8")
    else:
        fw.check(json.loads(path.read_text()) == result, "Stale study record")
    print("Offline only, no flash manifest:", spec["board"], spec["mode"], meta["size"], meta["bin"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["prepare", "select", "record", "plan"])
    parser.add_argument("mode", choices=["Client", "Server", "Empty", "Probe"])
    parser.add_argument("board", choices=fw.TARGETS)
    args = parser.parse_args()
    spec = profile(args.mode, args.board)
    verify(spec, args.action == "prepare")
    if args.action in ("record", "plan"):
        study(spec, args.action == "record")
    else:
        print(json.dumps(spec))
