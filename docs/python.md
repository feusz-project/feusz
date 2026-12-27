# Commands and the Python package

Feusz' console, scripts and documents use the same commands. In the window they
act on the document that is open:

```python
Set('/page1/graph1/x/label', 'Time (s)')
```

In an ordinary Python they are methods of a document. See
[how to build the package](development.md#python-package-prototype), which is a
prototype:

```python
import feusz

doc = feusz.Document("figure.fsz")
doc.Set("/page1/graph1/x/label", "Time (s)")
doc.Export("figure.pdf", strict=True)
```

| | In the window | Python package |
|---|---|---|
| Document | The one that is open | `feusz.Document()`, or several |
| Undo | One step for each entry or file | None |
| Python in expressions | If you trust the document | In new documents; in files with `trusted=True` |
| `Load()` | Not there: use File > Open | Reads a file into the document |
| PNG file with its document inside | In the export dialog | Not yet: save the document too |
| Plot window, `GetClick()` | The window itself | None |

What the commands name is in [Widgets and their settings](widgets/index.md).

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
