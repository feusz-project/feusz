# Feusz reference notes

These notes cover selected details of the [desktop application](../README.md).
For building, packaging and the Python module, see [Developing Feusz](development.md).

## Data in folders

A folder can hold all that belongs to one measurement: its columns, its
conditions, functions, and what is calculated from them. Import into a folder, or
make one with **New folder**. For a single table no folder is needed.

The **Data** mode (Alt+2) shows the whole tree and a page of what is chosen in it:

- **One folder:** the files it was read from and whether they have changed, its
  values, its columns with quantity, unit and first values, and its results.
- **The document, or several folders:** a table with a row for each folder. Type
  a missing condition into its cell to make it; it gets the unit of the others.
- **One thing:** at the side, how expressions write its name, what it uses and
  where it is used.

A value is typed as `298.15`, `298.15 ± 0.5` (or `+/-`), `2026-12-25T09:30`, a
text, or an expression after `=`, such as `=mean(y)`. For a text that looks like
one of these, begin with an apostrophe: `'12`. An emptied cell deletes the value.

Drag things in the tree to move them into folders or to change their order. What
refers to them follows. Double-click a column, function or operation to edit it in
its own mode; **Back** returns. The folder you choose stays chosen in the other
modes, and new variables, functions and operations go into it.

**Sheets** (Alt+3) is the spreadsheet. Double-click the lines under a column's
name to change its quantity and unit. Columns pasted together as new datasets
have the same rows: they are sorted, and get and lose rows, together. **Rows of**
in the Data mode says so for others.

**To draw another folder like one that is plotted**, use **Put on a graph…**, or
drag the folder from the Data pane onto the graph. Add it beside what is there, or
show it instead. A table lists what each plot finds in the folder, what is missing,
and where the quantity or unit differs.

### The same analysis in every folder

1. Make the analysis in one folder, such as a fit in `run1`.
2. Choose it and press **Do this in other folders…** in the Analysis mode. Give the
   folders by a pattern: `run*` is every folder beside it whose name begins with `run`.
   Feusz lists the folders and what is missing in them.

This makes a *rule*, which is in the lists beside your folders. Change its settings
there and they change in all the folders. A folder that you add later gets the
analysis too, if its name fits the pattern. If it fails in one folder, the others
keep their results. A result cannot be edited in its folder; copy it to have one of
your own.

The values that a fit starts from, and its lowest and highest ones, can be expressions
of what is in each folder. Under **Start**, type `max(rate)` or `2*k0` instead of a
number: each folder then has its own start, where one number for all would make some fits
fail. The tooltip of the cell shows what the expression gives in each folder. A folder that
lacks a name in it says so, and the others are fitted.

**To plot the results against a condition**, choose the document or the folders in the
Data mode and press **Collect into columns** above the table. This makes columns
with a row for each folder, such as `T` and `b` with its errors, and `folder` with the
names. They follow the folders. A missing or failed value is a gap, and the operation
lists the reasons. A value without an error is taken as exact if others in its column
have one; the operation says so. Values of different units are not put into one column: Feusz tells
which folder differs.

In a script:

```python
doc.AddRule("fits", "Fit", {"x": "time", "y": "rate", "model": "a*exp(-k*x)",
                              "start": {"a": "max(rate)", "k": 0.1}},
            each="run*", into="fit", units={"k": "s^{-1}"})
doc.RunOperation("fits")
doc.AddOperation("summary", "Collect", {"folders": "run*", "values": "T, fit/k"})
```

### Quantities and units from files

| File | Where they are read from |
|---|---|
| HDF5, netCDF-4 | The attributes `long_name` and `units` |
| FITS | `TUNIT` of a column, `BUNIT` of an image |
| CSV, Excel | Rows after the header, if you say what they are: **Rows after headers are**. Also headers such as `Time (s)`, `Time [s]` or `Time / s`, with **Units in headers** |
| Plugins | What the plugin gives |

Exponents are raised: `m s-1` becomes "m s^{-1}". They are for display: Feusz does not
convert units or calculate with them. They follow a linked file as its values do: if
the file has mV instead of V, so does the axis. A unit that you typed stays. In both
cases Feusz tells you that the file has another unit than before.

## Variables, functions and analysis

The bar on the left (Alt+1 to Alt+7) switches between Plot, Data, Sheets,
Variables, Functions, Analysis and Colors. For file exchange, see
[Differences from Veusz](veusz.md).

- **Variables**: a number with an error, a text or a date, also from data
  (`mean(y)`).
- **Functions**: with parameters and a domain, for plots, expressions and fits.
- **Analysis**: fits, filters, histograms, statistics, smoothing,
  derivatives, integrals, peaks and plugins. Results of
  a manual operation, as fits are by default, stay as they are until you
  calculate again, and are marked when they are out of date.
- In labels: `%{{ fit1.a }}%` (a value with its error),
  `%{{ EQ(fit1.model) }}%` (the equation), `%{{ SUMMARY(fit1) }}%`.
- **Axis titles from the data:** `%{{ AXISTITLE() }}%` as the label of an axis or
  colour bar gives the quantity and unit of the data on it, such as "Time (s)".
  The menu of the setting has it as **Quantity and unit of the data**. Several
  different ones are all given: "Current (mA), Voltage (mV)". Data without a
  quantity go by their names. **Units** in the settings of the document
  chooses "Time (s)", "Time / s" or "Time [s]". Exporting warns if the axis
  scales its numbers, as the unit would then be wrong.
- Names in the key text of a plot are looked up in the folder of its data:
  with `%{{ sample }}%` each curve shows the `sample` of its own folder.
- In Properties, a number, distance or colour can follow a variable:
  type `= limit*1.1`. Switches, choices and lists can too, from the menu
  of the setting: `n > 3`, `'dashed' if n > 3 else 'solid'`.

**Built-in** in Variables and Functions lists the names expressions know by
themselves, such as `pi` and `sin`, with what each does; the filter searches
them too. The menu beside **New** has the rest:

- lists, arrays and functions with arguments such as `*args`, written as Python;
- in Functions, an import from a Python module. It is saved with the document.
  A document you do not trust can only import from modules Feusz knows to be
  safe;
- **Import from a file…**, which lists the definitions in a `.fsz` or `.vsz`
  document and copies those you choose, with what they use. The document's
  Python code is not run;
- **Save all to a file…**, for such an import.

To start new documents with definitions, list their files in Edit > Preferences,
on the tab New documents.

These modes show a preview of the item beside the editor, or the page
instead. "Add to:" on the toolbar only chooses a graph; the buttons beside it
(Add curve, Add equation, Add results) add to that graph. The preview of a
function has x and y to one scale, so a circle is round; "Equal scales" turns
this off.

A fit is made with Insert > Fit… and kept in Analysis. Fit widgets in
existing documents still work, and can be converted there. The start values and limits
of the parameters are numbers or expressions, such as `max(y)`.

## Files dropped on the window

Drop files anywhere on the window:

- **Documents** open, the first in this window and each other in its own.
- **Pictures** go onto the page or graph they are dropped on, at that place. If
  you drop them elsewhere, they go into the page or graph you have selected. The
  document keeps the name of the file, not a copy, so keep the file.
- **A picture that holds a document** can be opened or inserted. Feusz asks which.
- **Data files** open the import dialog with the files filled in. Nothing is
  imported until you choose the options there.

If documents are among the files, only they are used.

## Excel workbooks

**Data > Import…** reads `.xlsx` and `.xlsm` files in its **Excel** tab. Click a
sheet in the list to see it. The selected sheets are imported: hold Ctrl or Shift
to select several.

- Names, types and error bars are given at the top of the columns as in a CSV file:
  `y`, then `+-` to its right for its errors. The header, direction and row options
  mean the same too.
- Several sheets go to a folder each. `$SHEETNAME` in the folder, prefix or suffix is
  the name of the sheet, as `$BASENAME` is that of the file.
- Feusz reads the values saved in the workbook and does not calculate formulas. If
  another program wrote the workbook without values, open and save it in Excel.
- A cell is a date if its number format has a day, month or year. A time of day alone
  is a number, the part of the day. Errors such as `#N/A` are missing values.
- Blank cells are left out of a column, as in a CSV file. Choose **Treat blanks as data
  values** if the rows must stay beside each other.
- Linked datasets are read again with **Data > Reload…**, from the sheet of the same
  name.
- `.xls` files and workbooks with a password cannot be read. Save them in Excel as
  `.xlsx` without a password.

In a script: `ImportFileXLSX('book.xlsx', sheet='Run 2', prefix='run2/', linked=True)`.

## Documents in pictures

With **Embed the document** in the export dialog, a PNG or SVG file also has the
document it was made from. Open the picture with File > Open to edit the figure
again; what you save is a new document, not the picture.

- Anyone with the file can read the document and its data.
- Programs that change the picture may remove the document. SVG optimisers such
  as SVGO do so by default. Keep the `.fsz` file too.
- Feusz opens the document of the SVG file itself, not that of a figure placed
  inside another drawing.

## Console and shortcuts

Ctrl+J opens a Python console along the bottom of the window. An entry can
have several lines (Shift+Return), Tab completes, Esc stops what runs, and one
Undo takes back what an entry did. Its "⋯" menu saves what was entered as a
script, and can show what you do in the window as commands; the saved script then
has those too. Run it on the document as it was when you turned this on. What
cannot be written as a command, such as a large table typed or pasted, is a
comment in the script, and Feusz lists it when you save. Tools > "Run a
Python file…" runs a script on the document. Scripts have the access to your
files that any program has.

`Export("figure.pdf")` writes the page to a file and `Save("copy.fsz")` a copy
of the document. `Export` takes the options of
[`--export-option`](#command-line), and `%PAGE%` in the name for one file a page.
Give whole paths: a name alone goes to the folder Feusz was started in. In a
script, `Path(__file__).parent` is its own folder.

| Keys | |
|---|---|
| Ctrl+Shift+P | Find a command, a widget, data, a variable or a function |
| Alt+1 to Alt+7 | The modes; Ctrl+E goes between Plot and the last one |
| Alt+Left, Alt+Right | Back and forward through what you looked at |
| Ctrl+F5 | Run the last Python file again |

## Colours

The Colors mode (Alt+7) has the named colors and the color maps of a document.
Plots follow a named color or map when you change or rename it. The built-in
color maps cannot be changed: **Duplicate** makes a copy that can. The menu
beside **New** imports maps from files and keeps them in your library for other
documents.

## Dataset folders and colour maps

Use the folder tree in Create, Filter and dataset plugins to pick values.
In an expression, refer to `run1/x` as `run1.x` or with backticks, as in
`` `run1/x` * 2 ``. A dataset named `run1` takes precedence over a folder
of that name. Use the backtick form to disambiguate. When importing a
batch, check the preview for different extensions. All files use the
same settings and each needs a unique destination folder.

To import a matplotlib colour map, save evenly spaced RGB or RGBA
samples to JSON in a Python environment with matplotlib and numpy.
In the Colors mode, choose **Import color maps…** from the menu beside **New**
and select the JSON file.

```python
import json
from pathlib import Path
import matplotlib as mpl
import numpy as np

samples = mpl.colormaps["viridis"](np.linspace(0, 1, 256))
Path("viridis.json").write_text(json.dumps(samples.tolist()), encoding="utf-8")
```

Each row must have the same number of channels, all between 0 and 1.
Feusz uses the filename as the palette name and interpolates between
samples. Sampling does not preserve a colour map's original function.

## The saved document

A `.fsz` file is text that you can read, compare and edit:

```python
document = {
    'format': 1,
}

data = {
    'R': Value(8.314, unit='J mol^{-1} K^{-1}'),
    'run1': Folder(
        source=File('csv', 'run1.csv', size=1532, sha256='…'),
        items={
            'T': Value(298.15, error=0.5, unit='K'),
            'time': Column([0, 1, 2], quantity='Time', unit='s', origin='Time'),
            'rate': Column(Expression('1 / (time + 1)')),
        },
    ),
}

figure = Widget('document', items={
    'page1': Widget('page', items={
        'graph1': Widget('graph', items={
            'xy1': Widget('xy', {'dataScope': 'run1', 'xData': 'time', 'yData': 'rate'}),
        }),
    }),
})
```

- It has the syntax of Python, but Feusz only reads it. It has no loops,
  calculations or imports: anything else is an error with its line, and the
  document that was open stays as it is. To make documents with a program, use the
  [Python package](python.md).
- `document` has the format, named colours, colour maps and imports; `data` the
  folders with what is in them, in their order; `figure` the widgets, with
  those settings that differ from their defaults.
- `Rule('Fit', {…}, each='run*', into='fit')` makes an operation in each folder. What it
  made has `source=From('/fits')`, with the results.
- `source` says where the data in a folder come from: a `File` with its
  options, or an `Operation`. `origin` is the name in the file. The values are
  not in the document ([Linked data](#linked-data)).
- The same document gives the same text, so that versions can be compared.
- A key that is there twice is an error. Settings that Feusz does not know are
  left out, with a message.
- A `.fszh5` file has the same text in `/manifest`. Long arrays are in the HDF5
  file under `/data`, and `Stored('/data/run1/time/values')` stands for them. Use
  it for large data: it is smaller and opens faster.

### Linked data

Data are in one place only. If they are linked to a file (**Link datasets to file** in
the import dialog), the file has them, and the document knows how to read it. If not,
the document has them.

- Feusz reads the files whenever it opens the document, and tells you which have
  changed since you saved it. **Data > Reload** reads them again.
- If a file is not there, or has a column no longer, the data are **missing**: the
  Data mode says why, and nothing is drawn. Feusz never shows former values instead.
  Put the file back, and everything is as before; you can also save the document in
  the meantime.
- Keep the document and its files together. The document has the path from itself to
  each file.
- To send or archive a document, choose **File > Save a copy with its data…**, or in
  Python `doc.Save("copy.fsz", with_data=True)`. The copy has all values and needs no
  other file and no plugin that read one. It records the name and SHA-256 of each file,
  but is not linked to it. A picture or an Office document with a Feusz document in it
  has the data in the same way.

**Edit > Font of the document…** gives all texts one font, as one step to undo. It changes the
font of the default styles, and takes away the fonts chosen for single texts or kinds of
widgets, which the dialog lists first. Two kinds stay, and are listed too: a font that a
binding sets, and one written in a text with `\font{…}{…}`.

**Default styles** can be saved to a file of their own, to use in other documents: **Edit >
Default styles… > Save**. It is a `.fsz` file with nothing but the styles. **Load** puts the
styles of any `.fsz` or `.fszh5` document in place of those you have, as one step to undo; its
data and pages are not touched. To start new documents with them, choose the file in Edit >
Preferences, on the tab New documents.

The first line of `document` is the number of the format. If a document has another number
than your Feusz reads, Feusz tells you whether a newer or an older version saved it, and does
not open it. Until version 1.0 the format may change without older files being converted.

## Checking scientific output

- Batch exports warn when the renderer skips a plot. Use
  `feusz --export-option strict=True --export figure.svg document.fsz`
  to fail that export. In Python, use `doc.Export("figure.svg", strict=True)`.
  This catches unresolved XY series and other reported skips. It cannot
  detect a valid expression that selects the wrong observations.
- `--export` reads the linked files, and says which of them have changed since the
  document was saved. It fails if data are missing. In Python, `strict=True` does.
- Problems with the data drawn are reported as warnings, but the export
  still succeeds. Examples are values that a log colour scale cannot show,
  or log colour limits that are not positive. Batch exports print them,
  the export dialog shows them, and Python raises them as `RuntimeWarning`.
  On a log colour scale, values that are not positive are transparent.
  The rest of the image keeps its colours, as in Veusz.
- Box-plot whiskers follow Tukey's rule: a value at Q3 + 1.5·IQR is inside
  the whisker. Histogram bins with automatic limits end exactly at the
  largest value, so it is counted. Infinite values are left out of
  automatic axis ranges.
- Fractional fit errors use the absolute observation magnitude with a
  minimum uncertainty of `1e-8`. Invalid uncertainties and insufficient
  observations after filtering stop the fit. A failed fit leaves previous
  results in place. Weighted R² uses inverse-variance weights and is
  undefined (NaN) for constant observations. With zero degrees of freedom,
  reduced chi-square is reported as `-1`.
- Normalized weighted histograms require nonnegative weights and positive
  finite total weight in the bins. Changing weight units leaves fractions
  and densities unchanged.
- EMF export uses a 300 dpi raster of the page when gradients or
  translucent paths require compositing. This preserves overlapping
  colors but limits detail when enlarging the result.

## Command line

`feusz` takes Veusz' options (`feusz --help` lists them):

```sh
feusz a.vsz b.vsz                     # each document in a window
feusz --export a.pdf --export b.png --export-option dpi=300 a.vsz b.vsz
```

- `--export FILE` (one for each document) exports without a window and
  exits: 0 when done, 1 when an export failed, 2 for wrong options. The
  file's extension gives the format (`pdf`, `svg`, `emf`, `png`, `jpg`,
  `bmp`, `tiff`, `webp`); several pages go to PDF only. PNG, TIFF and
  WebP files are transparent by default (see `backcolor`). WebP is
  lossless with `quality=100`, and does not keep the resolution.
- `--export-option` values are the arguments of Veusz' `Export` command
  (`page=[0, 1]`, `dpi`, `antialias`, `quality`, `backcolor`), read as
  values and never run as Python. `color=False` (grey scale) is refused;
  `pdfdpi`, `svgdpi` and `svgtextastext` are accepted but change nothing
  (Feusz writes exact coordinates, and SVG text as text). Feusz' own are
  `strict=True` ([above](#checking-scientific-output)) and `document=True`,
  which puts the document, with its data, into a PNG or SVG file
  ([Documents in pictures](#documents-in-pictures)).
- A document that is a Python program is run, also when exported from the command
  line, as in Veusz. If you switch off **Trust documents in all locations**, it is run
  only from a trusted folder or with `--unsafe-mode`, which trusts every document of
  that run, also those opened in a window.
- Trusted folders are listed under **Edit > Preferences > Security**. **Trust
  documents in all locations** is on by default and switches the check off,
  including for documents in pictures and exports from the command line: any
  document you open can then run programs. When it is off, if a document opens
  with limitations and is not trusted, the message offers to trust its folder,
  and the folders in it, then opens it again; a document in a picture is not
  trusted by its folder.
- Expressions in documents you have not trusted are also limited in what
  they can compute. Each evaluation stops after 10 seconds; set
  `FEUSZ_UNTRUSTED_TIMEOUT` before starting Feusz to change this. Arrays,
  ranges and repeated sequences larger than about four million elements,
  or than the document's own data, are refused before they are made.
  Integers beyond 63 bits become floats, and string formatting with `%`
  is refused. Trust the document to lift these limits.
- Export from the export dialog runs in the background on a copy of the
  document, with a **Cancel** button. Cancelling stops the rendering and
  any Python evaluation it is waiting for.
- `--translation` loads a translation (a `.qm` file, or a language Feusz
  has, such as `ja`).
- **Plugins of your own** read other kinds of files. Add and switch them on under
  **Edit > Preferences > Plugins**; none is on until you do. Their readers are
  then in the Plugins tab of the import dialog, which shows what the plugin
  reads beside the file itself, and is chosen for files dropped on the window
  too. **Cancel** stops one that takes too long. After more than two seconds
  the file is read again only when you press **Read** or **Import**.
  Single values of the file become variables, linked to it as the datasets are.
  A plugin can also add operations to **New** in the Analysis mode. Their results
  are saved in the document, so it opens the same without the plugin.
  [Writing a plugin](plugins.md) has an example to copy.
- `--use-plugin` uses such a plugin, a Python file or folder, for this
  run, as `ImportFilePlugin('<id>:<reader>', …)`
  in documents names it, or `AddOperation('b', '<id>:<operation>', {…})`.
  In a document it runs only if you trust that. In Python,
  `feusz.load_plugin(file)` does the same. If Feusz ended while a plugin was
  running, it says so at the next start; `--no-plugins` uses none.
- Plugins written for Veusz are not loaded (`--veusz-plugin` is accepted, and
  Feusz says so).
  Veusz' `--listen` and `--quiet` (veusz_listen) are not kept:
  use `feusz.embed` from Python.
- Documents opened from the Finder or the Dock (macOS) while Feusz runs
  go into a window that has no document yet, or else a new one.
- On Windows, messages go to the console Feusz was started from; as for
  any windowed program, `cmd` does not wait for it unless it is started
  with `start /wait` or from a script.
