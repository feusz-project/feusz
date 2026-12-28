# Plugins: what is decided, and import plugins first

2026-12-28. This follows three proposals, by Opus (`plugin_spec_Opus.md`), Astra and
Neon. Where they differ, this page counts. All steps are built.

**Decided by the owner**

1. What a plugin gave is always saved in the document.
2. Plugins do not run for a document that is not trusted.
3. Import plugins (`ImportFilePlugin`) are built first.

The rest is proposed, and settled unless the owner objects.

## What changes from Veusz

**Documents and the five built-in plugins: nothing. Plugins that users write: a new
interface.**

| | Veusz | Feusz |
|---|---|---|
| `ImportFilePlugin(plugin, filename, linked, encoding, prefix, suffix, tags, renames, …)` | | The same, for scripts and documents |
| QDP, NPY, NPZ, binary, Gnuplot 2D | | The same, still in C++ and without trust |
| Name of a plugin in a document | The name shown | An id that does not change: `someone.spectra:read_foo`. The colon tells it from a built-in one |
| How a plugin is written | A class added to `importpluginregistry` | A function with declared settings |
| Files written for Veusz | Loaded | Not loaded. The message says what to use instead |
| Which plugins are loaded | All in the list, when Veusz starts. Files are run by `exec` | Those switched on, as modules, when first needed |
| Linked data | Not saved: without the file or the plugin they are missing | **Saved with the link.** They are there without the file, the plugin or trust |
| Settings in the document | Only those that differ from the default | All, so that a new default changes no old figure |
| Single values of a file | Custom definitions | Variables (`run1.temperature`) |
| A missing library | An error when loading | Named, with the command to install it |

Why not Veusz' class: few plugins exist and compatibility is not a goal (plan §1);
all three proposals agree. The class also shares its module with the dataset
plugins and has no place for an id, a version or the libraries needed.

Built-in readers keep not saving linked data, as in Veusz. Doing the same for them
would be a decision of its own: documents with large linked files would grow.

## A plugin

```python
# /// script
# requires-python = ">=3.12"
# dependencies = []
#
# [tool.feusz]
# id = "someone.spectra"
# name = "Spectra"
# version = "1.0.0"
# api = 1
# ///
import numpy as np
import feusz.plugin as fp


@fp.reader("Foo spectrometer", extensions=[".foo"])
def read_foo(
    file: fp.File,
    channel: fp.Integer("Channel", min=1) = 1,
    background: fp.Switch("Subtract the background") = False,
):
    """Files of the Foo 3000."""
    with file.open() as f:
        temperature = float(f.readline())
        rows = np.loadtxt(f)
    counts = rows[:, channel]
    return {
        "wavelength": rows[:, 0],
        "counts": fp.Dataset(counts, serr=np.sqrt(counts)),
        "temperature": fp.Value(temperature),
    }
```

- **The file.** UTF-8, with or without a byte order mark. A file, or a folder with
  `__init__.py`. Any number of readers in one.
- **`file`** has `path` (absolute), `encoding`, and `open()`, which opens it as text
  in that encoding, or with `open("rb")` as bytes. It can be given to
  `numpy.load()` and others that take a file name.
- **Settings for readers:** `Number`, `Integer`, `Switch`, `Choice`, `Text`,
  `TextList`. They have the kinds of controls the import dialog has now. Names,
  types and limits are checked before the function runs, the same way from the
  dialog, a script and a document. The names of `ImportFilePlugin`'s own arguments
  and `saved` cannot be used.
- **Results:** a dict by name. An array of one dimension is a `Dataset`. Others are
  `Dataset2D`, `DatasetND`, `TextDataset`, `DateDataset` and `Value`. A name may have
  a folder (`ch1/x`); the prefix, suffix and renames are Feusz' work.
- **All or nothing.** Everything is copied and checked before the document changes.
- `fp.Error("…")` is shown as it is, other exceptions as a line with the traceback on
  request. `fp.warn("…")` adds a warning.

## The document

```python
SetData2D('image', …)              # the values, as for data without a link
ImportString('counts(numeric)', …)
ImportFilePlugin('someone.spectra:read_foo', 'run1.foo', linked=True, channel=1,
                 background=False, saved={'datasets': ['counts', 'image'],
                 'version': '1.0.0', 'sha256': '…'})
```

- The values come first, then the import. `saved` says which datasets belong to it.
- **No new command.** The proposal had `UsePlugin(…)`. Tried: a Feusz without that
  command takes the document for a Python program and does not open it. With
  `saved=` as an argument it reads the values and keeps the line.
- Data that are not linked are saved as now, without the import.
- In a `.vsz` the import is a `#feusz:` comment, because Veusz stops at a plugin it
  does not know.
- In `.fszh5` the values are in HDF5, as others are.

| On opening | What is shown | Told |
|---|---|---|
| Trusted, plugin and file there | Read again, as every linked file is | A warning if the plugin's version or contents changed |
| Not trusted | The saved values | In the state of the link, and with the question of trust |
| Plugin missing, switched off or without its library | The saved values | What is missing |
| File missing, or reading fails | The saved values | Why |
| `saved` damaged | The values, without the link | Yes |

- Reading again that gives other names keeps the datasets that are not there any
  more, and says so. They are not deleted under a plot.
- "The saved values" is a state of the link, not an error: exporting does not
  fail for it, but with `strict=True` it does.

### Variables from a file

A single value (`fp.Value(295.3, error=0.2)`, a text or a `datetime`) becomes a
variable beside the datasets, with the same folder: `run1/temperature`. Labels,
expressions and other variables use it as any other: `%{{ run1.temperature }}%`,
`run1.counts/run1.temperature`. In the document it is a `SetVariable(…)` before the
import, and `saved` has its name under `variables`.

It is treated as a linked dataset is (owner, 2026-12-28):

| | |
|---|---|
| Linked | Cannot be edited; Variables shows the import it comes from. Reading again changes it, and what uses it follows |
| To change its value | Remove the link first. It is then an ordinary variable |
| Imported without a link | An ordinary variable from the start |
| Its format in labels | May be changed while linked, and is kept when read again |
| Read again without this value | The last value stays, and this is told |
| Its name is in use by another part | Told before importing, and nothing is changed. What the same import made before is replaced |

## The preview

A plugin writes nothing for it. The Plugins tab of the import dialog shows two
things for a reader:

1. **What the plugin reads:** each dataset with its kind, size and first values, and
   each variable. This is the result of the reader itself with the settings chosen,
   so what is shown is what is imported. Its warnings or its error are here too.
2. **The file:** its start as text in the encoding chosen, or as a hex dump with
   offsets if it is binary (it has a zero byte, or is not text in that encoding).
   This needs no plugin, so it is there also when the reader fails, which is when
   its author needs it.

The reader runs in the background, a moment after the file or a setting was
changed; a later change cancels the one before. If reading takes more than about
2 seconds, it is not started again by itself: a button Read does it. Import uses the
result already read if nothing has changed. The built-in plugins keep their
previews.

## Loading and trust

- Two switches, both needed: the plugin is enabled by the user, the document is
  trusted. Importing by hand in the window is a wish of the user, so it needs only
  the first; what is imported into an untrusted document is then not read again on
  opening.
- A document never installs, enables or finds a plugin.
- Places: `Feusz/plugins/` in the user's data folder, and single files anywhere,
  added in the preferences. New ones are off. The folder is looked at when the
  preferences or the import dialog need it, not at the start (D15).
- The block at the top is read without running the file. Titles, extensions and
  settings are kept from the last loading, so the import dialog and dropped files
  need no Python.
- After a change of the file it stays enabled, as its author works on it. The
  document records version and SHA-256, so other results have a reason.
- **A faulty plugin never keeps Feusz from starting** (owner, 2026-12-28). None is run
  at the start. Errors of any kind, also `sys.exit()`, belong to the plugin and are
  shown with its line. Only two things cannot be caught: a crash inside a library,
  and code outside Python that never returns. For these:
  - A mark with the plugin's name is written before its code runs, and removed after.
    If a mark is left from a program that is gone, that plugin is switched off and
    this is told. The document then opens with its saved values.
  - `--no-plugins` starts Feusz without any.
- `--use-plugin FILE` for one run (`--plugin` is an option of Qt); `feusz.load_plugin(path)`
  in the package, where nothing is loaded by itself. `--veusz-plugin` stays without
  effect.
- Libraries: checked against `dependencies` before loading, never installed by Feusz.
  The command shown is that of `plugin_spec_Opus.md`, which works with any pip.

## What was taken from whom

| | Taken | Not taken |
|---|---|---|
| Astra | Values as ordinary data with the import beside them; checking all before changing anything; keeping values when reading again fails | One plugin for each file; asking again after each change of the file; opening never reads again, as "linked" would then mean two things |
| Neon | Variables from a file's header; a cache so that menus need no Python; reloading; the message for Veusz' files | Classes with a context and a result object: more to write for the same |
| Opus | Functions with declared settings; the block of PEP 723 | `UsePlugin`; copying as the default for imports, needless when linked values are saved |

## Steps

Each is tested, documented and committed by itself.

1. **Saved values with a link** (done, 2026-12-28), in the core, without any Python. Reading and
   writing `saved`, the states of a link, `.vsz` and `.fszh5`. *Accepted when* a
   document with an unknown reader opens with its data, and after renaming a dataset
   and saving, everything is still there.
2. **`feusz.plugin` and the loader** (done, 2026-12-28), `feusz.load_plugin()`, `--use-plugin`, the rules of
   trust. *Accepted when* the example above reads a file from a script and the
   command line, an untrusted document runs nothing, and each kind of faulty plugin
   gives a message and leaves the document as it was. Crashing and `sys.exit()` are
   among those tested.
3. **The window** (done, 2026-12-28): readers in the import dialog and for dropped files, reading in
   the background with Cancel, a Plugins tab in the preferences with the state,
   problem and missing libraries, and Reload.
4. **Variables** from files (done, 2026-12-28).
5. **A page in the manual** with an example file to copy (done, 2026-12-28):
   `docs/plugins.md`, `examples/plugins/foo/foo_spectrometer.py`.

Operations and commands follow, on the same loader (`plugin_spec_Opus.md`).
