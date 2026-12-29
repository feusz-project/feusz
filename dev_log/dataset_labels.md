# The structure of data: measurements, conditions, quantities and units

Written 2026-12-29, revised 2026-12-30 after discussion with the owner, who chose the form of the
file: nested dicts with typed values, two trees, read and not run. Nothing is built. It
began with Veusz' requests for labels and units of datasets (§1) and led to a wider question: what
structure data should have in Feusz. The questions left are in §9.

**To try it:** open [data_mode_prototype.html](data_mode_prototype.html) in a browser. It is a
sketch with made-up data, not a part of Feusz, and shows an earlier form of the window (§5.9).

## 1. What was asked and discussed in Veusz

Read on 2026-12-29 from the issues and pull requests of `veusz/veusz` on GitHub. None of
it is in Veusz: the requests are still open.

### 1.1 The issues and pull requests

| Item | Opened | State | Asks for |
|---|---|---|---|
| #137 Extensible Dataset Attributes | 2016-02-09 | Open | A dictionary `attrs` for each dataset, for units, labels, hierarchy and so on, with `SetDatasetAttr` and `GetDatasetAttr`, saved in the document |
| #138 Measurement units for datasets | 2016-02-09 | Open | A unit for each dataset, a module of units, plugins that convert. Later: the unit in the data editor, and axes that list the units of their curves ("Temperature (°C)") |
| #139 Dataset label attribute for automatic curve key generation | 2016-02-09 | Open | A label for each dataset, and "Auto" as key text of xy plots that shows the label of the y data. Later: other plotters |
| PR #161 Added dataset label attribute and use it for auto plot key | 2017-01-19 | Closed 2017-01-23, not merged | An implementation of #137 and #139, with changes that have nothing to do with them |
| PR #164 Data attrs | 2017-01-23 | Open | The part of PR #161 for the attributes alone: 5 commits, 8 files |
| #397 Automatic Axis legends and default value of 'Key Text' | 2020-04-12 | Open | The column headers as axis titles when the first xy plot is added, and the header of the y column as key text |
| #543 multiple headers | 2021-07-13 | Open | Files with several header rows: names, comments, units |

The first five are by one contributor, whose own program, misura.client, is built on Veusz and had
these features already. #397 and #543 are by two other users, who do not refer to them.

### 1.2 The discussion

**2016: agreement on the idea.** On 2016-02-20 Veusz' maintainer answered all three
issues:
- #137: a good idea, with no objection; attributes might be read from formats such as HDF5
  later.
- #138: units would be a great addition. An external module would be considered if there is
  a great one, and plugins that multiply or divide might pass units on some day.
- #139: a good idea, and the right approach.

In May a user proposed the module PhysicalQuantity for #138, which reads units from text but
does not know percentages. No module was chosen. In December another user asked where to
find the automatic key; it was not there yet.

**January 2017: PR #161.** It brought a label that fills in the key text of an xy plot, a
second tab in the data editor with a table of attributes, and also continuous integration,
zoom buttons and an undo icon. Another contributor objected to its size, 67 commits in
18 files: one idea, one commit. The author held that an attribute touches many files by
its nature. The maintainer asked for it to be split, to be able to understand and review it.
It became #162 (continuous integration), #163 (zoom) and #164 (attributes).

**February 2017: the review of PR #164.** "A very nice feature", but at a first glance:

1. **Contours no longer work**, and the self tests fail. The change seems to drop the `key`
   setting, as contours have a key for each level.
2. **A setting should not change by itself.** The PR writes the label into `key` when
   the data change. Only the fit widget does such a thing in Veusz. The text could be made
   when the key is drawn instead (`getKeyText`).
3. **How to have no key text?** If empty means "automatic", the user cannot leave a plot out.
4. **The automatic key did not show** when the maintainer tried it with an example.
5. **The saved document is broken:** `SaveDataAttr` comes before the `ImportString` that
   makes the dataset. Tags avoid this.

There was no reply and no further review. The PR was written for Python 2 and Qt 4.

**2020 and 2021.** #397 had no answer. In #543 a contributor said that Veusz has no such
feature, but that an import plugin can do it.

### 1.3 What can be learned from it

- Nobody spoke against labels or units. The work stopped over one implementation: its size,
  its faults, and then silence.
- The key was discussed, axis titles hardly at all: only as an idea in #138, and in #397.
- Two questions were never settled: how "automatic" and "none" are told apart (point 3), and
  how far units should go, from a text on the axis to calculation.
- The discussion takes for granted that one label serves both a key and an axis. Whether it does
  was not asked.

## 2. In short

- **A document is two trees: data and figure.** The figure refers to the data, never the other
  way round.
- **The data are a tree of folders**, written as nested dicts. In a folder are values, columns,
  functions and other folders. A measurement is a folder; so are a calibration and the results
  of a fit.
- **The parts are typed values, not dicts:** `Value`, `Column`, `Function`. Keys of a dict are
  always things in a folder; what describes a thing (unit, error) is an argument of its type.
- **Functions and operations belong to the data tree** as values and columns do. A calibration
  curve belongs to its calibration, a general model to the document.
- **A folder has a source:** none (made by hand), a file, or an operation.
- **`.fsz` is this structure, written in Python's syntax** but read, not run. `.fszh5` is the
  same with the arrays in HDF5.
- **Quantity and unit are attributes** of a column, the unit of a value too. There is no label.
  They are for display: Feusz does not convert units.
- **The window keeps its modes and gets one more.** A new Data mode shows the whole tree and
  compares measurements. The spreadsheet of today stays as it is and is called Sheets; Variables,
  Functions and Analysis stay too.

The reason is the purpose of Feusz (D34): the figure is a document that can be reproduced, and
what the data are should be written once, with the data. No backward compatibility within Feusz
is needed before v1.0.0 (D37), so the structure can be chosen for itself.

## 3. What belongs where

| Belongs to | What | Example | Shown in |
|---|---|---|---|
| Folder | Conditions, sample, source | 298.15 ± 0.5 K, "Sample A" | Keys, labels, calculation |
| Column | Values, errors, quantity, unit | Absorbance, a.u. | Titles of axes and colour bars |
| Figure | How it is shown | Colours, ranges, the place of the key | |

A key says *which* data they are, an axis *what* is measured. This is the question nobody asked
in Veusz (§1.3), and why one label for both does not work:

| Data | Key wants | Axis wants |
|---|---|---|
| Columns `time`, `voltage` | (one curve: often no key) | Time (s), Voltage (mV) |
| Columns `drugA`, `drugB`, `drugC` (gallery 05) | Their names | Response (%) |
| Folders `run1`, `run2` with a column `y` | Sample or temperature | Absorbance (a.u.) |

**Why no label.** It would be a second place for the sample's name, and fix one answer where the
figure has the choice: the same measurements are told apart by sample in one figure, by
temperature in another. For the wide table in the second row the column's name does it.

**Why not plain dicts throughout**, such as `{'T': {'value': 298.15, 'unit': 'K'}}`:
- Nothing tells whether that is a condition `T` or a folder `T` with two things in it.
- In `'k*2'` nothing tells a text from an expression.
- A dict in one variable would be one lump: no table to edit it in, no errors, no link to a
  file, no calculation of only what changed.

## 4. What works now, and what does not

Tried on 2026-12-29 and 30. Today datasets and "parts" (variables, functions, operations) are
two flat lists with `/` in their names; a folder is only a part of a name.

| # | Fault | Answer |
|---|---|---|
| F1 | Renaming a folder moves its datasets only; its variables, and what uses them, keep the old name | One tree (§5.1) |
| F2 | Deleting a folder leaves its variables | One tree |
| F3 | Renaming a dataset leaves `y/unit`, `y/quantity` behind | They are attributes (§5.2) |
| F4 | A variable cannot be below a name that is not an identifier (`sample-1/T`), though the import makes such folders by default | Any text is a key |
| F5 | Saved as `.vsz`, a text with `%{{ run1.y.unit }}%` keeps the expression, which Veusz cannot read | Gone with D38 |
| F6 | `%{{ sample }}%` in the key text of a plot with the data scope `run1` is an error: it is looked up where the key is | §5.6 |
| F7 | Nothing works on several measurements; each new one has to be added to each expression | Rules, Collect (§5.5) |
| F8 | Texts cannot be collected into a column | Collect |
| F9 | `run1.T.unit` is an error, as `run1.T` is found first and is a number | Attributes |
| F10 | A variable or function in a folder does not find the others there by short names: with `run1/k`, the variable `run1/w` = `k*2` is an error. A copy of a folder still refers to the first one | §5.3 |

What works and stays: expressions carry errors (`run1.T - 273.15` gives 24.9 ± 0.5), labels show
values with `%{{ ... }}%`, and a function can be in a folder (`SetFunction('run1/dec', ...)`);
only the window keeps them apart.

**The files:**

| Finding | |
|---|---|
| A measurement is scattered | All variables of all folders come first, then all datasets, by name |
| No version of the format | Only `SetCompatLevel()`, which is Veusz' |
| Every save changes the file | The time of saving is in it |
| Values of linked files are not saved | Without the CSV file the columns are missing |
| `.fszh5` is no tree | Datasets in one flat group with `/` escaped, the rest a script in a text |
| Slow to read as text | 300,000 values: 7.2 s, as `.fszh5` 0.01 s (debug build). It is the reader, not the text: Python reads the same numbers in 0.1 s |

## 5. Design

### 5.1 Two trees

```text
data                              figure
  R                                 page1
  decay(t; A, k)                      graph1
  calib                                 x, y, key1
    conc, signal                        xy1        -> run1: time, absorbance
    fit      <- Operation               function1  -> run1: fit/model
      a, b, model
    conc_of(s)
  run1       <- run1.csv
    sample, T
    time, absorbance
    fit      <- fit_runs
      A, k, model
  fit_runs   : Fit in each run*
  summary    <- Collect from run*
```

- **The tree says where a thing belongs, not what depends on what.** Dependencies are a network
  across it. The window shows them for each thing: what it uses and where it is used.
- **The figure refers to data by a folder and the names in it.** Data cannot read the figure (no
  `SETTING()`), as now.
- **A thing is in one folder only.** Names in a folder are unique, whatever their kind. Tags
  stay for groups across folders.
- **The order is the user's**, not the alphabet's, and is saved.
- **Rename, move, copy and delete** work on anything in the tree with all that is in it, in one
  undo step. What refers to it follows a rename.

| Source of a folder | Example | Its contents |
|---|---|---|
| None | `calib` | All can be edited |
| A file | `run1` | Columns from the file, renewed by Reload; conditions and others beside them are the user's |
| An operation | `run1/fit` | Results, renewed when calculated; not edited, except units and names |

What came from the source has `origin`, its name there. So a column can be renamed and still be
read again from the file, and what the user added is never overwritten. A folder has one source.
A second file goes into a second folder. Veusz' documents may read several files into the top
level, so there `source` can be a list and `origin` a pair of its number and the name.

**What belongs to no folder** is at the top of the tree, which is a folder too. It belongs to
the document: constants, general models, and the columns of a figure with one table.

### 5.2 The parts

| Type | First argument | Others |
|---|---|---|
| `Value` | A number, a text, a date, or `Expression` | `error`, `unit`, `format` |
| `Column` | A list of numbers, texts or dates, or `Expression` | `error` (or `error_plus`, `error_minus`), `quantity`, `unit` |
| `Grid` | Rows of numbers (2D), or `Expression` | `x`, `y` (ranges or positions), `quantity`, `unit` |
| `Function` | Its expression | `over`, `params` |
| `Rule` | A kind of operation | Its settings, `each`, `into`, `units` |
| `Folder` | | `source`, `items` |

- **Short forms:** a number or a text stands for a `Value` without attributes, a dict for a
  `Folder` without source.
- **`Expression` is only the contents** of a value or a column. `Value(Expression('T - 273.15'),
  unit='K')` says without calculating anything that it is one value, so a document can be shown
  and checked without Python (principle 2).
- **Quantity and unit** are texts with Veusz' markup (`cm^{-1}`, `\Delta T`). Without a quantity
  the name of the column is used. They are display only.

| Action | Quantity and unit |
|---|---|
| Change of values, reload, new calculation | Kept |
| Rename, move, copy, delete | Go with the thing |
| Import over an existing name | Those in the file replace them. If it has none they are kept, and the dialog says so |
| Expression, filter, operation | None of their own, as Feusz cannot know them. The user gives them; a rule has `units` for all its results |

### 5.3 Names in expressions

- A name is looked up **in the folder of what uses it, then in the folders around it**, up to
  the top. In `run1`, `T - 273.15` is its own temperature, `R` the document's constant. A copy
  of `run1` then means its own `T` by itself.
- **Columns are the exception:** only those in the same folder are found by a short name. A
  missing `y` must not become another folder's `y` silently (H-D5, "scopes are strict"). From
  elsewhere one writes `run1.y`, or `` `../y` `` from a folder inside.
- Dots go into folders: `run1.fit.k`. At the end `.unit`, `.quantity` and `.error` give
  attributes. Names that are no identifiers are written as a path in backquotes: `` `sample-1/T`
  ``.
- Any text can be a name, except those with `/` or a backquote, `.`, `..` and an empty one. New
  values and functions should be identifiers; the window asks for it.
- The arguments and parameters of a function come before everything else.

| Path | What | In expressions |
|---|---|---|
| `R` | A constant of the document | `R` |
| `run1/T` | A condition | `run1.T`; in and below its folder `T` |
| `run1/y` | A column | `run1.y`; in its folder `y` |
| `run1/fit/k` | A result | `run1.fit.k`; in `run1` `fit.k` |
| `calib/conc_of` | A function of the calibration | `calib.conc_of(y)` |

### 5.4 Functions

A function is a thing in the tree like a value. Where it is says what it belongs to:

| Function | Place |
|---|---|
| A general model, `A*exp(-k*t)` | The document |
| A calibration curve, `(s - fit.b)/fit.a` | `calib`, whose fit it uses |
| The curve found by a fit | `run1/fit/model`, made by the operation |

A list of all functions, or all operations, is a filter of the tree.

### 5.5 Operations and rules

- **An operation is the source of a folder.** Its results are ordinary things in that folder,
  each with its `origin`, so they can have a unit and are used as any other.
- **A rule does one operation in several folders:** `Rule('Fit', {...}, each='run*',
  into='fit')`. It makes `run1/fit`, `run2/fit` and so on, whose source is the rule. A new
  `run6` is fitted too. Names in its settings are looked up in each folder. `each` is a pattern
  among the folders beside the rule.
- **Collect** is an operation that gives columns with a row for each folder: `sample`, `T`,
  `fit/k`, with errors and units. A folder that lacks a value keeps its row, with a gap.
- If a calculation fails there are no results, and it is said why. Old numbers are never shown
  as new ones.
- A rename is followed by a rule if it holds in all its folders (the model `decay`). If a column
  is renamed in one folder only, the rule stays, and tells which folder it does not work in.

### 5.6 Key texts and axis titles

- **Names in the key text of a plot** are looked up where its data are: in its folder, then
  outwards. `%{{ sample }}%` works in every plot, and follows when the plot is given another
  folder. This is the answer to #139 and #397.
- **`AXISTITLE()`** in the title of an axis or colour bar gives quantity and unit of the data on
  it. With several plots it never picks one silently:
  - the same everywhere: once, "Response (%)";
  - different quantities, one unit: "Voltage A, Voltage B (mV)";
  - different units: each with its own, "Current (mA), Voltage (mV)".
- An empty title stays empty; no setting changes itself (§1.2, points 2 and 3). Plots of
  functions and hidden plots do not count.
- The style of units is one setting of the document: "Time (s)", "Time / s" or "Time [s]".
- It is resolved in C++, so that static documents draw without Python. Which plots are on an
  axis has to be known in `src/core` for this; `lookupAxis()` is in `src/render` now.

### 5.7 The file

```python
from feusz.document import *

document = {'format': 1, 'units': '()'}

data = {
    'R': Value(8.314, unit='J mol^{-1} K^{-1}'),
    'decay': Function('A*exp(-k*t)', over=['t'], params={'A': 1, 'k': 0.1}),
    'run1': Folder(source=File('csv', 'run1.csv'), items={
        'sample': 'Sample A',
        'T': Value(298.15, error=0.5, unit='K'),
        'T_C': Value(Expression('T - 273.15')),
        'time': Column([0, 1, 2], quantity='Time', unit='s', origin='Time'),
        'absorbance': Column([1.012, 0.8867, 0.8318], quantity='Absorbance', unit='a.u.', origin='Abs'),
        'fit': Folder(source=From('/fit_runs'), items={
            'k': Value(0.1006, error=0.0023, unit='s^{-1}', origin='k'),
        }),
    }),
    'fit_runs': Rule('Fit', {'x': 'time', 'y': 'absorbance', 'model': 'decay'},
                     each='run*', into='fit', units={'k': 's^{-1}'}),
}

figure = Widget('document', items={
    'page1': Widget('page', items={
        'graph1': Widget('graph', items={
            'x': Widget('axis', {'label': '%{{ AXISTITLE() }}%'}),
            'xy1': Widget('xy', {'dataScope': '/run1', 'xData': 'time', 'yData': 'absorbance',
                                 'MarkerFill': {'color': 'red'}}),
        }),
    }),
})
```

- **It is Python's syntax, but is not run** (changes D3 for `.fsz`). The reader in C++ knows
  three names, `document`, `data` and `figure`, literals (with `nan` and `inf`) and the types of
  §5.2 with `File`, `Operation`, `From`, `Widget`, `Reference` and `Expression`. Anything else
  is an error with its line. Programs that make documents are `.py` files which use the API.
  With the first line it is also a valid Python module, so other tools can read it.
- **Kinds are texts, not names of types:** `Operation('Fit peaks', ...)`, `File('csv', ...)`,
  `Widget('xy', ...)`. Plugins bring kinds of their own, and the reader does not have to know
  them to keep them.
- **Settings of widgets** are Veusz' names, nested by group; only those that differ from the
  default are written. A setting can be an `Expression` (D33) or a `Reference`.
- **A key given twice is an error.** Python itself takes the last one without a word, and data
  would be lost.
- **`format`** is one number. A file with another is refused with a clear message, not misread.
  There is no conversion before v1.0.0 (D37).
- **Values from files and operations are saved** with a digest of what they were made from. A
  document then opens complete without its files, and it is seen whether they have changed.
- **The same document gives the same text:** no time of saving, no version of the program.
  Numbers are the shortest that give the same value.
- `document` also holds imports for Python, named colours and colour maps, and the definitions
  of Veusz' documents that fit nowhere else.
- Trust (§5 of `project_plan.md`) is still needed for functions, imports and plugins, but no
  longer for a file's own statements.

**`.fszh5`** has the same text in one HDF5 dataset, with `Column(Stored(), unit='s')` in place
of long lists. The array is at the same path, `/data/run1/time`: folders are HDF5 groups. So
there is one reader and one meaning. Units are written as attributes too, for other programs;
Feusz reads those in the text. Documents in images and in Office, and the clipboard, use the
text.

### 5.8 Python

```python
doc.data['run1']['T'].unit                      # 'K'
doc.data['run1']['T'] = Value(300, error=0.5)   # an undo step, and the figure follows
doc.data['run2'] = doc.data['run1'].copy()
doc.figure['page1']['graph1']['xy1']['MarkerFill/color'] = 'red'
```

It behaves as a dict, but is not one: the tree is in the C++ core, which has to know of each
change for drawing, undo and dependencies. `Value(...)` alone is a plain description; taken from
the document it is a view of the thing there. `Add`, `To`, `Set` and Veusz' other commands stay
for the figure and to read `.vsz` files.

### 5.9 The window

**The document is one tree, but the window is not one page.** Editing a thousand rows, a formula
and the start values of a fit need different tools, and Feusz has them. The modes of today stay,
with all they can do. A new one shows the tree as a whole.

| Key | Mode | Shows | For |
|---|---|---|---|
| Alt+1 | Plot | The tree of the figure | The page and its widgets |
| Alt+2 | **Data** (new) | The whole tree of data | Folders and what is in them, sources, comparing |
| Alt+3 | **Sheets** (now "Data") | Columns and 2D data | Values, in the spreadsheet |
| Alt+4 | Variables | Values | Expression, error, unit, format |
| Alt+5 | Functions | Functions, Python imports | Expression, parameters, domain, preview |
| Alt+6 | Analysis | Operations and rules | Settings, start values and limits, calculating |
| Alt+7 | Colors | Colours and colour maps | As now |

The bar on the left has gaps after Plot, after Data and before Colors: the figure, the data as a
whole, the four editors of what is in it, the colours.

**Names.** "Data" is the whole, as the tree is called in the file. What is called so now edits
columns only, and has sheets by folder or by tag already: "Sheets".

**The new Data mode** has the tree at the left, and in the middle a page of what is chosen:

- **One folder:** its source with Reload; its conditions; its columns with quantity, unit,
  number of rows and the first few values; its functions; its results. It is for seeing what is
  there.
- **Several folders:** a table to compare them, a row for each, with conditions and results. A
  missing condition is seen. "Collect into columns" makes an operation from it (§5.5).
- **The top of the tree:** the same page for what belongs to the document.
- **One thing:** details at the side: how expressions write it, what it uses, where it is used.
- **Work on the tree:** new folders; rename, move, copy, delete, order; import into a folder;
  put a folder on a graph.

**What is edited there, and what is not:**

- It has no second spreadsheet, formula editor or fit dialog. A double click on a column,
  function or operation, or "Open in Sheets" and so on in its menu, goes to its mode with it
  chosen. Back returns.
- **Values are the exception:** conditions can be typed in the page and in the comparing table.
  To fill them in for all measurements at once is what this mode is best for, and one cell is
  all it takes. "=" begins an expression, as in the settings (D33); `298.15 ± 0.5` has an error;
  anything else is a number, a date or a text. The Variables mode shows the same value and has
  the rest (format, link).
- Names, quantities and units can be changed wherever they are shown. It is the same command and
  the same undo step.

So D25 changes from "edited in one place" to **"kept in one place"**: there is one tree, and
each mode shows a part of it.

**The other modes** gain from the tree without losing anything:

- **Their lists are the same tree, filtered by kind,** with the folders that hold something of
  it. The folder chosen stays chosen when the mode changes: from `run3` in Data, Alt+3 shows the
  sheet of `run3`, Alt+4 its variables.
- **Sheets** keeps the sheets by folder and by tag, sorting, find and replace, the filter of
  rows, fill down and series, blanks from above, copy and paste with Excel, CSV, Markdown and
  LaTeX, sums of what is selected, the formula bar, and "Use as" for pasted tables. New are rows
  for quantity and unit between the names and the values, which are not part of the rows: they
  are not sorted, filled or counted.
- **Variables, Functions, Analysis** can make things in any folder; new ones go into the folder
  that is chosen. Short names are looked up there (§5.3). Analysis also has rules, with the
  folders they apply to and what failed in which.
- The Data pane beside the page becomes this same list.

**For one table nothing changes:** import, look at it in Sheets, plot. An import does not change
the mode, as now, and nobody has to make a folder or open the Data mode.

**With the figure:** choosing another folder for a curve changes it, its fitted line, its key
and the titles together. A folder dropped on a graph adds plots like those there.

**The sketch** (`data_mode_prototype.html`) was made for an earlier window with two modes only,
in which one page edited everything. Its tree, folder page, comparing table, rules, figure and
"Show as file" (the text of §5.7) are still what is meant. Its table of columns is not: that
work stays in Sheets, which it does not show. It fits and calculates errors for real, with
made-up data. What to look for:

1. Is it clear what belongs to a folder and what to the document?
2. Is the comparing table good for filling in conditions?
3. Is a rule for several folders understood?
4. Is the file readable, and would one change it by hand?

### 5.10 Import

- **Quantity and unit:** HDF5 (netCDF-4 too) from `long_name` and `units`; FITS from `TUNIT` and
  `BUNIT`; plugins by `quantity=` and `unit=`.
- **Conditions:** plugins give them as values, into the folder of the import.
- **CSV:** the dialog can say that a row after the header is the quantity, the unit or a comment
  (#543). Splitting headers such as `Time (s)` is an option, off by default.
- **Veusz' documents** become the two trees when opened. Datasets named `run1/x` go into
  folders, constants and functions become values and functions. A name used twice, or a dataset
  `a` beside `a/b`, cannot be kept: the later one gets another name, what uses it follows, and
  it is reported.

## 6. What is left out

| Left out | Why |
|---|---|
| Units that convert or calculate (#138) | They would be needed in every expression, plugin, fit and constant. A partial version gives wrong answers quietly |
| Classes, required conditions, inheritance | One would design types before drawing a figure. A measurement is what is in its folder |
| A label for datasets (#139) | §3 |
| Free attributes of a column (#137) | A value beside it does it: `y_detector`. To be seen whether that is enough |
| Folders as values in expressions, `peak(run1)` | They hide what an expression depends on. Rules and Collect do it |
| JSON, TOML or a zip as the file | JSON and TOML have no place for types and expressions, a zip cannot be compared |

## 7. Risks

- **It is a change of the core.** Datasets, parts, undo, links, snapshots for workers and all
  panes use the two flat lists. The tests are the safety: Veusz' documents have to draw as
  before at every stage.
- **Old Feusz documents no longer open**, nor can figures in Word and PowerPoint or in images
  that were made with a released version be edited (D37). The examples and the gallery are
  converted once, when the format changes.
- **A wrong unit is worse than none.** `TickLabels/scale`, changed values and a file with
  another unit do not change it. An axis with a scale other than 1 and `AXISTITLE()` gets a
  warning on export.
- **Names looked up outwards** can find something unexpected, for example `T` of the document
  where `run4` has none. The details show what a name means. Columns are excluded.
- **Seven modes are many**, and "Data" means something else than before. The gaps in the bar and
  the shared choice of the folder have to make clear that they show one thing. The first trial
  has to tell; the manual and the pictures in it change with the names.
- **The Data mode could grow into a second editor of everything.** What needs more than one cell
  belongs to the other modes.

## 8. Earlier proposals, and why they were changed

1. *Label, quantity and unit as fields of a dataset*, with a command `DescribeData()`: it put
   into the column what belongs to the measurement (§3).
2. *Variables below the dataset*, `run1/y/unit`: chosen because released versions could read it.
   Without that condition (D37) it has only faults (F3, F9).
3. *Data and Variables as one mode, Functions and Analysis kept*: they were taken for rules that
   belong to nothing. A calibration curve and a fit do belong to something.
4. *Two modes only, Data and Plot*, with one page that edits everything in a folder: from one
   tree it does not follow that there is one page. It would have lost the spreadsheet (sorting,
   filling, find and replace, exchange with Excel), the preview and domain of functions and the
   settings of fits, or needed them to be built again.
5. *Commands in the file, sorted by folder*: nested dicts say the same without an order in which
   they have to be run.

## 9. Stages and questions

| Stage | Contents | Size |
|---|---|---|
| 1 | No more saving for Veusz (D38). Done 2026-12-30 | Small |
| 2 | One data tree in the core: order, names, attributes, sources; rename, copy, delete; names looked up outwards | Large |
| 3 | The new `.fsz` and `.fszh5`, the examples converted; `doc.data` and `doc.figure` | Large |
| 4 | Key texts and `AXISTITLE()` | Medium |
| 5 | The window: lists that are the filtered tree, "Sheets" with quantity and unit, then the new Data mode | Medium |
| 6 | Rules, Collect, import of quantities and units | Large |

Stage 3 comes before the window, so that no document of the new structure is ever saved in the
old format. Between stages 2 and 3 there is no release. Tests that matter most: Veusz' documents
drawn as before; the same text after reading and writing; undo; each kind of reference to a
renamed thing.

| # | Question | Proposed |
|---|---|---|
| 1 | Default style of units | "Time (s)" |
| 2 | Style sheets (`.vst`) | A `.fsz` with only a `figure` |
| 3 | When? | Not in 0.2.1, which gets fixes only; as 0.3.0 |
