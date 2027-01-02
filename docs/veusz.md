# Differences from Veusz

> **As of 2026-12-30**, comparing:
>
> - **Feusz:** commit [`4521333`](https://github.com/feusz-project/feusz/commit/4521333),
>   shortly after release 0.2.0.
> - **Veusz:** release [4.2.1](https://github.com/veusz/veusz/tree/veusz-4.2.1).
>
> Later changes to either program may not be covered.

This page compares Feusz with Veusz 4.2.1, the version Feusz takes as its
reference. Each category lists its **major** differences first, then the
**minor** ones.

- **Major:** you may have to work in another way, change a script, or expect a
  different figure or number.
- **Minor:** you may notice it, but can usually carry on as before.

Feusz is developed independently. Please report its problems to the
[Feusz project](https://github.com/feusz-project/feusz/issues), not to Veusz.

**Contents:**
[Summary](#summary) ·
[What stays the same](#what-stays-the-same) ·
[Not available in Feusz](#not-available-in-feusz) ·
[Documents](#documents-and-file-exchange) ·
[Numbers and drawings](#numbers-and-drawings-that-change) ·
[Window](#window-and-editing) ·
[Data](#data) ·
[Variables, functions and analysis](#variables-functions-and-analysis) ·
[Plots and formatting](#plots-and-formatting) ·
[Export and Office](#export-clipboard-and-office) ·
[Python and command line](#python-and-command-line) ·
[Trust](#trust-and-security) ·
[Installation](#installation)

## Summary

The differences to know before you move your work:

| Topic | What changes |
| --- | --- |
| [Files](#documents-and-file-exchange) | Feusz opens Veusz documents, but does not save them: there is no way back to Veusz. Keep the originals. |
| [Missing features](#not-available-in-feusz) | No EPS or PostScript, no grey-scale export, no MathML labels, no Veusz plugins from files, no DBus or SAMP. |
| [Results](#numbers-and-drawings-that-change) | Some wrong numbers and drawings of Veusz are corrected, so a figure can change. |
| [Window](#window-and-editing) | Plot, Data, Sheets, Variables, Functions and Analysis are modes of one window. |
| [Fits](#variables-functions-and-analysis) | A new fit is an operation in Analysis, not a widget. Its results are saved. |
| [Colours](#plots-and-formatting) | Each part of a plot chooses a fixed colour, a colour for the series or a colour for each point. |
| [Scripts](#python-and-command-line) | `Load()` refuses a document that is a Python program unless you pass `trusted=True`. |
| [Program](#installation) | Rewritten in C++20 and Qt 6, with its own Python. PyQt and sip are not used. |

## What stays the same

- Documents are trees of widgets with settings, default styles and references
  between settings.
- All widget types of Veusz 4.2.1 are drawn, 3D scenes included.
- The script commands and setting names keep their meaning. Feusz adds new
  ones instead of changing old ones.
- The LaTeX-like markup of labels, dataset expressions, linked files, tags,
  filters, data capture, custom definitions and the dataset and tools plugins
  that come with Veusz.
- The tutorial and the example documents.

Feusz checks this against the example documents and the self test of Veusz.
Small differences in fonts and layout are possible.

## Not available in Feusz

### Major

| Veusz feature | In Feusz |
| --- | --- |
| EPS and PostScript export | Not supported. Export PDF and convert it. |
| Grey-scale export (`color=False`) | Refused with an error. |
| MathML in labels | Not drawn. Use the LaTeX-like markup. |
| Plugins of your own, loaded from files | Those written for Veusz are not loaded, nor with `--veusz-plugin`; those that come with Veusz work. Feusz has an interface of its own, so far for reading files (`feusz.plugin`), and a tab for them in the preferences. |
| DBus and SAMP | Not supported. |
| `veusz_listen`, `--listen` and `--quiet` | Not supported. Use [`feusz.embed`](#python-and-command-line). |
| A plot window for embedded scripts | Not shown yet. Documents are drawn and exported without one, and `GetClick()` fails. |
| Scripts that use PyQt or the inside of Veusz | Not supported. Feusz warns when a document does so. |

### Minor

- XPM export is not offered.
- `Print()` does not work from Python. Export a PDF and print that.
- The language, preferences and trusted folders of Veusz are not taken over.
- Some very old document formats (Veusz 0.x) are only partly supported.
- Translations have what Veusz had. Many texts that Feusz added are in English.

## Documents and file exchange

### Major

- **New file types.** Feusz saves `.fsz` (text) and `.fszh5` (HDF5). It opens
  these and `.vsz` and `.vszh5`. A `.fsz` file is not a list of commands: it has
  the data and the figure as nested dicts in Python's syntax, which is read
  but never run. [What is in it](reference.md#the-saved-document).
- **Linked files are read when a document is opened**, as in Veusz. Feusz also tells
  you which have changed since the document was saved. Data that a file no longer
  has are marked as missing, and exporting from the command line fails.
  **File → Save a copy with its data…** makes a document that needs no other file.
- **Veusz files are not overwritten by Save.** For a document opened from
  `.vsz` or `.vszh5`, **File → Save** suggests a new `.fsz` or `.fszh5` file.
- **There is no way back to Veusz.** Feusz does not save `.vsz` or `.vszh5`,
  and Veusz opens neither `.fsz` nor `.fszh5`. **File → Save As** and `Save()`
  refuse Veusz' names. Feusz 0.2.0 and earlier could save them.

> **Tip:** Keep the original and its linked data files. Before you publish a
> converted figure, compare its axis ranges, fits and labels with the original.
> With a colleague who uses Veusz, exchange the data files and exported figures.

### Minor

- A PNG or SVG file can carry its document. Turn this on in the export dialog, or use
  `Export("figure.png", document=True)`, then open the picture in Feusz to edit
  the figure again.
- Pictures and data files can be dropped on the window too, not only documents.
- Feusz offers to reload a document that was changed on disk.
- Opening a document that is already open shows its window.
- A document that fails to load does not replace the one you have open.
- **Edit → Font of the document…** changes the font of all texts at once.
- Default styles are saved as a `.fsz` file (**Edit → Default styles… → Save**). **Load** also
  takes them from any `.fsz` document, and still reads Veusz' `.vst` files.
- HDF5 documents (`.fszh5`) have the text of a `.fsz` file in `/manifest` and
  the arrays under `/data`, with `units` and `long_name` for other programs.

## Numbers and drawings that change

A document made in Veusz can look different or give other numbers in these
cases. Feusz differs on purpose here, usually because the result of Veusz is
wrong. Check your document if it uses one of the features on the left.

### Major

| Feature | Veusz 4.2.1 | Feusz |
| --- | --- | --- |
| **Fits** | | |
| Relative default errors (`defErrType`) with negative data | Negative values get an error of `1e-8`, so they dominate the fit | The error follows the size of the value |
| Parameters far from 1, such as a rate of `5e-11`, with the built-in fitter | Can give wrong values and report a good fit | The same fit as in other units |
| Fit limited to the axis range, on an axis with a Scale other than 1 | Fits other points, or none | Fits the points on the axis |
| The fitted function with its values (`outExpr`), for names with `_`, negative values before `**`, or data given as an expression | Can be a wrong formula | The right formula |
| **Histograms and statistics** | | |
| Error bars of density histograms | Divided by the number of bins | Divided by the number of values |
| Cumulative density histograms | Ignore the width of the bins | End at 1 |
| Error bars of data given by an expression | May be missing | Calculated from the errors of the datasets used, for arithmetic and functions of single values |
| **3D** | | |
| Surfaces of 3D functions on logarithmic axes | Drawn at the logarithms of the positions | Drawn at the positions |
| 3D functions on axes with a Scale other than 1 | Evaluated at the scaled numbers | Evaluated at the numbers of the data |
| Volume boxes on logarithmic axes with a Scale other than 1 | Misplaced | At their points |
| **Axis ranges** | | |
| Automatic range with several linked axes | From the plots on the last of them | From the plots on all of them |
| Automatic log range with fits, bars, boxes, images, contours or vectors at or below 0 | Starts at `1e-99` | Starts at the least positive value |
| Automatic range of stacked bars of different lengths | Ends with the shortest dataset | Shows all bars |
| **Data** | | |
| Undefined integers in FITS tables (`TNULL`) | Used as numbers, such as `-99` | Missing values |
| Moving average weighted by errors, near a value with an error of 0 | Leaves the value out | The value itself |
| `Sort Text` with Reverse | Ignores Reverse | Reverses the order |
| `ImportFileND()` with `shape` or `encoding` | Ignores both on opening | Uses them |

### Minor

| Feature | Veusz 4.2.1 | Feusz |
| --- | --- | --- |
| **Plots** | | |
| Box-plot whiskers (1.5 IQR) | A value exactly at the upper limit is an outlier | It is inside the whisker |
| Last bin of an automatic histogram | Rounding can leave out the largest value | Always counts it |
| Lines with steps under 0.01 pt | Cut, or not drawn | Drawn whole |
| Contour fill of a flat area at the lowest level | Empty | Filled |
| Fills named "50% dense" and so on | Dots of one pixel, so their size depends on the resolution of the output | Dots of the same size (0.8 pt) in every format |
| Translucent, patterned or unfilled stacked bars | A bar's fill reaches down to the base | Each starts on the one below |
| Bar chart with a single group | Can be cropped | Fits the plotting area |
| **Axes** | | |
| Infinite values in automatic ranges | Can affect the range | Left out |
| Automatic range of a fit whose data have missing values | Ignores these data | Uses the other values |
| Labels of a `labels` axis from high to low | None | Shown |
| Ticks in a short part of a broken axis | As many as in the others, so crowded | Fewer |
| Values in the gap of a vertical broken axis | Misplaced | In the gap |
| Labels at values of a reversed broken axis | Not drawn | At the values |
| Hide on a 3D axis | Ignored | Hides the axis |
| Hidden tick labels on a 3D axis | Hide the axis label too | Keep the axis label |
| Radian labels of polar plots | Can drop a factor | Written in full |
| Grid lines "on top" | Cover the key | Stay under the key |
| **Colours** | | |
| `transparent` and `#rrggbbaa` colours | Transparency replaces that of the colour | The two are combined |
| Scaling `squared` from a high to a low value | One colour only | The whole colour map |
| Scaling `log` when all values are equal | Transparent | The first colour |
| Colour bar for points coloured by their border, line or error bars | Shows the map of the fill | Shows the map drawn |
| **Text and expressions** | | |
| `\phi` | φ | ϕ, as in LaTeX (use `\varphi` for φ) |
| Lines of a vertical axis label | Not centred | Centred |
| A dataset's name within a string of an expression | Replaced, so the expression fails | Left as text |
| Import options that are false or 0, such as `mult=0.0` | Can be lost on saving | Saved |

The [developers' notes](../dev_log/knowledge.md#7-numbers-and-drawings-that-differ-from-veusz-on-purpose)
have examples with numbers for many of these. See also
[Checking scientific output](reference.md#checking-scientific-output).

## Window and editing

### Major

- **Modes in one window.** The bar on the left switches between Plot, Data,
  Sheets, Variables, Functions, Analysis and Colors (Alt+1 to Alt+7). Veusz edits data
  in a dialog and has no counterpart for Variables, Functions and Analysis.
- **No dialog for custom definitions.** Constants, functions and imports are in
  Variables and Functions, colors and colormaps in Colors. Those modes also list
  the names expressions know by themselves, and copy definitions from other
  documents.
- **One toolbar that follows the mode** replaces the separate toolbars.
- **Shapes and pictures are edited as in a presentation program.** They snap to
  the page, to ticks and to each other. You can move, resize and turn several
  at once, align and distribute them, and use the arrow keys.
- **A long, visible undo history.** Feusz keeps 1000 steps by default, limited
  by memory, and lists them in the History pane. Veusz keeps 10.

### Minor

| Where | Veusz 4.2.1 | Feusz |
| --- | --- | --- |
| Editing tree | Show and hide from the menu | Also by the eye at the left of each widget |
| 3D scenes | Rotated by handles | Also by dragging inside the scene. Shift+drag moves it, the wheel zooms, and there are preset views |
| Crowded pages | | Alt+click selects the widget below; drag to select several |
| Pictures | | Cropped without changing the file |
| Labels | Edited in Properties | Also on the page, with formatting buttons |
| Finding things | | Ctrl+Shift+P finds commands, widgets and data |
| Console | A pane | Entries of several lines, completion, a way to stop, and one undo step for each entry |
| Properties that open | A "+" in the label | An arrow at the left |
| Moved or renamed widgets | | Links between settings follow them |
| Colour schemes | | Better contrast in dark schemes |
| Language | A translation file | Also a list in Preferences |
| Help | | Python Diagnostics shows the Python in use |

Changed keys:

| Command | Veusz 4.2.1 | Feusz |
| --- | --- | --- |
| Edit data | Ctrl+E | Alt+3. Ctrl+E switches between Plot and the mode used last |
| Copy as Image | Ctrl+Alt+C | Ctrl+Shift+C |
| Rename | None | F2 |
| Close a dialog | Esc | Esc, or Ctrl+W as for the window |
| Show or hide the console | None | Ctrl+J |
| Export | None | Ctrl+Shift+E |

You can change the keys in Feusz.

## Data

### Major

- **A spreadsheet in the main window.** Edit several datasets side by side,
  with fills, a formula bar, sorting, find and replace, and copying to and from
  Excel. Editing linked data first asks whether to remove the link.
- **Folders of datasets.** A dataset named `run1/x` is shown in the folder
  `run1`. A page, graph or plot can have a **Data scope**, so that `x` means
  `run1/x` there. In expressions, write `run1.x` or `` `run1/x` ``.
  An expression in a folder reads names there, never those outside it unless
  they are written as a path, such as `` `/k` ``. Names in Veusz' documents
  keep their meaning when they are opened.
- **Several files in one import**, each into its own folder.
- **Excel workbooks** (`.xlsx`) are imported sheet by sheet, with links
  (`ImportFileXLSX`).

### Minor

- Renaming or moving a dataset or folder updates what uses it, and a copy of a
  folder uses its own datasets.
- The columns of one file, or those given the same `rows`, are sorted together in the
  table, and rows are inserted and deleted in all of them, also those not shown.
- If a column is gone when its file is reloaded, Feusz asks before it changes
  anything. The dataset is then empty and marked as missing, and is back when the
  column is. Veusz deletes it.
- A plot whose x and y differ in length gives a warning.
- `x.unit` and `x.quantity` in labels show what `SetDataAttributes` sets.
- The commands for a dataset are also in the right-click menus of the table's cells
  and column headers.
- A CSV file can be split into folders by the values of a column.
- Imports read quantities and units from HDF5, netCDF-4 and FITS files, and from
  rows after the header or from headers such as `Time (s)` of CSV files and workbooks.
- In CSV files, `None` and `null` are missing values, blank cells at the top of
  a column without a header are kept, and a repeated header gets the name
  `name_2`.
- Imported dates can have fractions of a second (`ss.sss`).
- Datasets can be exported to CSV, or to HDF5 with folders as groups, and
  copied as CSV, Markdown or LaTeX.
- **Show file in folder**, in the context menu of linked datasets, shows their file
  in the file manager.
- The Data pane shows tags in a column, and the source file in the tip.
- The Filter dialog has its check boxes at the names of the datasets.
- FITS files are read without astropy.

## Variables, functions and analysis

### Major

- **Variables** hold one value: a number with an optional error, a text or a
  date. They can be calculated from data, as in `mean(y)`. Labels, expressions
  and most settings can follow them. For example, type `= limit*1.1` in a
  setting.
- **Functions** have a name, parameters and a domain, and can be used in plots,
  expressions and fits. Constants and functions in the custom definitions of a
  Veusz document are shown as variables and functions where possible.
- **Rules** repeat an operation in every folder of a pattern, such as `run*`, and
  **Collect** puts one value of each folder into a column.
- **Fits are operations.** **Insert → Fit** creates a fit in Analysis. It gives
  variables, a function and the residuals, all saved with the document. The fit
  widgets of existing documents still work, and can be converted.
- **More kinds of analysis.** Statistics, smoothing, derivatives, integrals,
  finding peaks, and fits of several overlapping peaks are operations too, as
  are filters, histograms and dataset plugins.
- **Out-of-date results are marked.** An operation runs automatically or, as
  fits do by default, only when you ask. If its inputs have changed since, it
  is marked, and exporting warns you.

### Minor

- Fits can hold parameters fixed and have bounds, and give R², confidence and
  prediction bands. The packages do not include iminuit, so
  fits use the built-in fitter unless you
  [add iminuit](development.md#program-packages).
- Errors calculated from several parameters of one fit take their covariance
  into account.
- Labels can show results: `%{{ fit1.a }}%`, `%{{ EQ(fit1.model) }}%` and
  `%{{ SUMMARY(fit1) }}%`.
- Data can have a quantity and a unit, and `%{{ AXISTITLE() }}%` as the label of an
  axis shows them.
- A fit that fails keeps the previous results.
- The start values and limits of a fit can be expressions, such as `max(y)`.
- Function plots can use a dataset with a single value as a constant.

See [Variables, functions and analysis](reference.md#variables-functions-and-analysis).

## Plots and formatting

### Major

- **Implicit curves.** The new widget `implicit` draws F(x, y) = 0.
- **Parametric curves and surfaces.** Function plots can draw x(t), y(t), and
  3D functions x, y, z(u, v).
- **Three colour modes** for the parts of a plot: *Fixed*, *Series* (a place on
  a palette for each plot) and *Points* (a colour for each point). The main
  colour of a plot is no longer shown, but is kept in the file and still used.
- **The same modes for the text of labels**, and *Points* for the texts beside
  points. Labels take their places among the labels of the graph or page, so
  that they do not change the colours of plots.
- **The Colors mode** makes, imports and previews colour maps, also as people
  with colour-vision deficiencies see them.
- **Bindings.** The new widget `binding` gives one setting of several widgets
  the values of a dataset or list, and keeps them up to date.

### Minor

| Widget | Added in Feusz |
| --- | --- |
| XY plots | Lines, marker borders and error bars coloured by data; a marker for each point; fills between two curves; a choice of what is cut at the axes; line cap styles; points outside the colour range hidden |
| Axes | Exact tick step and offset, minor divisions, extra and suppressed ticks, a label at every *n*th tick; rotated labels placed by their end; thousands separators |
| Polar graphs | Part of the circle, such as a half or a sector |
| Keys | In polar and ternary graphs; placed outside the graph; title font; column and symbol gaps; empty plots left out |
| Contours | One entry in the key for the whole plot |
| Bar charts | `stacked-relative` mode; reversed key order |
| Colour bars | The full length of the graph |
| Shapes and pictures | Width and height in axis units |
| 3D scenes | Horizontal and vertical offset |
| Fills | Gradients |

Limits, ticks and breaks of axes accept ISO dates. `SETTING()` accepts paths
relative to the widget, and works in colour settings.

## Export, clipboard and Office

See also [what is missing](#not-available-in-feusz), such as EPS.

### Major

- **Editable plots in Word and PowerPoint** (Windows, experimental). Embed a
  plot, double-click it to edit it in Feusz, and save it back. The
  installer sets this up; with the zip, [register the OLE
  server](development.md#ole-plots-windows-prototype) first.
- **Checks before you publish.** Exports warn about plots that were skipped,
  values that a colour scale cannot show and out-of-date results. With
  `strict=True`, an export fails if a plot was skipped.

### Minor

| Topic | Veusz 4.2.1 | Feusz |
| --- | --- | --- |
| Text in SVG files | Outlines by default | Always text, so the reader needs the font |
| `pdfdpi`, `svgdpi`, `svgtextastext` | Used | Accepted, without effect |
| TIFF and WebP | Opaque | Transparent by default, as PNG |
| EMF | Needs an extra module | Built in. Pages with gradients or translucent parts are stored as a 300 dpi picture |
| Export dialog | | Can write several formats at once; runs in the background and can be cancelled |
| Edit → Copy | Widgets | Also an editable plot for Office and pictures (Windows) |

## Python and command line

### Major

- **Python programs need your consent in scripts.** `Load()` and `feusz.Document(name)`
  refuse a document that has loops, imports or other code, unless you pass
  `trusted=True`. Veusz always runs it, as the window and exports from the command
  line do in Feusz too, unless you switch that off in the preferences.
- **The package is called `feusz`.** Use `import feusz` for new scripts.
  `feusz.embed` has the embedding interface of Veusz. After
  `feusz.embed.install_as_veusz()`, scripts that import `veusz.embed` can run
  unchanged if Veusz itself is not installed.
- **Drawing happens in your own Python process.** Veusz starts a second one. To
  draw on several threads, call `feusz.init_drawing()` on the main thread first.

```python
import feusz

doc = feusz.Document()
doc.Load("experiment.vsz", trusted=True)  # only for a document you trust
doc.Save("experiment.fsz")
doc.Export("figure.pdf", strict=True)
```

### Minor

- `Save()` chooses the format by the extension: `.fsz` or `.fszh5`. Other
  names are saved as text, but `.vsz` and `.vszh5` are refused.
- Jupyter shows a document as a figure.
- New commands include `MoveWidget`, `SetVariable`, `SetFunction`,
  `AddOperation`, `AddRule`, `RunOperation`, `SetToExpression`, `GetFolders`,
  `AddFolder`, `MoveData`, `CopyData`, `RemoveData`, `OrderData`,
  `SetDataAttributes`, `SetToDefault`, `RenameDataset`, `RemoveDatasets`,
  `UnlinkDatasets` and `UntagDatasets`. `MoveWidget` takes `newname`, and
  `RemoveCustom` the type as well. Veusz 4.2.1 does not know them.
- **Tools → Run a Python file** runs a script on the open document. The console
  can save what you entered as a script.
- `--translation` also takes a language, such as `ja`.
- `feusz --export` ends with 0 on success, 1 if an export failed and 2 for
  wrong options.

See the [command line](reference.md#command-line) and the
[Python package](python.md).

## Trust and security

### Major

- **Stricter limits for documents you have not trusted.** Expressions may use a
  fixed list of functions. Methods, such as `x.mean()`, and comprehensions are
  refused, so an expression that works in Veusz may need trust in Feusz. Write
  `mean(x)`, or trust the document.
- **Limits on time and size.** Such an expression stops after 10 seconds and
  cannot make very large arrays.

### Minor

- Documents in all locations are trusted, without `--unsafe-mode`. If you switch that
  off in the preferences, only those in folders you trust are.
- Feusz remembers trust by the contents of a document as well as by its folder.
- A document opened from a picture is never trusted because of its folder.
- As in Veusz, a document can read any file you can read, trusted or not. Open
  only documents from people you trust.

## Installation

### Major

- **A new program.** Feusz has a C++20 core, a Qt 6 window and an embedded
  Python with NumPy. It does not use PyQt or sip.
- **The Python package is installed by itself.** `python -m pip install feusz` needs no
  compiler on Windows, Linux (x86_64) and macOS on Intel. It does not have the application, which
  is downloaded separately.
- **Unsigned packages.** Windows and macOS may warn when you first start Feusz.

### Minor

- There are packages for Windows (x64; an installer and
  a zip), Linux (x86_64) and macOS. Those for macOS, on Intel and on Apple silicon, are
  in a release if GitHub had the machines to build them.
- To use other Python packages in Feusz,
  [install them](development.md#program-packages) in the folder that
  **Help → Python Diagnostics** names.
- Feusz is licensed under the GPL, version 3 or later. Veusz uses version 2 or
  later.
