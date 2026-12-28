# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the figures of the gallery, or those named, each in a process of its own:

    python make.py [name...]
"""

import concurrent.futures
import importlib
import pathlib
import subprocess
import sys
import time

import common

HERE = pathlib.Path(__file__).resolve()


def figures():
    for module in sorted(HERE.parent.glob("figures_*.py")):
        importlib.import_module(module.stem)
    return {f.__name__: f for f in common.FIGURES}


def make(name):
    start = time.monotonic()
    try:
        r = subprocess.run([sys.executable, "-B", str(HERE), "--one", name], capture_output=True,
                           text=True, timeout=60)
        ok, log = r.returncode == 0, r.stdout + r.stderr
    except subprocess.TimeoutExpired:
        ok, log = False, "took more than a minute"
    return name, ok, log.strip(), time.monotonic() - start


def main():
    known = figures()
    if sys.argv[1:2] == ["--one"]:
        known[sys.argv[2]](common.Figure).save()
        return 0
    wanted = [n.replace("-", "_") for n in sys.argv[1:]] or list(known)
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for name, ok, log, seconds in pool.map(make, wanted):
            failed += not ok
            print("%s %5.1f s  %s%s" % ("ok  " if ok else "FAIL", seconds, name, "\n" + log if log else ""), flush=True)
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
