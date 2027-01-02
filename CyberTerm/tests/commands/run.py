"""Run each command in a fresh process. Keep V1.3 compatibility independent of the registry."""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
import subprocess
import sys
from pathlib import Path

BASE = {
    "help": ["h", "?"], "q": ["quit", "q!"], "home": [], "tty": [],
    "accounts": ["ls"], "info": [], "key": [], "sound": [], "scroll": [],
    "bt": [], "wifi": [], "tutor": ["vimtutor"], "clock": ["sleep"],
    "lock": [], "pin": [], "alias": [], "ssh": ["connect"], "add": ["new"], "del": ["rm"],
}
EXTRA = ["objects.repeat", "objects.pc", "objects.safety", "backup.compat", "backup.power", "objects.count", "objects.viewer", "objects.sessions", "objects.shell", "objects.ssh", "tree.paths", "tree.capacity", "tree.power", "sound.invalid", "sound.storage", "sound.menu", "alias.limit", "alias.conflict",
         "set.identity", "set.bounds", "set.menu", "set.script", "set.ssh", "set.pc", "set.storage",
         "del.reorder", "del.cancel", "wifi.cancel", "wifi.join", "bt.confirm",
         "ssh.cancel", "ssh.timeout", "ssh.changed", "ssh.locked", "ssh.offline",
         "pin.denied", "lock.unset", "engine.bounds", "engine.collision", "engine.events",
         "help.last", "env.absent", "engine.overflow", "wifi.timeout", "wifi.failed",
         "ssh.verify", "ssh.busy",
         "sd.nocard", "sd.autohome", "sd.ioerror", "sd.browse",
         "view.long", "view.traverse",
         "source.ctrc", "source.percent", "source.history",
         "source.ssh", "source.ssh.cancel", "source.ssh.guards", "source.ssh.invalid",
         "source.ssh.failnote",
         "pc.echo", "pc.async", "pc.isolation",
         "shell.repl", "shell.scroll", "shell.script", "shell.pc",
         "pc.pin.login", "sdrm.guards", "sd.browser.del", "mv.guards", "view.search",
         "ssh.form.order", "engine.abbrev",
         "ssh.multi.4", "ssh.multi.altscreen", "ssh.multi.bgflood",
         "ssh.multi.isolate", "ssh.multi.churn", "ssh.multi.pin", "ssh.multi.f12bg",
         "backup.roundtrip", "backup.tamper",
         "hostname.id", "hostname.unavailable", "hostname.dhcp", "hostname.settings", "hostname.pc", "hostname.shell", "hostname.header",
         "language.ui", "language.script", "language.ssh", "language.backup", "language.render", "language.pc",
         "vi.accounts", "vi.wifi", "vi.tutor", "vi.repeat", "vi.pc", "vi.files", "vi.backups", "vi.terminals",
         "version.features", "ping.feature", "scp.feature", "ed.guards", "ed.sessions", "cp.guards", "scp.limits",
         "history.ram", "history.sd", "history.faults", "history.swap", "history.security",
         "v22.isolation", "v22.help", "v22.man", "v22.passwd", "v22.ls", "v22.tab", "v22.history", "v22.pc.sync", "v22.cd",
         "v23.fs", "v23.cp", "v23.redir", "v23.text", "v23.sessions", "v23.edge", "v23.pc",
         "v27.prompt", "v27.wrap", "v27.history", "v27.ll", "v27.case", "v27.scp",
         "v31.stream", "v31.auth", "v31.share", "v31.policy",
         "v32.proto", "v32.bridge", "v32.lifecycle", "v32.policy"]
FEATURE_CASES = ["man", "version.features", "ping.feature", "scp.feature", "scp.limits", "sshd", "tunnel", "v31.policy", "v32.policy", "cat", "ed", "cp", "v22.isolation", "v22.help", "v22.man", "v22.passwd", "v23.redir", "v23.cp", "v23.edge", "v27.scp"]
SENSOR = ["env.temp", "env.humidity", "env.unplugged", "env.timeout", "env.help"]


def invoke(variant, name):
    return subprocess.run([str(Path(f"commands-{variant}.exe").resolve()), name],
                          text=True, capture_output=True, timeout=15)


def check_matrix(variant="standard"):
    matrix = Path(__file__).resolve().parents[3] / "docs/V1.9.5命令兼容矩阵.md"
    rows = [line.split("|")[1:-1] for line in matrix.read_text(encoding="utf8").splitlines()
            if line.startswith("|")][2:]
    words = [row[0] for row in rows]
    assert len(words) == len(set(words)) == len(rows) and len(words) >= 222
    result = subprocess.run([str(Path(f"commands-{variant}.exe").resolve()), "--resolve"],
                            input="\n".join(words), capture_output=True, text=True, check=True)
    assert len(result.stdout.splitlines()) == len(rows)
    for row, output in zip(rows, result.stdout.splitlines()):
        vi, sh, exact = row[-3:]
        norm = lambda c: "-" if c == "—" else "!" if ("/" in c or c == "×") else c
        assert output.split() == [norm(vi), norm(sh), norm(exact), norm(exact)], (variant, row, output)
    if variant == "standard":
        print(f"PASS {len(words)} spellings x Vi, Shell, Menu and Script resolution (4 feature variants)")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--case", default="")
    parser.add_argument("--variants", default="standard,none,scp,all,sensor")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 8)
    args = parser.parse_args()
    selected = args.case
    wanted_variants = [v.strip() for v in args.variants.split(",") if v.strip()]
    full_variants = set(wanted_variants) == {"standard", "none", "scp", "all", "sensor"}
    standard = {word: name for name, aliases in BASE.items() for word in [name, *aliases]}
    errors = []
    primary = set()
    production = {}
    audit = Path(__file__).resolve().parents[3] / "docs/V1.9.5交互审计.md"
    audited = [line.split("|")[1] for line in audit.read_text(encoding="utf8").splitlines()
               if line.startswith("|")][2:]
    assert len(audited) == len(set(audited)) == 71

    tasks = []
    for variant in wanted_variants:
        listing = invoke(variant, "--list")
        if listing.returncode:
            print(f"FAIL {variant}: invalid registry", listing.stderr)
            return 1
        registry = dict(line.split() for line in listing.stdout.splitlines())
        if variant == "standard":
            production = registry
            check_matrix(variant)
            primary = set(production.values())
            assert set(audited) == primary | {"scp"}
            for name in standard:
                if registry.get(name) != (name if name in ("ls","rm") else standard[name]):
                    errors.append(f"registry {name}: expected {standard.get(name)}, got {registry.get(name)}")
            # Every new spelling automatically gets a case, which must have
            # an independent behavioral assertion in the desktop runner.
            cases = [*production, *EXTRA, "boot.pin", "boot.first", "menu.touch", "home.grid"]
        elif variant in ("none", "scp", "all"):
            check_matrix(variant)
            if variant == "none":
                assert "ping" not in registry and "scp" not in registry and "sshd" not in registry and "tunnel" not in registry
            elif variant == "scp":
                assert "ping" not in registry and "scp" in registry and "sshd" not in registry and "tunnel" not in registry
            elif variant == "all":
                assert "ping" in registry and "scp" in registry and "sshd" in registry and "tunnel" in registry
            cases = FEATURE_CASES
        else:
            if production and registry != {**production, "env": "env"}:
                errors.append("sensor module altered the base registry or failed to register")
            cases = SENSOR
        if variant != "sensor":
            cases = [*cases, "vfs.paths", "vfs.nodes", "vfs.tab", "vfs.lock", "feedback.local", "feedback.human", "feedback.machine", "ed.copylogin", "alias.dots",
                     "ssh.temporary", "ssh.port", "ssh.pinned", "ssh.tempkey",
                     *(f"feedback.{lang}.{cmd}" for lang in ("en", "zh") for cmd in audited)]
        device_cases = (["m4.discovery", "m4.gpio", "m4.serial", "m4.bus", "m4.protocol", "m4.resources"]
                        if variant == "sensor" else ["m4.closed"])
        for name in [*cases, *device_cases, "v30.core", "v30.window", "v30.route", "v30.home", "v30.review"]:
            if selected and name != selected and not name.startswith(selected + "."):
                continue
            tasks.append((variant, name))

    count = len(tasks)
    passed = set()
    passed_runs = 0
    if not count:
        errors.append(f"unknown case: {selected}")
    else:
        def run_one(item):
            variant, name = item
            try:
                r = invoke(variant, name)
            except subprocess.TimeoutExpired:
                return variant, name, f"{name}: timeout"
            if r.returncode:
                return variant, name, f"{variant}/{name}: {r.stderr.strip() or r.returncode}"
            return variant, name, None

        workers = max(1, min(args.jobs, count))
        if workers == 1:
            results = [run_one(t) for t in tasks]
        else:
            results = []
            with ThreadPoolExecutor(max_workers=workers) as pool:
                futs = [pool.submit(run_one, t) for t in tasks]
                for fut in as_completed(futs):
                    results.append(fut.result())
        for variant, name, err in results:
            if err:
                errors.append(err)
            else:
                passed.add(name)
                passed_runs += 1
                if selected:
                    print("PASS", name)
    if not selected and "standard" in wanted_variants:
        missing = set(standard) - passed
        if missing:
            errors.append("missing or failed V1.3 cases: " + ", ".join(sorted(missing)))
        untested = production.keys() - passed
        if untested:
            errors.append("untested or failing registrations: " + ", ".join(sorted(untested)))
        print(f"Commands {len(passed & primary)}/{len(primary)}, V1.3 spellings {len(passed & standard.keys())}/{len(standard)}")
    for error in errors:
        print("FAIL", error, file=sys.stderr)
    mode_tag = "" if full_variants else f" (dev: {','.join(wanted_variants)})"
    print(f"Command cases{mode_tag}: {passed_runs}/{count} passed")
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())
