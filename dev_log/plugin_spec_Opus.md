# Plugins for Feusz: a proposal

Written by Opus on 2026-12-28. Nothing here is decided or built. The owner's
premises: a plugin is a Python file the user supplies, it may use outside
libraries, and there may be several kinds for different purposes. The questions
for the owner are in "To decide".

## In short

- **Three kinds, by purpose:** an *operation* calculates, a *reader* reads a kind
  of file, a *command* edits the document. A plugin is a Python file with any
  number of them.
- **What matters is whether the document needs the plugin afterwards.** It does
  for operations and readers, so these have strict rules. It does not for
  commands.
- **A figure opens without the plugin.** The document keeps the plugin's last
  results, and what they came from.
- **A plugin is a program the user installs.** A document can name one but never
  installs, enables or carries one.
- **Plain functions with declared inputs and outputs**, not Veusz' classes.

## Why plugins, given what Feusz is for

Feusz builds a figure as a document that can be reproduced (D34). It does not
compete by the number of analysis functions. Plugins fit this in two ways:

1. They keep special methods out of Feusz, but inside the chain from data to
   figure. Today such a step is done in another program, and the document holds
   only numbers without a history.
2. They are also the largest threat to reproduction: a figure may then depend on
   a file on one person's computer.

So the measure for each rule below is: **does the figure still open, and can it
still be explained, on a computer without the plugin?**

## The three kinds

| | Operation | Reader | Command |
|---|---|---|---|
| Purpose | Calculate from data in the document | Read a format Feusz does not know | Do several edits at once |
| Examples | Baseline correction, a special fit, a peak model | An instrument's file, a laboratory's own format | Lay out a figure from the data, apply a journal's rules |
| Takes | Datasets, variables, settings | A file, settings | The document, settings |
| Gives | Datasets, variables, functions | Datasets | Nothing: it runs commands |
| Appears in | Analysis mode | Import dialog, dropped files | A menu Plugins |
| In the document | `AddOperation(...)` | `ImportFilePlugin(...)` | Only the edits it made |
| Needed later | To calculate again | To read the file again | No |
| May change the document | No | No | Yes, as one undo step |

A combination is one plugin with, say, a reader, an operation and a command.

**Not kinds of their own:**

- *Functions for expressions.* Custom imports already do this. A second way would
  not add anything.
- *Styles and palettes.* These are data and have files already.
- *New widgets.* Drawing runs on worker threads in C++, in five output formats.
  A widget in Python would hold the GIL while drawing, and without its plugin the
  figure could not be drawn at all. A command that builds the figure from
  existing widgets covers much of this. Look at it again when someone needs what
  that cannot do.
- *Exporters.* A script with `import feusz` can do it. Wait for a request.

## The file

A plugin is `name.py`, or a folder `name/` with an `__init__.py`. It starts with
a comment block in the form of PEP 723 (inline script metadata), which is meant
for exactly this: Python version and dependencies of a single file, with a
`[tool]` table for others' use. Feusz reads it **without running the file**, so it
can show what a plugin is and what is missing before any of its code runs.

```python
# /// script
# requires-python = ">=3.12"
# dependencies = ["scipy>=1.11"]
#
# [tool.feusz]
# id = "example.spectra"
# name = "Spectra"
# version = "1.2.0"
# api = 1
# authors = ["A. Person"]
# license = "MIT"
# homepage = "https://example.org/spectra"
# ///
"""Corrections for optical spectra."""
import numpy as np
import feusz.plugin as fp


@fp.operation(
    "Baseline (ALS)",
    outputs=[fp.DatasetOut("corrected"), fp.DatasetOut("baseline"), fp.VariableOut("area")],
)
def baseline(
    x: fp.Data("Positions"),
    y: fp.Data("Signal"),
    smoothness: fp.Number("Smoothness", min=0) = 1e5,
    asymmetry: fp.Number("Asymmetry", min=0, max=1) = 0.01,
):
    """Subtracts a smooth baseline by asymmetric least squares."""
    from scipy import sparse  # (loaded when it is first needed)

    base = ...
    return {
        "corrected": fp.Dataset(y.data - base, serr=y.serr),
        "baseline": base,
        "area": fp.Value(np.trapezoid(y.data - base, x.data)),
    }


@fp.reader("Foo spectrometer", extensions=[".foo"])
def read_foo(file: fp.File, channel: fp.Integer("Channel", min=1) = 1):
    """Files of the Foo 3000."""
    with open(file.path, encoding="utf-8") as f:
        wavelength, counts = ...
    return {"wavelength": wavelength, "counts": fp.Dataset(counts, serr=np.sqrt(counts))}


@fp.command("Signal over residuals")
def signal_over_residuals(doc, x: fp.Data("Positions"), y: fp.Data("Signal")):
    """A page with two graphs that share the x axis."""
    doc.To("/")
    page = doc.Add("page")
    ...
```

- `id` is the plugin's name in documents. It has a prefix of the author's
  (`someone.spectra`), so that two plugins named "spectra" do not meet. It never
  changes; the shown `name` may.
- An operation is named in documents by the id and the function:
  `example.spectra:baseline`. Shown titles can be changed and translated.
- Without the block, a file is not a plugin, and Feusz says what to add.

### Why functions, not Veusz' classes

| | Function with declared parameters | Veusz' classes |
|---|---|---|
| Smallest plugin | About 10 lines | A class, fields, two methods and a registry |
| What it uses | Declared, so Feusz knows what to follow | It may read any dataset by name, found out only by running it |
| Results | Returned | Written into objects made earlier |
| Tests | Called like any function | Need a document and a helper |
| Existing files | None | A few (`project_plan.md` §1: compatibility is not needed) |

Inside, both can use what exists: `AnalysisKind`, the plugin fields and their
dialog.

### Parameters

| In the plugin | The user gives | The function gets |
|---|---|---|
| `Data`, `Data2D`, `DataND`, `TextData`, `Dates` | A dataset, or an expression (`Data`) | An object with `data`, `serr`, `perr`, `nerr` or the ranges, **read-only** |
| `Number`, `Integer` | A value, or `= expression` with variables | A `float` or `int` |
| `Switch`, `Choice`, `Text` | A value | `bool`, `str` |
| `Function` | A function of the document, or an expression | Something to call with arrays |
| `Color`, `Widget` (commands only) | A colour, a widget | Its text, its path |
| `Path` (commands only) | A file | Its path |

- `optional=True` allows none. `many=True` gives a list.
- An operation has no `Path`: a file it read would be a source the document does
  not know. Reading files is the work of a reader.
- A setting left out takes the plugin's default, but **the document saves all
  settings**. A new default in a later version then does not change old figures.

### Results

- `Dataset`, `Dataset2D`, `DatasetND`, `TextDataset`, `DateDataset`; a plain array
  is a `Dataset`.
- `Value(value, error=None)` is a variable, for labels such as
  `%{{ baseline1.area }}%`.
- `Function("a*x + b", over=["x"], params={...})` is a function of the document,
  so a fitted curve can be drawn without the plugin.
- Outputs are declared, because the document must know their names without
  calculating. Where they depend on the settings (`n` peaks), `outputs` is a
  function of the settings.
- A result that was not declared, or a missing one, is an error that names it.

### What a function may count on

- `fp.Error("Too few points")` is shown as it is, at the operation. Other
  exceptions are shown in a line, with the traceback on request.
- `fp.warn(text)` adds a warning. It is also told when exporting.
- `fp.progress(0.4)` shows progress. It also ends the function if the user
  cancelled.
- `print()` goes to the console.
- A plugin shows no windows. Its dialog is made from the parameters.

## Rules for operations

1. **Only the inputs count.** The result follows from the parameters alone: no
   other datasets, settings, files, network or clock. This is what makes
   recalculation (D30) right. Random numbers need a parameter `seed`.
   Feusz cannot enforce all of this, but it gives no way to reach the document.
2. **Automatic or manual** as D30 says: automatic unless the plugin
   (`update="manual"`) or the user says otherwise.
3. **The results are saved in both cases**, with digests of the inputs. For
   Feusz' own operations only manual ones save them now. A plugin may be missing
   on the next computer, so its results are part of the document.
4. An operation with an error has no values. Old ones are never used silently
   (plan §7.6).

## Rules for readers

1. A reader opens the file it is given. Others it needs it names with
   `file.also(path)`, so that a change in them is noticed too.
2. **By default the data are copied into the document**, together with how they
   were read (Feusz keeps this already for imports that are not linked). The
   figure then needs neither the file nor the plugin, and the data can still be
   read again. Linking stays possible, and the dialog says that the document
   then needs the plugin.
3. The extensions add to the import dialog's own. For one that Feusz reads
   itself, the user chooses.

## Rules for commands

1. A command uses the commands of the console and the Python package
   (`feusz.commands`), nothing below them. That interface is documented and is a
   contract already (plan §3, principle 1).
2. All of it is one undo step. After an error, all of it is undone.
3. The document does not mention the plugin. Recording as commands shows the
   edits themselves.

## The document

```python
UsePlugin('example.spectra', version='1.2.0', sha256='…', url='https://example.org/spectra')
AddOperation('baseline1', 'example.spectra:baseline',
             {'x': 't', 'y': 'counts', 'smoothness': 1e5, 'asymmetry': 0.01},
             results={…}, inputs={…})
```

`UsePlugin` is new. It records what made the results and gives a good message
when the plugin is missing. It loads nothing. It is written only for plugins that
operations or imports of the document use.

| When the document is opened | Results | Told |
|---|---|---|
| Plugin there, same version | Calculated, or those saved if nothing changed | – |
| Another version, or the same with other contents | Those saved, until calculated again | Once: made with 1.2.0, here is 1.3.0 |
| Missing, switched off, or a library is missing | Those saved. The operation cannot be edited or run | What is missing, and the `url` as text |
| Missing, and an input changed | None: an error at what depends on it | The same |
| Document not trusted | Those saved | The usual question whether to trust it |

- The settings of a missing plugin are saved again unchanged.
- An update may rename settings. `fp.operation(..., migrate=f)` gets the old
  settings and the version, and returns new ones.
- Saving as `.vsz` writes the results as values, as for other operations Veusz
  lacks.

## Trust

- **A plugin has all the rights of the user.** It cannot be confined within the
  process, and the interface should not suggest otherwise. The dialog that adds
  one says so, shows the file's name, author and source, and says that they are
  not verified.
- **Two permissions, both needed.** The user enables the plugin, and the document
  is trusted (as plan §5 has it for plugins). An enabled plugin is trusted code,
  but a stranger's document would choose what it is given, outside the time and
  size limits of the allow-list.
- **A document never brings a plugin.** Feusz does not look for plugins in the
  document's folder, and never installs one because a document names it.
- Commands are started by the user, so they need only the plugin's permission.
  What they put into an untrusted document stays under its limits.
- Command line: `--plugin file.py` enables one for that run. An export with
  results that could not be calculated again says so, and fails with the export
  option `strict=True`.

## Where plugins are, and loading

- `…/Feusz/plugins/` in the user's data folder, beside the folder of Python
  packages, not one for each Python version. **Plugins → Add…** copies a file there;
  **Add, and use it where it is** suits an author, who edits it.
- A Plugins tab in the preferences lists them with version, state and problem,
  each with a switch, **Reload** and **Remove**. New ones found in the folder are
  off.
- Loading waits until something needs plugins, as Python itself does. Names,
  titles and extensions are kept from the last time, so menus and the import
  dialog need no Python.
- Each is loaded by itself as a module `feusz_plugins.<id>`. Its folder is not put
  on `sys.path`; a plugin folder uses relative imports. One that fails does not
  stop the others.
- A compiled library can crash the program. Feusz notes what it is loading, and
  after a crash starts with that plugin off and says so.
- In the Python package nothing is loaded by itself, as a script should say what
  it needs: `feusz.load_plugin("spectra.py")`.

## Outside libraries

What there is now: Feusz has its own Python with numpy, and looks last in a folder
of the user's packages, one for each Python version. Its Python has neither `pip`
nor a `python.exe`.

1. **Checked before loading.** The versions installed are compared with
   `dependencies`. A plugin with one missing is shown as "needs scipy" and is not
   loaded.
2. **First version: the command to install it, ready to copy.** It works with pip
   of *any* Python version, which the present instructions do not say:

   ```sh
   python -m pip install --target "<folder>" --python-version 3.13 --only-binary=:all: "scipy>=1.11" "numpy==2.2.3"
   ```

   `numpy==` is the version Feusz has. Without it, pip may choose packages made
   for a newer numpy, while Feusz' own is the one found first.
3. **Later: a button** that does this. Feusz would need pip or uv for it. Installing
   is always a separate step the user confirms, with the list of packages.
4. **One environment for all plugins.** If two need versions that do not go
   together, both are shown with the conflict. An environment for each plugin is
   not possible in one process.
5. **An update of Feusz' Python** needs the packages again. Feusz knows the
   dependencies of the enabled plugins and gives one command for all.
6. **Not supported:** libraries that bring Qt (PyQt, PySide and what needs them),
   as D14; and starting processes with `multiprocessing`, because
   `sys.executable` is Feusz itself there. Threads inside a library are fine.
   `fp` should stop `multiprocessing` with a clear message.
7. In the Python package, libraries come from the user's own environment.

## Promises

- `api = 1` stays as it is: things are added, never changed or removed. A plugin
  that needs a later addition says `api = 2`, and an older Feusz says that it is
  too old. Feusz keeps running old numbers.
- Promised are `feusz.plugin` and `feusz.commands`. Not promised are `_feusz`,
  `driver.py`, the modules of Veusz' plugins, and Feusz' version of numpy.
- `feusz.plugin` is one file of plain Python for the application and the package.
  A plugin's functions stay ordinary functions, so an author tests them with
  pytest, without a window.
- The function gets values and returns values. So Feusz could later run
  operations in another process, against crashes and conflicting libraries,
  without a change in any plugin. This is a reason not to pass the document to
  them now.

## Veusz' plugins

Veusz' own plugins stay as they are built in. Files written for Veusz
(`import veusz.plugins`) could be loaded through a small adapter, as
`datasetplugin.py` and `toolsplugin.py` keep Veusz' classes. I would do this only
if someone brings such a file: compatibility is not a goal, and it would be a
second interface to keep. `--veusz-plugin` keeps saying that it is not
supported.

## Checked in Feusz as it is

| | Result |
|---|---|
| `DatasetPlugin`, `ImportFilePlugin` or `AddOperation` with an unknown plugin | The document opens. The line is saved again unchanged. The message does not name the plugin ("1 data command(s) were kept but not applied"), and for `AddOperation` there was none on loading |
| A manual operation of an unknown kind with saved results | **The saved values cannot be used**: a variable that refers to one fails. The table above needs this changed, as the names of the outputs come from the kind |
| An unknown widget | Loading stops with an error. This supports leaving widgets out |
| Outputs of a plugin operation | Datasets and constants. Functions have to be added |
| pip 26.2 of Python 3.12 with the command above | Installed scipy for Python 3.13 |
| `multiprocessing` with `sys.executable` | Read in the code (`runtime.cpp`), not tried |

## Steps

Each is of use by itself.

1. **Saved results that work without the kind**, and messages that name what is
   missing. This also improves documents that are passed on today.
2. **Operations:** `feusz.plugin`, the block, the folder, the Plugins tab,
   `UsePlugin`, `load_plugin()`, `--plugin`. An example and a page in the manual.
   Accepted when a figure made with a scipy plugin opens the same on a computer
   without it, and a change of its input there gives an error, not old numbers.
3. **Readers**, in the import dialog and for dropped files.
4. **Commands**, with one undo step.
5. **Installing libraries** by a button, reloading by itself while an author edits.
6. **A catalogue** in `feusz/plugins` (plan §7.5), when there are plugins by
   others. A signature shows who published a file and that it is unchanged, not
   that it is harmless.

Operations come first because they are closest to what Feusz is for, and most of
what they need exists. If the first users mainly have files Feusz cannot read, 3
can come before 2; it needs the same base.

## To decide

| # | Question | Proposed | The other way |
|---|---|---|---|
| 1 | Which kinds first | Operation, reader, command | Widgets too: a large task, and figures that need their plugin |
| 2 | Interface | Functions with declared parameters | Veusz' classes: known to its users, but dependencies stay hidden |
| 3 | Results in the document | Always saved, also of automatic operations | Only of manual ones: smaller files, but no figure without the plugin |
| 4 | Untrusted documents | Plugins do not run, saved results are shown | An enabled plugin runs anywhere: easier, but a stranger's document feeds it |
| 5 | Imported data | Copied by default, linking possible | Linked by default |
| 6 | Libraries | A command to copy first, a button later | Feusz brings pip or uv from the start |
| 7 | Veusz' plugin files | Not loaded | An adapter from the start |
| 8 | The metadata block | Required | Optional: easier for one's own file, but no id to save in documents |

The most important are 3 and 4. They decide what a document means, and are hard to
change once documents exist.
