#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the Windows installer (packaging/windows/feusz.iss): install Feusz,
run it, install it again over itself, and uninstall it.

    python -I tools/packaging/installer_test.py SETUP OUTDIR

It installs for the current user, into OUTDIR, and changes the user's start
menu and registry (file types, Office). It stops at once if Feusz was installed
by the installer already. Office's registration of another copy of Feusz is
put back at the end.
"""

import os
import pathlib
import re
import shutil
import subprocess
import sys
import time
import winreg

HERE = pathlib.Path(__file__).resolve().parent
CLASSES = r"Software\Classes"
SERVER = CLASSES + r"\CLSID\{070e864c-12a9-4515-838f-455fc402f887}\LocalServer32"
UNINSTALL = r"Software\Microsoft\Windows\CurrentVersion\Uninstall"
START_MENU = pathlib.Path(os.environ["APPDATA"]) / "Microsoft/Windows/Start Menu/Programs/Feusz.lnk"
QUIET = ["/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"]


def value(key, name=""):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key) as k:
            return winreg.QueryValueEx(k, name)[0]
    except FileNotFoundError:
        return None


def has_key(key):
    try:
        winreg.OpenKey(winreg.HKEY_CURRENT_USER, key).Close()
        return True
    except FileNotFoundError:
        return False


def app_key():
    """The uninstaller's key, by the id in the installer's script."""
    script = (HERE.parents[1] / "packaging/windows/feusz.iss").read_text(encoding="utf-8")
    return UNINSTALL + "\\" + re.search(r'#define Id "(.*)"', script)[1] + "_is1"


def file_types():
    """What the registry has for the types of documents."""
    return {e: (value(CLASSES + "\\" + e), has_key(CLASSES + "\\" + e),
                value(CLASSES + "\\" + e + r"\OpenWithProgids", "Feusz.Document"))
            for e in (".fsz", ".fszh5", ".vsz", ".vszh5")}


def main():
    # (paths may have letters that the console's encoding has not)
    sys.stdout.reconfigure(errors="backslashreplace")
    setup = pathlib.Path(sys.argv[1]).resolve()
    out = pathlib.Path(sys.argv[2]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    # (a space and a letter outside ASCII, as in many users' names)
    app = out / "Feusz \u00e9"
    program = app / "bin" / "feusz.exe"
    server = app / "bin" / "feusz_ole.exe"
    key = app_key()
    if has_key(key) or app.exists() or START_MENU.exists():
        print("Feusz is installed already: nothing was changed")
        return 2
    before = file_types()
    office = value(SERVER)
    failures = []

    def check(ok, what):
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failures.append(what)

    def install(log, *options):
        return subprocess.run([str(setup), *QUIET, "/DIR=" + str(app), "/LOG=" + str(out / log),
                               *options], timeout=600).returncode

    def uninstall():
        # (the uninstaller continues in a copy of itself, which removes it last,
        # a moment after it has ended)
        path = app / "unins000.exe"
        code = subprocess.run([str(path), *QUIET, "/LOG=" + str(out / "uninstall.log")],
                              timeout=600).returncode
        end = time.monotonic() + 20
        while code == 0 and path.exists() and time.monotonic() < end:
            time.sleep(0.2)
        return code

    try:
        check(install("install.log", "/TASKS=office") == 0, "installed")
        check(program.is_file() and START_MENU.is_file(), "the program and its start menu entry")
        check(value(SERVER) == '"%s" -Embedding' % server, "Office starts this Feusz' server")
        command = value(CLASSES + r"\Feusz.Document\shell\open\command")
        check(command == '"%s" "%%1"' % program, "documents open in it: %s" % command)
        types = file_types()
        check(all(types[e][0] == "Feusz.Document" for e in (".fsz", ".fszh5")),
              "its own documents are Feusz'")
        check(all(types[e][0] == before[e][0] and types[e][2] is not None
                  for e in (".vsz", ".vszh5")), "Veusz' are only offered to it")
        r = subprocess.run([sys.executable, "-I", str(HERE / "smoke_test.py"), str(program),
                            str(out / "smoke")])
        check(r.returncode == 0, "the installed Feusz works")

        # While its server runs, nothing is changed
        stale = app / "bin" / "python" / "stale.py"
        stale.write_text("", encoding="utf-8")
        own = app / "bin" / "examples" / "my own.fsz"
        own.write_text("Add('page')\n", encoding="utf-8")
        running = subprocess.Popen([str(server), "-Embedding"])
        try:
            check(install("in-use.log") != 0 and stale.exists(), "not updated while in use")
            check(uninstall() != 0 and program.is_file() and has_key(key), "nor uninstalled")
        finally:
            running.kill()
            running.wait()

        check(install("update.log", "/TASKS=") == 0, "installed over itself")
        check(not stale.exists(), "without the files of the version before")
        check(own.exists(), "and with the user's")
        check(value(SERVER) is None, "Office's registration removed when not wanted")
        # (captured: without an output, Feusz shows it in a window and waits)
        r = subprocess.run([str(program), "--version"], timeout=60, capture_output=True, text=True)
        check(r.returncode == 0 and r.stdout.startswith("Feusz "), "it still starts")

        # Another copy's registration is not touched by uninstalling
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, SERVER) as k:
            winreg.SetValueEx(k, "", 0, winreg.REG_SZ, r'"C:\another\feusz_ole.exe" -Embedding')
        check(uninstall() == 0, "uninstalled")
        check(value(SERVER) == r'"C:\another\feusz_ole.exe" -Embedding',
              "another copy still serves Office")
        check(not has_key(key) and not START_MENU.exists(), "no entry is left")
        check(not has_key(CLASSES + r"\Feusz.Document") and file_types() == before,
              "the file types are as before")
        left = [str(p.relative_to(app)) for p in app.rglob("*") if p.is_file()]
        check(left == [str(own.relative_to(app))], "only the user's file is left: %s" % left[:5])

        # Uninstalling the copy that serves Office ends that
        check(install("again.log", "/TASKS=office") == 0 and value(SERVER) is not None
              and uninstall() == 0 and value(SERVER) is None, "Office's registration goes with it")
    finally:
        if (app / "unins000.exe").exists():
            uninstall()
        other = re.match(r'"([^"]+)"', office or "")
        if other and pathlib.Path(other[1]).is_file():
            subprocess.run([other[1], "-regserverperuser"], timeout=60)
            check(value(SERVER) == office, "Office's registration put back")
        elif value(SERVER) == r'"C:\another\feusz_ole.exe" -Embedding':
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, SERVER)
            winreg.DeleteKey(winreg.HKEY_CURRENT_USER, SERVER.rpartition("\\")[0])
    shutil.rmtree(app, ignore_errors=True)

    if failures:
        print("%d check(s) failed" % len(failures))
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
