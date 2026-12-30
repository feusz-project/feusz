# Data, figures and reproducible documents

Design, 2026-12-30. Start with §2 for the recommendation and §5 for the contract.
The owner chose two trees written as nested dictionaries with typed values, read without
execution (D3). D25 retains specialised editors. All stages of §9 were built on 2026-12-30;
where the result differs from this text, `development_log.md` says so for each stage.

[Window prototype](data_mode_prototype.html) illustrates an earlier design (§5.9).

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

## 2. Design for the next experiment

Take a published page with observations, a fit, residuals and a caption quoting the rate.
Replace run 1 with run 2 once. All four should follow, the calibration should stay fixed,
and a missing temperature should be visible before export. Send the page to a colleague
without the CSV or fit plugin. They should be able to see which numbers produced it and
which parts they can recompute. These are the tests for D34.

Keep **two ordered trees**. The data tree owns reusable scientific objects. The figure
tree owns presentation. Use three independent relationships across those trees:

| Question | Representation | Example |
|---|---|---|
| What changes together when a measurement is replaced? | A scope on a figure subtree with relative inputs | One graph binds to `/run1`, its plots request `time`, `absorbance` and `fit/model` |
| What must be recalculated? | Dependencies derived from typed references and expressions | One calibration feeds many runs. Each fit supplies several outputs |
| Which observations must stay together? | An optional shared row axis on columns | Time, signal and point labels share rows. A dense fitted curve has its own sampling |

A folder is cheap. Use it for one run, a calibration, a table or a set of results.
A single CSV can live at the root. Keep a wide table wide and a long table long.
Use a filter to select a series from a long table. Do not require a folder per category,
a rectangular workbook per document or a copy of the data per plot. Tags and sheets
select existing objects. They confer neither ownership nor row correspondence.

Keep one authoritative model in C++. GUI, Python and command line apply the same
validated edits. Store the definitions and the evidence needed to reproduce the page.
Rebuild lookup indexes, dependency edges and screen views when opening the file.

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
| F4 | A variable cannot be below a name that is not an identifier (`sample-1/T`), though the import makes such folders by default | Quoted paths (§5.3) |
| F5 | Saved as `.vsz`, a text with `%{{ run1.y.unit }}%` keeps the expression, which Veusz cannot read | Gone with D38 |
| F6 | `%{{ sample }}%` in the key text of a plot with the data scope `run1` is an error: it is looked up where the key is | §5.6 |
| F7 | Nothing works on several measurements; each new one has to be added to each expression | Rules, Collect (§5.5) |
| F8 | Texts cannot be collected into a column | Collect |
| F9 | `run1.T.unit` is an error, as `run1.T` is found first and is a number | Attributes |
| F10 | A variable or function in a folder does not find the others there by short names: with `run1/k`, the variable `run1/w` = `k*2` is an error. A copy of a folder still refers to the first one | §5.3 |

What works and stays: expressions carry errors (`run1.T - 273.15` gives 25.0 ± 0.5), labels show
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

| Sources of a folder | Example | Its contents |
|---|---|---|
| None | `calib` | All can be edited |
| One or more files | `run1` | Columns from the file, which are only there (§5.7); conditions and others beside them are the user's |
| An operation | `run1/fit` | Results, renewed when calculated; not edited, except units and names |

**Ownership of imported data.** Generalise a folder's single source to a local list of
named sources, including at the root. `source=` abbreviates a single default source.
An imported item records `(source key, origin)`, where origin identifies a field in the
source independently of its local name. For one source the key can be omitted. Retain
the import options, field selection and mapping. Two CSVs may thus contribute to one
measurement without merging their rows. Give each operation its own output folder: a folder
filled by an operation has that source only.

**Every datum has one place** (D40, the owner, 2026-12-30). What is linked to a file is in
that file only: the document says how to read it, not its values. What is not linked is in
the document only. Two copies of the same data can differ, and then nobody knows which
one a figure shows.

Keep payloads immutable and share unchanged arrays with undo and worker snapshots.
Use opaque handles within the open document for selection, references and history.
Save readable paths. A handle survives a move. A copy gets fresh handles and remaps
internal links. External links keep their targets. A copied source keeps its file path
until explicitly relinked, which the copy dialog should show.

### 5.2 The parts

| Type | First argument | Others |
|---|---|---|
| `Value` | A number, a text, a date, or `Expression` | `error`, `unit`, `format` |
| `Column` | A list of numbers, texts or dates, or `Expression` | `error` (or `error_plus`, `error_minus`), `quantity`, `unit`, `rows` |
| `Grid` | Rows of numbers (2D), or `Expression` | `x`, `y` (ranges or positions), `quantity`, `unit` |
| `Function` | Its expression | `over`, `params` |
| `Rule` | A kind of operation | Its settings, `each`, `into`, `units` |
| `Folder` | | `source` or `sources`, `items` |

Include `Array(shape, values)` for numeric N-dimensional datasets, preserving rank,
shape and element order even for empty dimensions. Keep `Grid` for the common 2D case
with axis ranges, centres or edges and axis quantities and units. Preserve range generators
as definitions. A number or string abbreviates a literal `Value`, a bare dict a plain folder.
Use explicit date/time literals. A string such as `'k*2'` is text unless wrapped in
`Expression`. Declare the result kind and element type even when no values are available.

**Rows.** For example, `Column([0, 1], rows='points')` and
`Column([3, 5], rows='points')` in one folder share an ordered row axis. A plain key belongs
to the folder. A path names the axis of another folder: the residuals in `run1/fit` have
`rows='../points'`, as they belong to the observations of `run1`. Such a path is a fixed
reference (§5.3) and follows a rename or copy. Columns of one rectangular source share its
rows without saying so in the file. `rows` is written for the others only. Independent
columns may have any lengths. Equal length alone never establishes a shared axis. A fit sampled at
500 points can live beside 12 observations. Error arrays always
follow their parent, including asymmetric errors with the existing sign convention.

- A sheet sort or filter changes the view. Committing a row edit permutes, inserts or
  removes complete observations, including hidden members. Recompute dependent columns.
  Offer a derived selection for read-only inputs. Never reorder just one member.
- Pointwise operations preserve a common axis. Filtering produces a new one shared by
  the selected outputs. Choosing two columns as x and y of a plot is an explicit choice to
  pair them by position; nothing more is asked. If their lengths or axes differ, warn, and
  draw the points that both have, as Veusz does. Never silently truncate, pad or join by
  value.
- `nan` is a missing number, as now. A validity mask that tells a missing cell from `nan`
  or from empty text is left until an example needs it: it would reach into drawing,
  expressions and plugins. A missing field, a failed calculation and a missing cell require
  different diagnostics. Blank sheet space beyond a column's end is outside the data.

- **Quantity and unit** are texts with Veusz' markup (`cm^{-1}`, `\Delta T`). Without a quantity
  the name of the column is used. They are display only.

| Action | Quantity and unit |
|---|---|
| Change of values, new calculation | Kept |
| Rename, move, copy, delete | Go with the thing |
| Reading a file, when opening or by Reload | Those of the file, as they belong to its values: with values in mV the axis says mV. A unit given in the document stays. Another unit in the file than before is told in both cases (`file_unit` keeps what the file had, if the document has another) |
| Copy or filter preserving the measured quantity | Carry quantity and unit through |
| General expression or calculation | Require an explicit unit if desired. A rule can supply output units |

Changing a unit edits text only. Show the old and new unit when replacing data.
For example, `Value(Expression('T - 273.15'), unit='°C')` performs the numerical
conversion explicitly. Preserve the existing propagation of uncertainty and shared
inputs. Reusing one uncertain constant twice must not create two independent errors.

### 5.3 References and substitution

Use two binding behaviours. The editor shows the resolved path and kind for each input.

1. **Fixed references** in data definitions bind to a particular object. Resolve function
   arguments first, then local names. Permit explicit `../` and absolute `/` paths for
   shared values. Offer completion for enclosing names and save them qualified: `k*R` typed
   in `run1` is saved as `` k*`/R` ``. That reads worse, but a local `R` added later cannot
   take its place. The window may show the short name. Functions
   capture their definition scope. A missing local `T` never silently becomes a global `T`.
2. **Relative inputs** in a scoped figure or rule describe what each target must provide.
   Inherit the nearest figure scope, with an explicit override for a child. Absolute
   references such as `/calib/gain` stay fixed. Check all required paths, types and
   row relationships before switching the scope in one undo step.
   List affected widgets and unresolved inputs. Switching is still possible after that: what
   lacks its input is not drawn and says why. Never leave one curve on the previous run.
   Units are texts for display, so a difference in them is a warning only.

Use dots for descent (`run1.fit.k`), backquoted paths for names such as
`` `sample-1/T` `` and `.unit`, `.quantity`, `.error` for attributes of leaves.
A folder's `unit` child remains a child. Disallow empty names, `.` and `..`, slash and
backquote. Resolve references after constructing both trees so forward links work.

Rewrite parsed references on rename or move, including labels, settings, functions
and operation inputs. Qualify paths to avoid capture. Never replace substrings in
literal text. For a shared relative input, preview a coordinated rename across targets
or flag the broken binding (§5.5). Report opaque Python dependencies for review.
Before deletion list consumers. Require explicit repair or removal of affected links
so recreating the same path cannot silently reconnect a broken fixed reference.
Undo restores the entire edit.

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
- **The start values and limits of a fit are numbers or expressions** (2026-12-30), read in the
  folder of each fit: one number for all makes fits fail where measurements differ by orders of
  magnitude. The rule keeps the text. An expression without a value fails that fit only.
- **Collect** visits matching folders in saved order. Include the source path per row.
  Collect text, dates and numeric values with errors on one row axis. Keep gaps with
  reasons. Report conflicting types or units by folder before combining results.
- Preview membership. Exclude generated folders and refuse destination collisions.
  Renaming one run's input must not rewrite the rule for all runs.
- Report dependency cycles with the path around the loop. Invalidate downstream
  results on input, membership or definition changes. Compute each fit once per input
  revision and publish all outputs together. Discard late worker results. A failed
  run invalidates only its dependants. Report failures beside the run and on export.

### 5.6 Key texts and axis titles

- **Names in the key text of a plot** are looked up where its data are: in its folder, using
  the plot scope (§5.3). `%{{ sample }}%` works in every plot, and follows when the plot is given another
  folder. This is the answer to #139 and #397.
- **`AXISTITLE()`** in the title of an axis or colour bar gives quantity and unit of the data on
  it. With several plots it never picks one silently:
  - the same everywhere: once, "Response (%)";
  - different quantities, one unit: "Voltage A, Voltage B (mV)";
  - different units: each with its own, "Current (mA), Voltage (mV)".
- An empty title stays empty; no setting changes itself (§1.2, points 2 and 3). Plots of
  functions and hidden plots do not count.
- The style of units is one setting of the document, `unitStyle`: "Time (s)", "Time / s" or
  "Time [s]".
- It is resolved in C++ (`src/render/axistitle.cpp`), so that static documents draw without
  Python. It has to be alone in its `%{{ }}%`; text can stand around that.
- Data without quantity and unit go by their names if nothing on the axis has either.
  Expressions typed in a plot and stacks of parts of a whole have no title.

### 5.7 The file

```python
document = {'format': 1}

data = {
    'R': Value(8.314, unit='J mol^{-1} K^{-1}'),
    'decay': Function('A*exp(-k*t)', over=['t'], params={'A': 1, 'k': 0.1}),
    'run1': Folder(source=File('csv', 'run1.csv'), items={
        'sample': 'Sample A',
        'T': Value(298.15, error=0.5, unit='K'),
        'T_C': Value(Expression('T - 273.15')),
        'time': Column(quantity='Time', unit='s', origin='Time'),
        'absorbance': Column(quantity='Absorbance', unit='a.u.', origin='Abs'),
        'fit': Folder(source=From('/fit_runs'), items={
            'k': Value(0.1006, error=0.0023, unit='s^{-1}', origin='k'),
        }),
    }),
    'fit_runs': Rule('Fit', {'x': 'time', 'y': 'absorbance', 'model': '/decay'},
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
  Resolve links in a temporary model before replacing the open document.
- **Kinds are texts, not names of types:** `Operation('Fit peaks', ...)`, `File('csv', ...)`,
  `Widget('xy', ...)`. Plugins bring kinds of their own, and the reader does not have to know
  them to keep them.
- **Settings of widgets** are Veusz' names, nested by group; only those that differ from the
  default are written. A setting can be an `Expression` (D33) or a `Reference`.
- **A key given twice is an error.** Python itself takes the last one without a word, and data
  would be lost.
- **`format`** is one number, the first thing in the document. A file with another is refused,
  not misread. There is no conversion before v1.0.0 (D37).
  - The number is looked at before the rest is parsed, so that a newer file is told as such
    ("Update Feusz to open it") even if its syntax is new.
  - What every version has to keep for that: the first statement is `document = {'format': N`,
    and a `.fszh5` has the text in `/manifest`.
  - **When it goes up:** in each release whose files an older version would refuse or take for
    something else: a new type, key or argument, or another meaning of one. Not for a new kind
    of widget, setting or operation: these are kept or left out with a message. Once for a
    release, however many changes it has. `kFormat` in `core/fszformat.h`.
  - 1 is the format of 0.3.0, as released. It may change until then.
  - The version of Feusz is not written: the same document gives the same text.
- **Linked data are not saved** (D40), in `.fsz` and `.fszh5` alike, also those that a
  user's plugin read. The document has the path from itself to the file, the options, the
  file's digest, and for each thing its name in the file (`origin`), its kind, and the
  quantity and unit. Values beside an `origin` are not used, with a warning.
- **Opening reads the files.** If a digest is another than when the document was saved,
  that is told. Other columns the file has are not added; Reload adds them.
- **What the file does not give is missing**, with the reason: the file is not there, the
  column has another name, the plugin is not switched on, the document is not trusted. It
  is empty, never filled with former values, which would stand beside new ones of the same
  file. Its definition stays in the document, so everything is back when the file is.
  An export from the command line, or with `strict=True`, fails with missing data.
- **A copy with its data** (**File > Save a copy with its data…**, `Save(…, with_data=True)`) is
  for sending and archiving. It has all values and no links. `copied_from` tells the name
  and digest of the file, for the record only. It cannot be made while data are missing.
  Documents in pictures, in Office and on the clipboard always are such copies.
- **Save computed results** where they cannot be had again (below), with errors. Identify
  computations by their inputs, settings and seed where relevant. The version of the
  operation or plugin is recorded for information; another version alone does not make
  results out of date. Keep this information once per producer.
- Results of automatic operations that Feusz has itself are not saved: they are always
  calculated again. Those of manual ones, fits and plugins are saved.
- If the plugin of an operation is unavailable, show matching results as frozen. On input changes, exclude
  stale results from drawing and export until recalculated. Operations set to update by
  hand are the exception, as now: their last results stay in use, marked as out of date in
  the window and reported on export.
- Stage Reload by origin. Preview missing fields, changed types or units and affected
  plots. Preserve local additions. A file that cannot be read at all leaves the values that
  an open document has in memory, and is told. Commit accepted changes and invalidations together
  or leave the document untouched.
- **The same document gives the same text:** no time of saving, no version of the program that saved it.
  Numbers are the shortest that give the same value.
- `document` also holds imports for Python, named colours and colour maps, and the definitions
  of Veusz' documents that fit nowhere else.
- Trust (§5 of `project_plan.md`) is still needed for functions, imports and plugins, but no
  longer for a file's own statements.

**Two encodings, one model.** In `.fszh5` store the same text at `/manifest`.
Replace large lists by `Stored('/data/run1/time/values')` references. Each array
has a group with datasets for values, errors and coordinates as applicable.
Validate type and shape. Mirror units as attributes for other readers. The manifest
is authoritative. Images, Office and clipboard transfers use self-contained text
including required dependencies.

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

**One selection across views.** Data answers “what feeds this figure?” and Sheets
answers “which points were measured?”. Keep the specialist editors. Shortcuts are provisional.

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

**With the figure:** jump from a plot to its inputs and back to their consumers.
Show inherited scope, fixed references, missing inputs and frozen results. Dropping a
folder on a graph previews adding a series or switching scope. Show affected curves,
residuals, keys and titles. For several panels choose their common parent as scope.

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
| Other encodings | Tagged JSON could encode the model. The chosen syntax keeps typed expressions close to the Python API |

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
- **A scope can bind the wrong series** even when lengths match. Show quantity, unit,
  source and a preview of each binding. Warn on changed metadata.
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
| 2a | One data tree in the core: order, names, attributes; rename, move, copy, delete; undo. Done 2026-12-30 | Large |
| 2b | References: fixed and relative, scopes, repair of links. Done 2026-12-30 | Large |
| 2c | Sources and origins, reload by origin; row axes. Done 2026-12-30 | Medium |
| 3 | The new `.fsz` and `.fszh5`, the examples converted; `doc.data` and `doc.figure`. Done 2026-12-30 | Large |
| 4 | Key texts and `AXISTITLE()`. Done 2026-12-30 | Medium |
| 5 | The window: lists that are the filtered tree, "Sheets" with quantity and unit, then the new Data mode. Done 2026-12-30 | Medium |
| 6 | Rules, Collect, import of quantities and units. Done 2026-12-30 | Large |

Do not release between stages 2a and 3. Before 2a, build a small fixture with two runs,
one shared calibration, unequal sampling, a fit and a two-panel figure. Each stage is done
when the tests below that it can meet pass.

| Test | Pass condition |
|---|---|
| Change scope and undo | All relative inputs follow together. Calibration stays fixed. Missing local temperature is reported even if the root has one |
| Copy, move, rename and delete | Internal links follow the copy, external links retain targets, undo restores order and references (F1–F4, F9–F10) |
| Sort and filter observations | Labels, residuals in `run1/fit` and both errors follow. The dense fit grid stays unchanged |
| Reload after a header disappears | No silent remapping. The column is missing, also after saving and opening; no old values beside new ones. Cancel preserves the page. Late fits cannot overwrite new results |
| Open after V became mV in the file | Values and axis both change, and it is told. With a unit of the document's own: told |
| Open without the file, save, open with it | Everything is back |
| Add a run with a failed fit | Collect retains its sample and a gap. Other runs remain usable (F7–F8) |
| Render hidden curves, contours and mixed units | Keys resolve in plot scope, blanks stay blank, contour levels retain keys (F6) |
| Round-trip text, HDF5 and copies with their data, these offline | Same figure, types, ND shapes and errors. Second text save identical. Parsing executes no statements |
| Load Veusz examples including name collisions | Compare rendering with current reader. Preserve legacy name resolution during conversion. Refuse Veusz save targets (F5) |

Measure load time and peak memory on the same 300,000-value fixture in both formats
in release builds. Test single-table and batch workflows before settling shortcuts.

| # | Question | Decided by the owner (2026-12-30) |
|---|---|---|
| 1 | Default style of units | "Time (s)"; the others can be chosen |
| 2 | Style sheets (`.vst`) | A `.fsz` with only a `figure`. Done |
| 3 | When? | As 0.3.0, with the fixes that were meant for 0.2.1, which is not released |
