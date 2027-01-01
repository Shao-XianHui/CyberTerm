"""Validate the catalog against the actual U8g2 font supplied with this board."""
import ast
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MESSAGES = ROOT / "CyberTerm/firmware/CyberTerm/src/services/Messages.h"
FONTS = ROOT / ".cyberterm/ESP32-S3-RLCD-4.2/examples/arduino/libraries/U8g2/src/clib/u8g2_fonts.c"


def glyphs():
    source = FONTS.read_bytes().split(b"const uint8_t u8g2_font_wqy16_t_gb2312[", 1)[1]
    source = source.split(b"const uint8_t", 1)[0]
    data = b"".join(ast.literal_eval("b" + s.decode("ascii"))
                    for s in re.findall(rb'"(?:\\.|[^"\\])*"', source)[1:])
    # U8g2 uses big-endian offsets. Skip the 23-byte font header and
    # the Unicode lookup table, then read (codepoint, record size) pairs.
    pos = 23 + int.from_bytes(data[21:23], "big")
    pos += int.from_bytes(data[pos:pos+2], "big")
    while cp := int.from_bytes(data[pos:pos+2], "big"):
        yield chr(cp)
        size = data[pos+2]
        assert size >= 3
        pos += size


def main():
    ids, chars = set(), set()
    # Tutor.h reserves 368 px for labels and footer. TextRenderer uses 8/16 px.
    tutor = (MESSAGES.parents[2] / "Tutor.h").read_text(encoding="utf8")
    fixed = set(re.findall(r"(?:drawLabel\(g,[^;]*?|help\s*=\s*)CT_TEXT\((\w+)\)", tutor))
    assert {"TutorIntroKeys", "TutorExitKeys", "TutorDomains", "TutorTerminalInput"} <= fixed
    fmt = re.compile(r"%[-.0-9*]*[csdu%]")
    for line in MESSAGES.read_text(encoding="utf8").splitlines():
        if not line.startswith("CT_STRING("):
            continue
        key, pair = line[10:-1].split(",", 1)
        en, zh = ast.literal_eval(pair.strip())
        assert en and zh and key not in ids, key
        assert fmt.findall(en) == fmt.findall(zh), key
        if key in fixed:
            for text in (en, zh):
                width = sum(8 if c.isascii() else 16 for c in text)
                assert width <= 368, f"{key}: {width}px exceeds tutor label width"
        ids.add(key)
        chars.update(c for c in zh if ord(c) > 127)
    assert fixed <= ids, fixed - ids
    print(f"PASS {len(fixed)} bilingual tutor labels and footers")
    registry = (MESSAGES.parent.parent / "modules/Modules.h").read_text(encoding="utf8")
    manuals = re.findall(
        r'^\{"([^"]+)","[^"]*",CT::I18n::TextId::(\w+),([^,]+),[^\n]+\n "([^"]+)"\},$',
        registry, re.M)
    stubs = registry.count("NotBuilt") + registry.count("LegacyBlocked")
    assert len(manuals) == registry.count("CT::I18n::TextId::") - stubs
    names = {name for name, *_ in manuals}
    assert len(names) == len(manuals)
    for name, usage, policy, entry in manuals:
        example, en, zh = entry.split(r"\0")
        assert usage in ids and example and en and zh and en != zh, name
        verb, _, args = example.partition(" ")
        assert verb in names and verb == name, name
        assert "NoArgs" not in policy or not args, name
        if verb in {"ls", "ll", "cat", "cd", "cp", "mv", "ed", "mkdir", "rm", "touch", "source", "view", "ssh"}:
            paths = args.split()
            assert len(paths) == (2 if verb in {"cp", "mv"} else 1), name
            assert all(path.split("/")[1] in {"connections", "dev", "proc", "mnt"} for path in paths)
            if len(paths) == 2:
                assert paths[0].split("/")[1] == paths[1].split("/")[1], name
        if verb == "man":
            assert args in names
        if verb in {"history", "ping", "set", "language", "sound"}:
            grammar = {"history": "-c", "ping": r"-c [1-9][0-9]? [a-z.]+",
                       "set": "idle=(0|3|5|10|15)", "language": "en_US|zh_CN", "sound": "on|off|toggle"}
            assert re.fullmatch(grammar[verb], args), name
        if verb == "scp":
            assert re.fullmatch(r"/mnt/sd/\S+ [a-z]+:/\S+", args)
        assert not any(secret in example for secret in ("@", "-----", "passwd ", "pin ")), name
        chars.update(c for c in zh if ord(c) > 127)
    print(f"PASS {len(manuals)} bilingual manuals")
    # UX-05: verify SCP limit strings match Scp.h CT_SCP_LIMIT (single source of truth).
    scp_h = (MESSAGES.parent / "Scp.h").read_text(encoding="utf8")
    m_lim = re.search(r"#define\s+CT_SCP_LIMIT\s+(\d+)ULL", scp_h)
    assert m_lim, "CT_SCP_LIMIT not found in Scp.h"
    scp_mib = int(m_lim.group(1)) // (1024 * 1024)
    msgs_raw = MESSAGES.read_text(encoding="utf8")
    for key in ("ScpLimit", "UsageScp"):
        m_msg = re.search(rf'CT_STRING\({key},\s*"([^"]+)",\s*"([^"]+)"\)', msgs_raw)
        assert m_msg, f"Missing {key} in Messages.h"
        assert f"{scp_mib} MiB" in m_msg.group(1) and f"{scp_mib} MiB" in m_msg.group(2), (
            f"{key} out of sync with CT_SCP_LIMIT ({scp_mib} MiB): {m_msg.groups()}"
        )
    scp_man = [entry for name, _, _, entry in manuals if name == "scp"]
    assert scp_man and f"{scp_mib} MiB" in scp_man[0], "scp manual out of sync with CT_SCP_LIMIT"
    if not FONTS.exists():
        print("SKIP font check: board libraries not installed")
        return
    available = set(glyphs())
    missing = chars - available
    assert not missing, "Missing glyphs: " + "".join(sorted(missing))
    print(f"PASS i18n: {len(ids)} bilingual entries, {len(chars)} distinct non-ASCII glyphs")


if __name__ == "__main__":
    main()
