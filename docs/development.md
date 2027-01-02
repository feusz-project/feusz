# Developing Feusz

Feusz uses C++20 and Qt 6 for the desktop application and embeds CPython.
Run the commands below from the repository root. For the desktop application
packages, see [Releases](https://github.com/feusz-project/feusz/releases).

[Build and test](#building) · [Packaging](#program-packages) ·
[Python](#python-package) · [Windows OLE](#ole-plots-windows-prototype) ·
[Repository layout](#repository-layout)

## Building

Requirements: CMake ≥ 3.21, a C++20 compiler, Qt ≥ 6.8 (Core, Gui,
Network, PrintSupport, Svg, Widgets and, for the tests, Test; its Image
Formats module for TIFF and WebP export, and its Linguist tools for the
translations),
Python ≥ 3.12 with its development files and numpy
(nanobind is downloaded at configure time), and the HDF5 C library.
Use `-DFEUSZ_WITH_PYTHON=OFF` to build without Python; documents that are
Python programs then cannot be opened. `-DPython_EXECUTABLE=...` selects
the Python to embed. For test builds, check that `python -I -c "import numpy"`
works with that interpreter. If you use a virtual environment, the embedded
interpreter also needs numpy in the base Python installation. CMake prints
the base directory and checks imports at configure time. Use a fresh build
directory when changing Python installations.

HDF5 is installed with [vcpkg](https://vcpkg.io) from `vcpkg.json`, which
pins the vcpkg baseline: give CMake vcpkg's toolchain file and it builds
HDF5 when configuring. A system HDF5 package (e.g. `libhdf5-dev`) is used
when there is no vcpkg toolchain. Use `-DFEUSZ_WITH_HDF5=OFF` to build
without HDF5; HDF5 imports in documents are then kept but not read.

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/<platform> \
      -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build
ctest --test-dir build --output-on-failure
```

On Windows with Visual Studio and Ninja, run the following from the project
root in PowerShell. Set `QT_ROOT_DIR` to the Qt kit directory and
`VCPKG_ROOT` to the vcpkg checkout. Use a Python with its development
headers and import libraries. The helper starts the x64 developer tools
if needed and uses UTF-8 for both configuration and incremental builds.

```powershell
$python = python -I -c "import sys; print(sys.executable)"
.\tools\ci\msvc-cmake.cmd -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_PREFIX_PATH=$env:QT_ROOT_DIR" "-DPython_EXECUTABLE=$python" `
    "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
.\tools\ci\msvc-cmake.cmd --build build-release --parallel 4
.\tools\ci\msvc-cmake.cmd --build build-release --target test
```

With CTest on your PATH, use `ctest --test-dir build-release -j 4 --output-on-failure`
for parallel tests. Qt Test logs are under `Testing/Qt` in the build tree.
On Windows, CTest sets the Qt DLL path and gives each test its own profile
under `Testing/profiles`. Run through CTest to get this environment.

## Translations

Feusz carries Veusz' translations (`translations/feusz_<language>.ts`)
and builds them in when Qt's Linguist tools are installed. Choose the
language in Edit > Preferences > View (or `--translation ja`); a `.qm`
file of one's own may be given instead, as in Veusz. To bring the
translations up to date after Feusz' texts change:

```sh
python tools/spec_extract/extract_spec_texts.py   # when spec/*.json changed
cmake --build build --target update_translations
python tools/translations/import_veusz.py <veusz>/translation
cmake --build build --target update_translations
```

The settings' names and descriptions shown come from the widget specs;
`extract_spec_texts.py` lists them in `src/app/spectexts.cpp` for lupdate.
lupdate adds Feusz' new texts, `import_veusz.py` fills those without a
translation with Veusz' own translation of the same text, and lupdate
again writes the files in Qt's form. Texts Feusz added are left for
translators (Qt Linguist).

## Program packages

Feusz installs as a program that runs on its own, with the Python it
embeds and numpy (`cmake/FeuszPackaging.cmake`):

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DFEUSZ_BUNDLE_PYTHON=ON
cmake --build build-release
cmake --install build-release --component app --prefix <dir>
cmake --install build-release --component bundled_python --prefix <dir>
python -I tools/packaging/smoke_test.py <dir>/bin/feusz.exe <outdir>   # optional check
```

The Python copied is the one Feusz was built with (with numpy installed
in it); Feusz finds it beside its program (`bin/python` on Windows,
`Contents/Resources/python` in the macOS bundle, `lib/feusz/python` on
Linux), and `FEUSZ_PYTHONHOME` overrides it (a Python of the same version).
To use other Python packages in Feusz, such as iminuit, install them with
the same version of Python into the folder of your own that Help > Python
Diagnostics names:

```sh
python3.13 -m pip install --target "<folder>" iminuit
```

Feusz looks there last, when it starts. The workflow
`.github/workflows/release.yml` makes the packages on GitHub Actions: an
installer and a zip for Windows (x64), an AppImage for Linux (x86_64) and disk
images for macOS on Intel (`x86_64`) and Apple silicon (`arm64`), each checked
by `smoke_test.py`. A tag `v*` makes a draft release with those for Windows and
Linux, and adds the disk images that could be built. To add one later, re-run
the failed jobs, or run the workflow manually with the release tag. The packages lack
publisher signatures and may trigger operating system warnings.

The Windows installer (`packaging/windows/feusz.iss`, made with
[Inno Setup](https://jrsoftware.org/isinfo.php) 6 from the same folder as the zip)
installs for the current user, without administrator rights:

- Feusz is in the start menu, and `.fsz` and `.fszh5` documents open in it. For
  `.vsz` and `.vszh5` it is offered in **Open with**; they stay with Veusz.
- Plots in Word and PowerPoint can be edited, unless this is switched off.
- A newer installer replaces the version before. Close Feusz first.
- Uninstall it in Windows' settings. Your preferences and plugins are kept.

`tools/packaging/installer_test.py` installs, updates and uninstalls it.
After a change of `feusz.svg`, `tools/packaging/make_icon.py` makes `feusz.ico`, the
icon of the Windows programs.

With the zip, for editable Office plots, run
`bin\feusz_ole.exe -regserverperuser` from the extracted folder.
Run `bin\feusz_ole.exe -unregserverperuser` before deleting that folder.

## Manual

`docs/` is also a manual with search and a page for each widget and each
command, and a gallery of the figures in `examples/gallery`. The descriptions
are those in `src/pymodule/feusz` and `spec/`, and the gallery is made from the
index in `examples/gallery/README.md`; Feusz need not be built:

```console
python -m pip install -r docs/requirements.txt
python -m sphinx -W -b html docs out/manual
```

Pushing to `main` puts it on <https://feusz-project.github.io/feusz/>
(`.github/workflows/docs.yml`).

`docs/index.md` and `docs/python.md` are for the manual; the other pages can be
read on GitHub as well.

## Python package

`import feusz` builds documents with Veusz' commands from an ordinary
Python and draws them without a screen. `python -m pip install feusz` installs the
released version:

```python
import feusz
doc = feusz.Document()
doc.Add('page'); doc.To('page1'); doc.Add('graph'); doc.To('graph1')
doc.SetData('x', [1, 2, 3]); doc.SetData('y', [1, 4, 9])
doc.Add('xy', xData='x', yData='y')
doc.Export('plot.pdf')      # or .svg, .emf, .png, ...
```

Documents made this way are trusted: their expressions may use all of
Python. Those read with `Load()` are not, unless you pass `trusted=True`.
A file that is a Python program (with loops or imports, for example) is
refused without `trusted=True`, and run with it. Veusz' `Load()` always
runs such files, so scripts that load them need the argument in Feusz.

To draw on other threads (a web server, a thread pool), call
`feusz.init_drawing()` on the main thread first.

`help(feusz.Document)` lists the commands with their arguments. Editors and
Jupyter complete them.

`Export()` takes the options of Veusz' command; pictures are transparent
unless `backcolor` is given. Grey output (`color=False`), EPS and PostScript
are not supported. `Save(name, mode='hdf5')` or `mode='fsz'` chooses the format
whatever the name is; names ending in `.vsz` or `.vszh5` are refused, as Feusz
only opens these.

Veusz' embedding interface is `feusz.embed` (`Embedded`, with `Root`
nodes); `feusz.embed.install_as_veusz()` lets programs that `import
veusz.embed` run unchanged. No window is shown yet.

A development build puts the package in `build/python` (add it to
`PYTHONPATH`). `pip wheel .` builds a wheel with scikit-build-core (pass
the Qt and vcpkg paths in `CMAKE_ARGS`); on Windows it holds the Qt,
HDF5 and C++ runtime libraries the package needs and Qt's plugins.
Build the Qt it bundles with `tools/wheel/build_qt.py`: its libraries
carry an infix (`Qt6Core_feusz.dll`), so `import feusz` works beside PyQt
or PySide in one Python; pass `-DFEUSZ_WHEEL_REQUIRE_QT_INFIX=ON` to
refuse any other Qt.

On Linux and macOS, `tools/wheel/build_unix.py` makes wheels with the
libraries they need in them, one for each Python given. Linux wheels are built
in a manylinux image, for glibc 2.28 or newer; macOS wheels are for macOS 14 or
newer. The workflow `wheels.yml` has the whole procedure and tests the wheels
on machines without Qt, and beside PyQt6 and PySide6. Started by hand (Actions >
Wheels > Run workflow), it also publishes them on TestPyPI or PyPI if all tests
passed and the sources are those of the version's tag.

`python -m build --sdist` makes the source package, which has what the wheel is
made of and its tests, but not the application. `pyproject.toml` lists the folders
in it. `python tools/wheel/check_sdist.py dist/feusz-….tar.gz` checks that they are
all there and that nothing else is, such as files git does not track. The Windows
wheels in `wheels.yml` are built from it.

On Linux and macOS the package draws without a screen, whatever
`QT_QPA_PLATFORM` says, unless the program has made its own Qt application
with the same Qt.

## OLE plots (Windows prototype)

On Windows the build also makes `feusz_ole` (`-DFEUSZ_BUILD_OLE=OFF`
leaves it out), a small local OLE server (no ActiveQt) which lets Word,
PowerPoint and other OLE containers hold Feusz plots. Building never
registers it (the installer does): run
`feusz_ole -regserverperuser` once (`-unregserverperuser` to remove it;
both also remove what the earlier ActiveQt prototype registered), then
use Insert > Object > "Feusz Plot".

- The plot's document is kept in the containing file and read as
  commands only, never as Python.
- The container shows the first page as vector EMF, drawn by the Feusz
  that edited the plot (with its expressions, function plots and fits
  evaluated there) and kept with the plot; `feusz_ole` itself evaluates
  nothing, and draws plots without such a presentation (new ones, and
  ones from before it) without expressions.
- The object's size is the page's; resizing it in the container scales
  it like a picture, and the page's own size is set in Feusz.
- Double-clicking opens the plot in the `feusz` beside `feusz_ole`,
  linked to the plot by a local socket (a named pipe, this user's only;
  `src/olelink`): each Save there puts the document and its picture into
  the plot, and says so only once the plot has taken it. If the container
  closes the document meanwhile, Feusz says that saves no longer reach it.
- Edit > Copy in Feusz also puts a plot on the clipboard that Word and
  PowerPoint paste as an object to edit: the part copied as a document of
  one page (`src/render/excerpt.h`). A page copied is that page; widgets of one
  page are their part of it, the rest hidden. Data read from files and
  pictures are put in the plot. Widgets of several pages give no plot.
  Other programs get its pictures too (EMF, PNG, a bitmap, made when
  pasted; SVG and Office's "PNG" only when there is no plot to embed, since
  Word and PowerPoint paste those rather than the plot: Copy as Image gives
  them). The status bar says when the plot is too large to embed, when
  feusz_ole is not registered or is gone, and when it is another Feusz's.
- The plot's storage carries its format's version (`src/olestorage`).
  Plots embedded by the ActiveQt prototype used another format and must
  be inserted again. Linking and in-place editing are not supported.

## Repository layout

| Path | Contents |
|---|---|
| `src/core` | Document model: widgets, settings, operations/undo, command interface |
| `src/render` | Drawing: pages to display lists, 3D scenes, and the export formats |
| `src/python` | Embedded CPython runtime (nanobind) |
| `src/pymodule` | The `feusz` Python package (`import feusz`) |
| `src/ole` | OLE plot prototype (native COM, Windows) |
| `src/olestorage` | How OLE stores plots, and the clipboard's objects (Windows) |
| `src/olelink` | The link between the OLE server and the Feusz editing a plot |
| `src/app` | Qt Widgets GUI |
| `translations/` | The translations of the GUI |
| `spec/` | Veusz compatibility specification (generated, see below) |
| `tools/spec_extract` | Extracts the spec from a Veusz source checkout |
| `tools/packaging`, `packaging/`, `cmake/` | Program packages: bundling Python, the smoke test, the Linux desktop entry and file types |
| `tools/ci`, `tools/wheel`, `tools/translations` | Fuzzing and checks for CI, the wheel's Qt, importing Veusz' translations |
| `tests/` | Unit and GUI smoke tests |
| `tests/data/golden` | Veusz example documents with Veusz' own save output and setting values |
| `tests/data/selftests` | Documents of Veusz' self test with Veusz' renderings of them |
| `dev_log/` | The project's plan, knowledge and development log |

### The compatibility spec

`spec/veusz-4.2.1.json` lists every Veusz widget type with its full settings
tree (names, types, defaults, choices, stylesheet links) and the command
signatures. It is generated from the reference implementation and drives
the Feusz document model:

```sh
QT_QPA_PLATFORM=offscreen python tools/spec_extract/extract_veusz_spec.py \
    /path/to/veusz-checkout spec/veusz-4.2.1.json
```

(Requires Python with PyQt6 and numpy; Veusz' C++ extensions need not be built.)

`tools/spec_extract/make_golden.py` likewise loads every example bundled
with Veusz in Veusz itself and records what it saves and the resolved value
of every setting; `test_golden` checks that Feusz reproduces both exactly.
`tools/spec_extract/copy_selftests.py` copies the documents of Veusz' self
test; `test_render` compares Feusz' rendering of them and of the examples
with Veusz' own. Veusz' self test leaves out its 3D examples and
`mathml.vsz`; `tools/spec_extract/make_selftests.py` renders them with a
Veusz build whose C++ helpers are built, with the self test's settings
(`--check` first confirms that build reproduces Veusz' shipped references).
It also renders documents that cannot be published, such as your own:
write their references to a folder (`make_selftests.py <veusz> <dir>
<documents>`, the documents in `<dir>` or its parent) and set
`FEUSZ_COMPARE_EXTRA=<dir>` when running `test_render`. They are compared
and reported (`FEUSZ_COMPARE_VERBOSE=1` for each one), but never fail the
test.

## Further reading

- [Command-line and export options](reference.md#command-line)
- [Document compatibility](veusz.md)
- [Licensing and third-party components](../THIRD_PARTY_LICENSES.md)
