# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the feusz wheels for Linux or macOS, with the libraries they need.

    python tools/wheel/build_unix.py --qt <prefix> --vcpkg <root> \\
        [--out dist] python3.12 python3.13 ...

Makes one wheel for each Python given. --qt is what build_qt.py installed.
On Linux run it in a manylinux image: auditwheel names the oldest glibc the
wheel works with. On macOS set MACOSX_DEPLOYMENT_TARGET to the oldest
version, for Qt and vcpkg too; delocate refuses libraries that need a newer
one.
"""

import argparse
import glob
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

MACOS = sys.platform == "darwin"


def run(*args, **env):
    print("+", " ".join(args), flush=True)
    subprocess.run(args, check=True, env=dict(os.environ, **env))


def with_expat(folder, patchelf):
    """fontconfig and Expat in `folder`, so that auditwheel takes both.

    auditwheel leaves Expat out, as every Linux should have it, but small
    images (python:3.13-slim) do not, and the import failed there. Under
    another name it is put in the wheel like any other library.
    """
    os.makedirs(folder)
    cache = subprocess.run(["/sbin/ldconfig", "-p"], check=True, capture_output=True,
                           text=True).stdout
    copies = {}
    for name in ("libfontconfig.so.1", "libexpat.so.1"):
        found = [line.split(" => ")[1] for line in cache.splitlines()
                 if line.split()[:1] == [name] and "x86-64" in line]
        if not found:
            sys.exit(f"{name} was not found")
        copies[name] = name.replace("libexpat", "libexpat_feusz")
        shutil.copy(found[0], os.path.join(folder, copies[name]))
    expat = copies["libexpat.so.1"]
    run(patchelf, "--set-soname", expat, os.path.join(folder, expat))
    run(patchelf, "--replace-needed", "libexpat.so.1", expat,
        os.path.join(folder, "libfontconfig.so.1"))


def check(wheel):
    """What must be in it, and what must not."""
    names = zipfile.ZipFile(wheel).namelist()
    for part in ("libQt6Core_feusz", "libQt6Gui_feusz", "libQt6Svg_feusz", "qoffscreen",
                 "qtiff", "qwebp", "feusz/commands.py", "feusz/data.py"):
        if not any(part in n for n in names):
            sys.exit(f"{wheel}: no {part}")
    if not MACOS and not any("libexpat_feusz" in n for n in names):
        sys.exit(f"{wheel}: no Expat")
    for part in ("libpython", "libQt6Widgets", "libGL.", "libstdc++"):
        if any(part in n for n in names):
            sys.exit(f"{wheel}: has {part}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("pythons", nargs="+")
    ap.add_argument("--qt", required=True)
    ap.add_argument("--vcpkg", required=True)
    ap.add_argument("--out", default="dist")
    a = ap.parse_args()
    top = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    out, qt, vcpkg = (os.path.abspath(p) for p in (a.out, a.qt, a.vcpkg))
    os.makedirs(out, exist_ok=True)
    cmake_args = (f"-DCMAKE_PREFIX_PATH={qt} "
                  f"-DCMAKE_TOOLCHAIN_FILE={vcpkg}/scripts/buildsystems/vcpkg.cmake "
                  "-DFEUSZ_WHEEL_REQUIRE_QT_INFIX=ON")
    for python in a.pythons:
        with tempfile.TemporaryDirectory() as tmp:
            venv = os.path.join(tmp, "venv")
            run(python, "-m", "venv", venv)
            py = os.path.join(venv, "bin", "python")
            tools = ["delocate"] if MACOS else ["auditwheel", "patchelf"]
            run(py, "-m", "pip", "install", "-q", "scikit-build-core>=0.10", "nanobind>=3.1,<4",
                "numpy", "ninja", *tools)
            path = os.pathsep.join([os.path.join(venv, "bin"), os.environ["PATH"]])
            built, ready = os.path.join(tmp, "built"), os.path.join(tmp, "ready")
            run(py, "-m", "pip", "wheel", top, "--no-build-isolation", "--no-deps", "-w", built,
                CMAKE_ARGS=cmake_args, CMAKE_GENERATOR="Ninja", PATH=path)
            wheel, = glob.glob(os.path.join(built, "*.whl"))
            # (Qt's plugins no longer lie beside its libraries)
            if MACOS:
                run(os.path.join(venv, "bin", "delocate-wheel"), "-w", ready, "-v", wheel,
                    DYLD_LIBRARY_PATH=os.path.join(qt, "lib"))
            else:
                system = os.path.join(tmp, "system")
                with_expat(system, os.path.join(venv, "bin", "patchelf"))
                folders = [system, os.path.join(qt, "lib"), os.environ.get("LD_LIBRARY_PATH")]
                run(py, "-m", "auditwheel", "repair", "-w", ready, wheel, PATH=path,
                    LD_LIBRARY_PATH=os.pathsep.join(filter(None, folders)))
            wheel, = glob.glob(os.path.join(ready, "*.whl"))
            check(wheel)
            shutil.move(wheel, os.path.join(out, os.path.basename(wheel)))
            print("made", os.path.basename(wheel), flush=True)


if __name__ == "__main__":
    main()
