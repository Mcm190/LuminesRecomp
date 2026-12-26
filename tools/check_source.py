#!/usr/bin/env python3
"""Check the staged files before a commit: only source, text, fonts and the README's pictures, nothing of the game.

Stops on: a file outside the known folders or of an unknown type, a binary, a game or program signature (NUP, NSO, NCA,
PFS0, ELF, PE...), generated game code (recomp/gen.py's marker), a console key, or a very large file.

Usage: python3 tools/check_source.py
"""

import re
import subprocess
import sys
from pathlib import PurePosixPath

ROOTS = {"docs", "gpu", "packaging", "src", "tests", "third_party", "tools", ".github"}
TOP = {"README.md", "CREDITS.md", "CHANGELOG.md", "LICENSE", "NOTICE", "VERSION", ".gitignore", ".gitmodules", ".recomp.json",
       "recomplauncher.json", "build.sh"}  # fmt: skip
TEXT = {".c", ".cpp", ".h", ".hpp", ".inc", ".py", ".sh", ".ps1", ".txt", ".md", ".tsv", ".toml", ".json", ".yml", ".po",
        ".pot", ".rc", ".manifest", ".svg", ".patch", ".comp", ".frag", ".vert", ".glsl", ".hlsl", ".cmake", ".tesc",
        ".tese", ".geom", ".mesh", ".task", ".def", ".desktop", ".in", ".hpp11"}  # fmt: skip
MAGIC = (b"NUP\x01", b"NXAR", b"NSO0", b"NRO0", b"NCA", b"PFS0", b"HFS0", b"META", b"\x7fELF", b"MZ", b"SHN!", b"SARC",
         b"Yaz0", b"\x28\xb5\x2f\xfd", b"PK\x03\x04", b"7z\xbc\xaf", b"\x1f\x8b", b"\x4f\x15\x3d\x1d", b"\x7fPKG", b"\x7fCNT", b"\0PSF", b"BBPROBE", b"BBCONT", b"UnityFS")  # fmt: skip
KEY = re.compile(rb"^\s*\w*(?:key|kek|master|titlekek)\w*\s*=\s*[0-9a-fA-F]{32,64}\s*$", re.MULTILINE)
LIMIT = 2 << 20


def git(*args: str) -> bytes:
    return subprocess.check_output(["git", *args])


def problem(name: str, mode: str, data: bytes) -> str:
    path = PurePosixPath(name)
    if mode == "160000":
        return ""  # a submodule
    if mode not in ("100644", "100755"):
        return "not a plain file"
    if name not in TOP and path.parts[0] not in ROOTS:
        return "outside the project's folders"
    if path.suffix == ".ttf" and path.parts[:3] == ("gpu", "third_party", "fonts"):
        return ""
    if name == "packaging/icon/icon.ico":
        return "" if data[:4] == b"\0\0\1\0" else "not an icon"
    if path.suffix in (".png", ".jpg"):
        good = data[:4] == b"\x89PNG" or data[:3] == b"\xff\xd8\xff"
        return "" if good and path.parts[0] in ("docs", "packaging") else "a picture outside docs/images"
    if name not in TOP and path.suffix not in TEXT and not re.search(r"LICENSE|COPYING", path.name):
        return "an unknown type of file"
    if data.startswith(MAGIC):
        return "a game file, program or archive"
    if b"\0" in data:
        return "a binary"
    if KEY.search(data):
        return "looks like a console key"
    if len(data) > LIMIT:
        return f"larger than {LIMIT >> 20} MiB"
    try:
        data.decode("utf-8")
    except UnicodeDecodeError:
        return "not UTF-8 text"
    return ""


def main() -> None:
    bad, n = [], 0
    for line in git("ls-files", "-s", "-z").split(b"\0"):
        if not line:
            continue
        meta, name = line.decode().split("\t", 1)
        mode, oid, _ = meta.split()
        n += 1
        if why := problem(name, mode, b"" if mode == "160000" else git("cat-file", "blob", oid)):
            bad.append(f"  {name}: {why}")
    if bad:
        sys.exit("Not ready to commit:\n" + "\n".join(bad))
    print(f"{n} staged files checked: nothing of the game")


if __name__ == "__main__":
    main()
