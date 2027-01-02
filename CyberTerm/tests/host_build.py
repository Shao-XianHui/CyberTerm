"""Incremental, parallel C/C++ builder for CyberTerm host and SSH loopback tests."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
FW_DIR = ROOT / "CyberTerm/firmware/CyberTerm"
TESTS_DIR = ROOT / "CyberTerm/tests"

FEAT_SENSITIVE = {"Builtins.cpp", "Ping.cpp", "Scp.cpp", "Sshd.cpp", "Tunnel.cpp", "Storage.cpp"}

VARIANTS = {
    "standard": ["-DCT_FEATURE_PING=1", "-DCT_FEATURE_SCP=0", "-DCT_FEATURE_SSHD=1", "-DCT_FEATURE_TUNNEL=1"],
    "none": ["-DCT_FEATURE_PING=0", "-DCT_FEATURE_SCP=0", "-DCT_FEATURE_SSHD=0", "-DCT_FEATURE_TUNNEL=0"],
    "scp": ["-DCT_FEATURE_PING=0", "-DCT_FEATURE_SCP=1", "-DCT_FEATURE_SSHD=0", "-DCT_FEATURE_TUNNEL=0"],
    "all": ["-DCT_FEATURE_PING=1", "-DCT_FEATURE_SCP=1", "-DCT_FEATURE_SSHD=1", "-DCT_FEATURE_TUNNEL=1"],
    "sensor": ["-DCT_FEATURE_PING=1", "-DCT_FEATURE_SCP=0", "-DCT_FEATURE_SSHD=1", "-DCT_FEATURE_TUNNEL=1",
               "-DCT_TEST_ENV", "-DCT_DEVICE_FIXTURE"],
}


def rel(path: Path, cwd: Path) -> str:
    return os.path.relpath(path, cwd).replace("\\", "/")


def parse_depfile(dep_path: Path, cwd: Path) -> list[Path] | None:
    if not dep_path.is_file():
        return None
    raw = dep_path.read_text(encoding="utf-8", errors="replace")
    joined = re.sub(r"\\\r?\n", " ", raw)
    parts = re.split(r":(?:\s|$)", joined, maxsplit=1)
    if len(parts) != 2:
        return None
    tokens = re.findall(r"(?:\\.|[^\s])+", parts[1])
    deps: list[Path] = []
    for tok in tokens:
        cleaned = tok.replace("\\ ", " ").replace("$$", "$")
        p = Path(cleaned)
        deps.append(p if p.is_absolute() else (cwd / p))
    return deps


def needs_compile(obj: Path, cmd: list[str], cwd: Path) -> bool:
    cmd_file = obj.with_suffix(obj.suffix + ".cmd")
    dep_file = obj.with_suffix(obj.suffix + ".d")
    if not obj.is_file() or not cmd_file.is_file():
        return True
    try:
        if json.loads(cmd_file.read_text(encoding="utf-8")) != cmd:
            return True
    except (OSError, ValueError):
        return True
    deps = parse_depfile(dep_file, cwd)
    if not deps:
        return True
    obj_mtime = obj.stat().st_mtime
    for dep in deps:
        try:
            if dep.stat().st_mtime > obj_mtime:
                return True
        except OSError:
            return True
    return False


def needs_link(exe: Path, objs: list[Path], cmd: list[str]) -> bool:
    cmd_file = exe.with_suffix(exe.suffix + ".cmd")
    if not exe.is_file() or not cmd_file.is_file():
        return True
    try:
        if json.loads(cmd_file.read_text(encoding="utf-8")) != cmd:
            return True
    except (OSError, ValueError):
        return True
    exe_mtime = exe.stat().st_mtime
    for obj in objs:
        try:
            if obj.stat().st_mtime > exe_mtime:
                return True
        except OSError:
            return True
    return False


def run_cmd(cmd: list[str], cwd: Path, label: str) -> None:
    proc = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if proc.returncode != 0:
        raise RuntimeError(f"{label} failed ({proc.returncode}):\n{proc.stdout.strip()}")


def compile_batch(jobs: list[tuple[Path, list[str], str]], cwd: Path, workers: int) -> int:
    todo = [(obj, cmd, label) for obj, cmd, label in jobs if needs_compile(obj, cmd, cwd)]
    if not todo:
        return 0
    for obj, _, _ in todo:
        obj.parent.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=workers) as pool:
        futs = {}
        for obj, cmd, label in todo:
            dep_file = obj.with_suffix(obj.suffix + ".d")
            full_cmd = [*cmd, "-MMD", "-MF", rel(dep_file, cwd)]
            futs[pool.submit(run_cmd, full_cmd, cwd, label)] = (obj, cmd)
        for fut in as_completed(futs):
            fut.result()
            obj, cmd = futs[fut]
            obj.with_suffix(obj.suffix + ".cmd").write_text(json.dumps(cmd), encoding="utf-8")
    return len(todo)


def link_batch(jobs: list[tuple[Path, list[Path], list[str], str]], cwd: Path, workers: int) -> int:
    todo = [(exe, objs, cmd, label) for exe, objs, cmd, label in jobs if needs_link(exe, objs, cmd)]
    if not todo:
        return 0
    for exe, _, _, _ in todo:
        exe.parent.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=workers) as pool:
        futs = {pool.submit(run_cmd, cmd, cwd, label): (exe, cmd) for exe, _, cmd, label in todo}
        for fut in as_completed(futs):
            fut.result()
            exe, cmd = futs[fut]
            exe.with_suffix(exe.suffix + ".cmd").write_text(json.dumps(cmd), encoding="utf-8")
    return len(todo)


def git_info() -> tuple[str, int]:
    git_hash, git_dirty = "unknown", 0
    try:
        h = subprocess.check_output(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"],
                                    stderr=subprocess.DEVNULL, text=True).strip()
        if h:
            git_hash = h
        st = subprocess.check_output(["git", "-C", str(ROOT), "status", "--porcelain"],
                                     stderr=subprocess.DEVNULL, text=True).strip()
        if st:
            git_dirty = 1
    except (OSError, subprocess.CalledProcessError):
        pass
    return git_hash, git_dirty


def obj_stem(src: Path, base: Path) -> str:
    return src.relative_to(base).as_posix().replace("/", "__").replace(".", "_")


def build_vterm(host_dir: Path, workers: int) -> list[Path]:
    vterm_dir = host_dir / "vterm"
    vterm_dir.mkdir(parents=True, exist_ok=True)
    sources = sorted((FW_DIR / "src/vterm").glob("*.c"))
    jobs = []
    objs = []
    for src in sources:
        obj = vterm_dir / f"{src.stem}.o"
        cmd = ["gcc.exe", "-std=gnu99", "-Wno-attributes", "-O2", "-c", rel(src, host_dir), "-o", rel(obj, host_dir)]
        jobs.append((obj, cmd, f"vterm/{src.name}"))
        objs.append(obj)
    n = compile_batch(jobs, host_dir, workers)
    if n:
        print(f"Compiled {n} vterm C unit(s)", flush=True)
    return objs


def build_core_tests(host_dir: Path, vterm_objs: list[Path], workers: int) -> tuple[Path, Path]:
    specs = [
        ("console_test", TESTS_DIR / "console_test.cpp", "-DCT_RLCD_MONO=1"),
        ("st7306_test", TESTS_DIR / "st7306_test.cpp", "-DCT_RLCD_42C=1"),
    ]
    c_jobs = []
    l_jobs = []
    exes = []
    vterm_rel = [rel(o, host_dir) for o in vterm_objs]
    for name, src, target_flag in specs:
        obj = host_dir / "core" / f"{name}.o"
        exe = host_dir / f"{name}.exe"
        c_cmd = ["g++.exe", "-std=c++17", "-O2", target_flag, "-c", rel(src, host_dir), "-o", rel(obj, host_dir)]
        l_cmd = ["g++.exe", "-std=c++17", "-O2", target_flag, rel(obj, host_dir), *vterm_rel, "-o", rel(exe, host_dir)]
        c_jobs.append((obj, c_cmd, f"{name}.cpp"))
        l_jobs.append((exe, [obj, *vterm_objs], l_cmd, f"{name}.exe"))
        exes.append(exe)
    compile_batch(c_jobs, host_dir, workers)
    link_batch(l_jobs, host_dir, workers)
    return exes[0], exes[1]


def build_commands(host_dir: Path, board: str, variants: list[str], vterm_objs: list[Path], workers: int) -> Path:
    board_dir = host_dir / board
    obj_dir = board_dir / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    target_flag = "-DCT_RLCD_42C=1" if board == "4.2C" else "-DCT_RLCD_MONO=1"
    git_hash, git_dirty = git_info()
    base_flags = [
        "-std=c++17", "-O1", "-DCT_FAKE_TIME",
        f"-DCT_GIT_HASH={git_hash}", f"-DCT_GIT_DIRTY={git_dirty}",
        f"-I{rel(TESTS_DIR / 'ssh/shim', host_dir)}",
        f"-I{rel(TESTS_DIR / 'commands', host_dir)}",
        f"-I{rel(FW_DIR, host_dir)}",
        target_flag,
    ]
    common_srcs = sorted(
        p for p in (FW_DIR / "src").rglob("*.cpp") if p.name not in FEAT_SENSITIVE
    )
    feat_srcs = [
        TESTS_DIR / "commands/runner.cpp",
        FW_DIR / "Launcher.cpp",
        FW_DIR / "src/modules/Builtins.cpp",
        FW_DIR / "src/services/Ping.cpp",
        FW_DIR / "src/services/Scp.cpp",
        FW_DIR / "src/services/Sshd.cpp",
        FW_DIR / "src/services/Tunnel.cpp",
        FW_DIR / "src/services/Storage.cpp",
    ]
    compile_jobs = []
    common_objs = []
    for src in common_srcs:
        obj = obj_dir / f"common__{obj_stem(src, FW_DIR)}.o"
        cmd = ["g++.exe", *base_flags, "-c", rel(src, host_dir), "-o", rel(obj, host_dir)]
        compile_jobs.append((obj, cmd, f"{board}/{src.name}"))
        common_objs.append(obj)

    variant_objs: dict[str, list[Path]] = {}
    for v in variants:
        v_flags = VARIANTS[v]
        v_list = []
        for src in feat_srcs:
            stem = src.stem if src.parent.name == "commands" else obj_stem(src, FW_DIR)
            obj = obj_dir / f"feat_{v}__{stem}.o"
            cmd = ["g++.exe", *base_flags, *v_flags, "-c", rel(src, host_dir), "-o", rel(obj, host_dir)]
            compile_jobs.append((obj, cmd, f"{board}/{v}/{src.name}"))
            v_list.append(obj)
        variant_objs[v] = v_list

    compiled = compile_batch(compile_jobs, host_dir, workers)

    link_jobs = []
    vterm_rel = [rel(o, host_dir) for o in vterm_objs]
    common_rel = [rel(o, host_dir) for o in common_objs]
    for v in variants:
        exe = board_dir / f"commands-{v}.exe"
        v_list = variant_objs[v]
        cmd = ["g++.exe", *base_flags, *[rel(o, host_dir) for o in v_list], *common_rel, *vterm_rel,
               "-lbcrypt", "-o", rel(exe, host_dir)]
        link_jobs.append((exe, [*v_list, *common_objs, *vterm_objs], cmd, f"{board}/commands-{v}.exe"))

    linked = link_batch(link_jobs, host_dir, workers)
    if compiled or linked:
        print(f"[{board}] incremental build: compiled {compiled} unit(s), linked {linked} binary(ies)", flush=True)
    else:
        print(f"[{board}] incremental build: up-to-date", flush=True)
    return board_dir


def build_ssh(ssh_dir: Path, host_dir: Path, boards: list[str], workers: int) -> None:
    vterm_objs = build_vterm(host_dir, workers)
    ssh_tests = TESTS_DIR / "ssh"
    obj_root = ssh_dir / "obj"
    obj_root.mkdir(parents=True, exist_ok=True)
    inc_mingw = "-Imingw64/include"
    inc_fw = f"-I{rel(FW_DIR, ssh_dir)}"
    inc_shim = f"-I{rel(ssh_tests / 'shim', ssh_dir)}"
    lib_flags = ["-Lmingw64/lib", "-lssh", "-lws2_32"]

    # 1. Small standalone fixtures (lease, probe_failures, inbound)
    small_specs = [
        ("ssh-lease", ssh_tests / "lease.cpp", []),
        ("ssh-failures", ssh_tests / "probe_failures.cpp", []),
        ("ssh-inbound", ssh_tests / "inbound.cpp", lib_flags),
    ]
    c_jobs = []
    l_jobs = []
    for name, src, libs in small_specs:
        obj = obj_root / f"{name}.o"
        exe = ssh_dir / f"{name}.exe"
        c_cmd = ["g++.exe", "-std=c++17", "-O1", inc_mingw, inc_fw, "-c", rel(src, ssh_dir), "-o", rel(obj, ssh_dir)]
        l_cmd = ["g++.exe", "-std=c++17", "-O1", rel(obj, ssh_dir), *libs, "-o", rel(exe, ssh_dir)]
        c_jobs.append((obj, c_cmd, f"ssh/{src.name}"))
        l_jobs.append((exe, [obj], l_cmd, f"{name}.exe"))

    # 2. Shared firmware modules compiled ONCE per board and reused across sshd/tunnel/client!
    modules = sorted((FW_DIR / "src").rglob("*.cpp"))
    vterm_rel = [rel(o, ssh_dir) for o in vterm_objs]
    for board in boards:
        target_flag = "-DCT_RLCD_42C=1" if board == "4.2C" else "-DCT_RLCD_MONO=1"
        b_flags = [
            "-std=c++17", "-O1", target_flag,
            "-DCT_FEATURE_PING=1", "-DCT_FEATURE_SCP=1", "-DCT_FEATURE_SSHD=1", "-DCT_FEATURE_TUNNEL=1",
            "-DCT_SCP_LIMIT=1048576", "-DCT_REAL_LIBSSH=1",
            inc_shim, inc_mingw, inc_fw,
        ]
        b_obj_dir = obj_root / board
        shared_srcs = [*modules, FW_DIR / "Remote.cpp"]
        shared_objs = []
        for src in shared_srcs:
            obj = b_obj_dir / f"{obj_stem(src, FW_DIR)}.o"
            c_cmd = ["g++.exe", *b_flags, "-c", rel(src, ssh_dir), "-o", rel(obj, ssh_dir)]
            c_jobs.append((obj, c_cmd, f"ssh-{board}/{src.name}"))
            shared_objs.append(obj)
        shared_rel = [rel(o, ssh_dir) for o in shared_objs]

        # Launcher.cpp + client.cpp for ssh-test-<board>.exe
        launcher_obj = b_obj_dir / "Launcher.o"
        client_obj = b_obj_dir / "client.o"
        c_jobs.append((launcher_obj, ["g++.exe", *b_flags, "-c", rel(FW_DIR / "Launcher.cpp", ssh_dir), "-o", rel(launcher_obj, ssh_dir)], f"ssh-{board}/Launcher.cpp"))
        c_jobs.append((client_obj, ["g++.exe", *b_flags, "-c", rel(ssh_tests / "client.cpp", ssh_dir), "-o", rel(client_obj, ssh_dir)], f"ssh-{board}/client.cpp"))
        client_exe = ssh_dir / f"ssh-test-{board}.exe"
        l_jobs.append((
            client_exe,
            [client_obj, launcher_obj, *shared_objs, *vterm_objs],
            ["g++.exe", *b_flags, rel(client_obj, ssh_dir), rel(launcher_obj, ssh_dir), *shared_rel, *vterm_rel, *lib_flags, "-lbcrypt", "-o", rel(client_exe, ssh_dir)],
            f"ssh-test-{board}.exe",
        ))

        if board == "Mono":
            for name, src_name in (("ssh-sshd-loopback", "sshd_loopback.cpp"), ("ssh-tunnel-loopback", "tunnel_loopback.cpp")):
                t_obj = b_obj_dir / f"{name}.o"
                t_exe = ssh_dir / f"{name}.exe"
                c_jobs.append((t_obj, ["g++.exe", *b_flags, "-c", rel(ssh_tests / src_name, ssh_dir), "-o", rel(t_obj, ssh_dir)], f"ssh-Mono/{src_name}"))
                l_jobs.append((
                    t_exe,
                    [t_obj, *shared_objs],
                    ["g++.exe", *b_flags, rel(t_obj, ssh_dir), *shared_rel, *lib_flags, "-lbcrypt", "-o", rel(t_exe, ssh_dir)],
                    f"{name}.exe",
                ))

    compiled = compile_batch(c_jobs, ssh_dir, workers)
    linked = link_batch(l_jobs, ssh_dir, workers)
    print(f"[ssh] incremental build: compiled {compiled} unit(s), linked {linked} binary(ies)", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)
    p_v = sub.add_parser("vterm")
    p_v.add_argument("--host-dir", type=Path, required=True)
    p_v.add_argument("--jobs", type=int, default=os.cpu_count() or 8)

    p_c = sub.add_parser("core")
    p_c.add_argument("--host-dir", type=Path, required=True)
    p_c.add_argument("--jobs", type=int, default=os.cpu_count() or 8)

    p_cmd = sub.add_parser("commands")
    p_cmd.add_argument("--host-dir", type=Path, required=True)
    p_cmd.add_argument("--board", choices=["Mono", "4.2C"], required=True)
    p_cmd.add_argument("--variants", default="standard")
    p_cmd.add_argument("--jobs", type=int, default=os.cpu_count() or 8)

    p_ssh = sub.add_parser("ssh")
    p_ssh.add_argument("--ssh-dir", type=Path, required=True)
    p_ssh.add_argument("--host-dir", type=Path, required=True)
    p_ssh.add_argument("--boards", default="Mono")
    p_ssh.add_argument("--jobs", type=int, default=os.cpu_count() or 8)

    args = parser.parse_args()
    try:
        if args.cmd == "vterm":
            build_vterm(args.host_dir.resolve(), args.jobs)
        elif args.cmd == "core":
            host = args.host_dir.resolve()
            vterm = build_vterm(host, args.jobs)
            build_core_tests(host, vterm, args.jobs)
        elif args.cmd == "commands":
            host = args.host_dir.resolve()
            vterm = build_vterm(host, args.jobs)
            variants = [v.strip() for v in args.variants.split(",") if v.strip()]
            build_commands(host, args.board, variants, vterm, args.jobs)
        elif args.cmd == "ssh":
            boards = [b.strip() for b in args.boards.split(",") if b.strip()]
            build_ssh(args.ssh_dir.resolve(), args.host_dir.resolve(), boards, args.jobs)
        return 0
    except RuntimeError as exc:
        print(f"Host build failed: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
