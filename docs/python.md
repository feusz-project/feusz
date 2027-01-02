# Commands and the Python package

Feusz' console and scripts use the same commands. In the window they
act on the document that is open:

```python
Set('/page1/graph1/x/label', 'Time (s)')
```

In an ordinary Python they are methods of a document, with the package
[feusz](https://pypi.org/project/feusz/):

```sh
python -m pip install feusz
```

```python
import feusz

doc = feusz.Document("figure.fsz")
doc.Set("/page1/graph1/x/label", "Time (s)")
doc.Export("figure.pdf", strict=True)
```

The package draws without a screen, and does not have the application. It is ready
to use with Python 3.12 to 3.15 on:

- Windows (x64)
- Linux (x86_64, glibc 2.28 or newer)
- macOS 14 or newer on Intel. For Apple silicon there is none yet, as GitHub is short of
  machines to build it.

Elsewhere pip tries to build it from its source, which needs a compiler, Qt and HDF5: see
[Development](development.md#python-package).

| | In the window | Python package |
|---|---|---|
| Document | The one that is open | `feusz.Document()`, or several |
| Undo | One step for each entry or file | None |
| Python in expressions | If you trust the document | In new documents; in files with `trusted=True` |
| `Load()` | Not there: use File > Open | Reads a file into the document |
| Plot window, `GetClick()` | The window itself | None |

What the commands name is in [Widgets and their settings](widgets/index.md).

## Data and figure as dicts

In the package, `doc.data` and `doc.figure` are the document as nested dicts, with
the names a [saved document](reference.md#the-saved-document) has:

```python
from feusz import Column, Expression, Value

doc.data["run1"] = {
    "T": Value(298.15, error=0.5, unit="K"),
    "time": Column([0, 1, 2], quantity="Time", unit="s"),
    "rate": Column(Expression("1 / (time + 1)")),
}
doc.data["run1"]["T"].unit             # 'K'
doc.data["run1/T"].value = 300         # what uses it follows
doc.data["run2"] = doc.data["run1"]    # a copy, with its formulas
doc.figure["page1/graph1/xy1"]["MarkerFill/color"] = "red"
```

Numbers, texts and dates alone become a `Value`, and lists and arrays a `Column`,
`Grid` or `Array`.

```{eval-rst}
.. automodule:: feusz.data
   :members: Value, Column, Grid, Array, Function, Expression, Reference, Widget, Item, Folder, Settings, WidgetView
```

## Commands

```{eval-rst}
.. autoclass:: feusz.commands.Commands
   :members:
```

## Documents in Python

```{eval-rst}
.. autoclass:: feusz.Document
   :members:

.. autofunction:: feusz.init_drawing
```

## Veusz' embedding interface

```{eval-rst}
.. automodule:: feusz.embed
   :members:
```
