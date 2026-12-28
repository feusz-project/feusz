#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks a source package of feusz: check_sdist.py dist/feusz-1.2.3.tar.gz

Run in the repository. Only files of the repository may be in it, as they are
there, and those the wheel is made of have to be."""

import subprocess
import sys
import tarfile
from pathlib import Path

NEEDED = ("CMakeLists.txt", "LICENSE", "THIRD_PARTY_LICENSES.md", "pyproject.toml",
          "vcpkg.json", "cmake/", "LICENSES/", "spec/", "src/core/", "src/pymodule/",
          "src/python/", "src/render/", "tests/python/", "tools/wheel/")


def files_of(package):
    """{path: content} of the package, without its folder and PKG-INFO."""
    out = {}
    with tarfile.open(package) as tar:
        for member in tar.getmembers():
            if member.isdir():
                continue
            top, _, name = member.name.partition("/")
            if not member.isfile() or top != Path(package).name.removesuffix(".tar.gz"):
                raise SystemExit("%s: not a file of the package" % member.name)
            if name != "PKG-INFO":
                out[name] = tar.extractfile(member).read()
    return out


def problems(files, tracked):
    out = ["%s is not in the repository" % n for n in files if n not in tracked]
    out += ["%s is not as in the working copy" % n for n, data in files.items()
            if n in tracked and Path(n).read_bytes() != data]
    for start in NEEDED:
        # (all of a folder)
        wanted = [n for n in tracked if n == start or start.endswith("/") and n.startswith(start)]
        out += ["%s is missing" % n for n in wanted or [start] if n not in files]
    return out


if __name__ == "__main__":
    tracked = set(subprocess.run(["git", "ls-files", "-z"], check=True, capture_output=True,
                                 encoding="utf-8").stdout.split("\0")) - {""}
    found = files_of(sys.argv[1])
    wrong = problems(found, tracked)
    print("\n".join(wrong) or "%d files, as in the repository" % len(found))
    sys.exit(bool(wrong))
