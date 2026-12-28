# Writing a plugin

A plugin is a Python file that teaches Feusz to read another kind of file. What it
reads becomes datasets and variables, as with Feusz' own readers, and can stay
linked to the file. This page starts from an example that works, then lists what a
plugin can do.

Plugins only read files so far. Those written for Veusz are not loaded; their code
for reading a file can usually be moved into a function as below.

```{warning}
A plugin is a program: it can do anything you can do on your computer. Use only
plugins you trust.
```

## Try the example

The example reads the files of an imaginary spectrometer. Save these two files:

- [foo_spectrometer.py](../examples/plugins/foo/foo_spectrometer.py), the plugin
- [ruby.foo](../examples/plugins/foo/ruby.foo), a file to read

1. Choose **Edit > Preferences > Plugins**, press **Add File…** and choose
   `foo_spectrometer.py`. Tick it to switch it on, and press **OK**.
2. Drop `ruby.foo` on the window. The import dialog opens at the Plugins tab, with
   *Foo spectrometer* chosen. It shows what the plugin reads and the start of the
   file itself.
3. Change **Channel**: the file is read again. Press **Import**.

The document now has the datasets `wavelength` and `counts`, and the variables
`temperature` and `sample`. A label can have them: `%{{ sample }}%`.

## The example

```{literalinclude} ../examples/plugins/foo/foo_spectrometer.py
:language: python
```

To write your own, copy this file, and change the `id` in the block at its top and
the function. While the plugin is switched on, Feusz loads the file again after you
have changed and saved it, so you can keep the import dialog open beside your
editor.

### The block at the top

The file begins with this block of comments. Feusz reads it without running the
file.

| | |
|---|---|
| `requires-python` | The versions of Python it works with |
| `dependencies` | The libraries it needs, such as `["numpy", "spe2py>=2.0"]`. Feusz does not install them: the Plugins tab says which are missing and gives the command |
| `id` | Its name in documents: `yourname.something`. Do not change it later, or documents will not find the plugin |
| `name` | Its name in the window |
| `version` | Saved in documents. You are told if a file is read by another version than before |
| `api` | `1`, the version of what this page describes |

A larger plugin can be a folder with an `__init__.py`, which begins with the block.

### The reader

`@fp.reader` makes a function a reader: the title is shown in the import dialog, and
files with one of the `extensions` are opened with it when you drop them. The text
below the `def` is its description. A file can have several readers.

The first parameter is the file. It is opened with `file.open()` as text, in the
encoding chosen in the dialog, or with `file.open("rb")` as bytes. Functions that
take a file name take `file` itself:

```python
rows = np.load(file)
```

A reader only returns what it read. It cannot change the document, and should not
show windows of its own.

### Settings

Each other parameter is a setting, with a control in the import dialog. Its kind and
label come after the colon, its first value after the equals sign:

| Kind | Control | The function gets |
|---|---|---|
| `fp.Integer("Channel", min=1, max=8)` | A number | `int` |
| `fp.Number("Scale", min=0)` | A number | `float` |
| `fp.Switch("Subtract the dark counts")` | A check box | `bool` |
| `fp.Choice("Unit", ["nm", "eV"])` | A list | `str`, one of these |
| `fp.Text("Column")` | A line of text | `str` |
| `fp.TextList("Columns")` | Several texts | `tuple` of `str` |

Values are checked before the function is called.

### What it returns

A dict with a name for each thing read. A name can have a folder: `"ch1/counts"`.

| Return | To make |
|---|---|
| A list or array of numbers | A dataset. NaN and masked values are missing |
| `fp.Dataset(y, serr=e)` | A dataset with errors; `perr` and `nerr` if they are not symmetric |
| `fp.Dataset2D(z, xrange=(0, 5), yrange=(0, 2))` | An image. `z[0]` is its lowest row |
| `fp.DatasetND(a)` | A dataset with more dimensions |
| `fp.TextDataset(["a", "b"])` | Texts |
| `fp.DateDataset(times)` | Dates, from `datetime` objects or an array of `datetime64`. They have no time zone |
| `fp.Value(295.3, error=0.1)` | A variable: a number, a text or a `datetime` |

Everything is checked before the document changes. If something is wrong, nothing is
imported.

### Problems

- `raise fp.Error("This is not a file of the Foo 3000")` stops, and shows your words.
- `fp.warn("Two rows are empty")` tells something and goes on.
- Any other error is shown with the line of your file, and **Details** has the whole
  traceback.

A faulty plugin does not keep Feusz from starting. If one ends the program, it is
switched off at the next start, and Feusz says so. `feusz --no-plugins` starts
without any.

## Documents that use a plugin

With **Link datasets to file** ticked, the document keeps the values and the import. Anybody can open
it, without the plugin or the file, and sees the values as they were saved.

The file is read again when you reload, or when you open a document that you trust,
if the plugin is switched on. Then:

- Linked variables change with the file, as linked datasets do. To give one a value
  of your own, press **Unlink** in the Variables mode first. Its format can always be
  changed.
- What the file no longer gives keeps its last value, and you are told.
- If a variable or dataset would get a name that something else has, you are told.
  When importing, choose a prefix or suffix.

## In scripts

The [command](python.md) for a reader is `ImportFilePlugin` with `id:function` and
the settings by name. A script says itself which plugin to load:

```python
import feusz

feusz.load_plugin("foo_spectrometer.py")
doc = feusz.Document()
doc.ImportFilePlugin("example.foo:read_foo", "ruby.foo", linked=True, channel=2)
```

The program uses a plugin for one run with
`feusz --use-plugin foo_spectrometer.py figure.fsz`.

A reader is still an ordinary function, which you can test without a document:

```python
import feusz.plugin as fp
from foo_spectrometer import read_foo

assert read_foo(fp.File("ruby.foo"), channel=2)["counts"].data[0] > 0
```

## Everything in `feusz.plugin`

```{eval-rst}
.. autofunction:: feusz.plugin.reader

.. autofunction:: feusz.plugin.warn

.. autoclass:: feusz.plugin.Error

.. autoclass:: feusz.plugin.File
   :members:

.. autoclass:: feusz.plugin.Integer
.. autoclass:: feusz.plugin.Number
.. autoclass:: feusz.plugin.Switch
.. autoclass:: feusz.plugin.Choice
.. autoclass:: feusz.plugin.Text
.. autoclass:: feusz.plugin.TextList

.. autoclass:: feusz.plugin.Dataset
.. autoclass:: feusz.plugin.Dataset2D
.. autoclass:: feusz.plugin.DatasetND
.. autoclass:: feusz.plugin.TextDataset
.. autoclass:: feusz.plugin.DateDataset
.. autoclass:: feusz.plugin.Value
```
