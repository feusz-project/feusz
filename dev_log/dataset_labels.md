# The structure of data: measurements, conditions, quantities and units

Written 2026-12-29, revised the same day after discussion with the owner. A proposal;
nothing is built. It began with Veusz' requests for labels and units of datasets (§1) and
led to a wider question: what structure data should have in Feusz. The questions for the
owner are in §9.

**To try it:** open [data_mode_prototype.html](data_mode_prototype.html) in a browser. It is a
sketch of the window in §5.7 with made-up data, not a part of Feusz.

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

- **The unit of data is a measurement:** columns, the conditions they were taken under,
  and what was calculated from them. In Feusz it is a folder. The folder exists already, but
  only as a part of names; it has to become a thing that can be renamed, copied,
  deleted and worked on as a whole.
- **Conditions are variables in the folder**, beside its datasets: `run1/sample`,
  `run1/T`. This works today.
- **A column has a quantity and a unit**, as text variables below it: `run1/y/quantity`,
  `run1/y/unit`. Feusz gives these two names a meaning: axis titles can be made from them.
- **No label for datasets.** What tells curves apart in a key belongs to the measurement
  (its sample, its temperature) or is the name of the column.
- **Units are for display.** Feusz does not convert units or calculate with them.
- **Data and Variables become one mode**, as they show parts of the same thing: a page
  for a folder, and a table to compare several.

The reason is the purpose of Feusz (D34, D25): the figure is a document that can be
reproduced, and what the data are should be written once, with the data, not again in
every graph.

## 3. What belongs where

| Belongs to | What | Example | Shown in |
|---|---|---|---|
| Measurement (folder) | Conditions, sample, source file | 298.15 ± 0.5 K, "Sample A" | Keys, labels, further calculation |
| Column (dataset) | Values, errors, quantity, unit | Absorbance, a.u. | Axis and colour bar titles |
| Figure (widgets) | How it is shown | Colours, ranges, the place of the key | |

A key says *which* data they are, an axis *what* is measured. This is the question nobody
asked in Veusz (§1.3), and why one label for both does not work:

| Data | Key wants | Axis wants |
|---|---|---|
| Columns `time`, `voltage` | (one curve: often no key) | Time (s), Voltage (mV) |
| Columns `drugA`, `drugB`, `drugC` (gallery 05) | Their names | Response (%) |
| Folders `run1/y`, `run2/y` | Sample or temperature | Absorbance (a.u.) |

**Why no label.** With conditions in the folder it would be a second place for the
sample's name. It would also fix one answer where the figure has the choice: the same
measurements are told apart by sample in one figure, by temperature in another. For the
wide table in the second row the column's name does it, and the key text of a plot can
always be typed.

**Why not one variable holding everything**, such as `{'T': 298, 'y': [1, 2]}`. It gives
"does not give a number" today. If it were allowed, its inside would be one lump: no table to edit it in,
no errors, no link to a file, no calculation of only what changed, and no datasets for
Veusz. It is also against D26. A folder gives the same way of writing, `run1.y`, with each
part on its own.

## 4. What works now, and what does not

All of this was tried on 2026-12-29 with the current version.

```python
SetData('run1/time', [0, 1, 2])
SetData('run1/absorbance', [1.0, 0.5, 0.2])
SetVariable('run1/sample', 'Sample A', kind='text')
SetVariable('run1/temperature', '298.15', error='0.5')
SetVariable('run1/absorbance/quantity', 'Absorbance', kind='text')
SetVariable('run1/absorbance/unit', 'a.u.', kind='text')
```

| Written | Where | Result |
|---|---|---|
| `run1.absorbance/run1.temperature` | A dataset's expression | Calculated |
| `run1.y.max()` | A variable | Calculated |
| `run1.T - 273.15` | A variable | 24.9 ± 0.5 |
| `[run1.T, run2.T, run3.T]` | A dataset's expression | A column, also with errors |
| `%{{ run1.sample }}%, %{{ run1.temperature }}% K` | Key text | Sample A, 298.1 ± 0.5 K |
| `%{{ run1.absorbance.quantity }}% (%{{ run1.absorbance.unit }}%)` | Axis title | Absorbance (a.u.) |

Single values are expressed well. What fails is everything about the folder as a whole:

| # | Fault | Kind |
|---|---|---|
| F1 | Renaming a folder moves its datasets only. Its variables, and the texts that use them, keep the old name | To be fixed in any case |
| F2 | Deleting a folder leaves its variables | To be fixed in any case |
| F3 | Renaming a dataset leaves its `unit` and `quantity` behind | Follows from this proposal |
| F4 | A variable cannot be below a name that is not an identifier: `wave number/unit` is refused. Such names are common: columns `Time (s)`, folders named after files (`sample-1`), as the import does by default | Blocks this proposal |
| F5 | Saved as `.vsz`, a text with `%{{ run1.y.unit }}%` keeps the expression, which Veusz cannot read. `%{{ run1.T }}%` becomes its value, as it should. The cause may be that the dataset `run1/y` is found first | To be fixed in any case |
| F6 | `%{{ sample }}%` in the key text of a plot with the data scope `run1` is an error: it is looked up where the key is, not where the data are | Missing |
| F7 | Nothing works on several measurements: `[r.T for r in (run1, run2)]` and `peak(run1)` fail, as `run1` is no value; each new measurement has to be added to each expression | Missing |
| F8 | Texts cannot be collected into a column: `[run1.sample, run2.sample]` | Missing |
| F9 | The unit of a variable is not found with dots: `run1.T.unit` is an error ("no attribute 'unit'"), as `run1.T` is found first and is a number. `` `run1/T/unit` `` works, and so does `run1.y.unit` below a dataset | Blocks units of conditions |
| F10 | A variable or function in a folder does not find the others there by their short names: with `run1/k`, the variable `run1/w` = `k*2` and the function `run1/dec` = `k*t` are errors. Only `run1.k` works, so a copy of a folder still refers to the first one | Missing |

## 5. Design

### 5.1 What belongs to what

The page of a figure is a tree of widgets; its data are a tree too. There is **one kind of
object, the folder.** A measurement, a file, a sample with several measurements and the
results of an operation are all named groups of parts. Separate kinds would make the user
decide first whether something is a file or a measurement. What differs is where the parts
come from, and the window shows that:

| Group | Example | In the window |
|---|---|---|
| Read from a file | `run1` | The file's name, and Reload |
| Made by hand | `calib` | All can be edited |
| Results of an operation | `run1/fit` | Not edited here; a link to the operation |
| A group of groups | `sampleA/run1` | One inside the other |

The window says "folder", as now. "Measurement" would be wrong for a calibration or a
simulation.

**What belongs to no folder** is at the top level. That is not a place for leftovers: it belongs to
the document.
- *Variables* there are constants for all (`R`, a threshold), and are found from every folder.
- *Datasets* there are enough for a figure with one table. They are not used
  in place of one that is missing in a folder (scopes are strict, `knowledge.md` §3.2), as that
  would draw the wrong data.

**A part is in one folder only.** Groups across folders are made with tags.

**Results** of one measurement go into its folder, those of several into a folder of their own.

| Name | What | In expressions |
|---|---|---|
| `R` | A constant of the document | `R` |
| `run1/T` | A condition | `run1.T`; in its own folder `T`, once F10 is fixed |
| `run1/y` | A column | `run1.y` |
| `run1/y/unit` | Its unit | `run1.y.unit` |
| `run1/T/unit` | The unit of a condition | `run1.T.unit`, once F9 is fixed |
| `run1/fit/k` | A result | `run1.fit.k` |
| `summary/k` | A column collected from several | `summary.k` |
| `sample-1/T` | A condition, with a name that is no identifier | `` `sample-1/T` `` |

### 5.2 The folder as a thing

- **Rename, move, copy, delete, copy to another document** take all parts of a folder:
  datasets, variables, functions and operations with their results. One undo step; all that
  refers to them follows a rename (rule 4 of `project_plan.md` §7.6).
- **A dataset takes the variables below it** in the same way.
- **Names (F4).** Any part may be in a folder, or below a dataset, whose name is not an
  identifier. Its own last name stays an identifier. Expressions write the path in backquotes, as for datasets:
  `` `sample-1/T` ``. A document with such a name cannot be opened by the versions released
  so far.
- Folders stay virtual. There is no command that makes one, and nothing is saved for it.

### 5.3 Quantity and unit

- Text variables with these names, directly below a dataset. No new command and no new
  field in files. Import plugins that give variables can fill them in today.
- Texts have Veusz' markup: `cm^{-1}`, `\Delta T`.
- Without `quantity` the name of the column is used, so most columns only need a unit.
- **Conditions have a unit too**, `run1/T/unit`: the sketch showed that the title of a
  graph against `T` needs it. The variable can be made today, but is read in backquotes only
  (F9). The error has the unit of the value. Collect (§5.6) passes units on; operations have
  a field for the units of their results.
- `run1/y/unit` belongs to `run1/y` alone. There is no inheritance from other
  folders; the window sets it for several datasets at once.

| Action | Quantity and unit |
|---|---|
| Change of values, reload, `SetData()` on an existing name | Kept |
| Rename, move, copy, delete of the dataset | Go with it |
| Import over an existing name | Those in the file replace them. If it has none they are kept, and the dialog says so with the unit, as it may be other data |
| Expression, filter, operation | None. Feusz cannot know the unit of a result |

### 5.4 Axis titles

`AXISTITLE()` in the title of an axis or colour bar gives quantity and unit of the data shown
on it: "Absorbance (a.u.)". It mixes with other text and follows the data. An empty title
stays empty, so existing documents do not change, and no setting changes itself (§1.2,
points 2 and 3).

With several plots it never picks one silently:
- the same quantity and unit everywhere: once, "Response (%)";
- different quantities, one unit: "Voltage A, Voltage B (mV)";
- different units: each with its own, "Current (mA), Voltage (mV)".

Plots of functions and hidden plots do not count.

The style is one setting of the document, as journals differ: "Time (s)" (default),
"Time / s", "Time [s]".

It is resolved in C++, so that a document with static data draws without Python
(principle 2). Which plots are on an axis has to be known in `src/core` for this;
`lookupAxis()` is in `src/render` now.

### 5.5 Key texts

Names in the key text of a plot are looked up **where its data are** (F6): in the folder of its
data, then at the top level. `%{{ sample }}%` then works in every plot, and
follows when the plot is given another measurement.

- Which data: y for xy plots, the second dataset for polar and ternary points, the data
  of histograms, images and contours. Bar charts and box plots have several datasets: only
  their data scope counts.
- One change for existing documents: if a name is both at the top level and in the folder, a key
  now shows the first and will show the second. Only documents made with Feusz can be
  concerned. To be named in the release notes.

This is the answer to #139 and #397. A plot made in the window also starts with a key text:
the name of the column, or of the measurement if there are several. That is plain text,
which the user can change. `Add()` in scripts stays as in Veusz.

### 5.6 Several measurements

The figure this is for: a rate constant from each of several measurements, against their
temperature. Two additions to the Analysis mode, in place of new syntax in expressions:

- **Collect:** from the folders `run*`, one row for each: `T`, `sample`, `fit/k`. It
  gives datasets, with errors, texts as text (F8). A new measurement adds a row.
- **For each folder:** an operation can be given `run*` in place of one input, and puts
  its results into each folder (`run1/fit`, `run2/fit`).

As operations they show what they use and where they are used, follow renames, and can be
manual. Measurements can lack a value: the row is empty, with a warning. The
order is by name, with numbers counted (`run2` before `run10`).

Folders as values in expressions (`peak(run1)`) are left out. They would do the same in a second
way, and hide from Feusz what an expression depends on.

### 5.7 The window

Data and Variables become one mode. The modes are then a figure, its data, and the two
kinds of rules:

| Mode | Holds |
|---|---|
| Plot | Pages and widgets |
| Data | The tree of measurements: conditions, columns, results |
| Functions | Models and conversions |
| Analysis | Operations |

The tree is at the left. **What is in the middle depends on what is selected in it.**

**One folder:** all of it on one page.

```text
run1        From run1.csv   [Reload] [Add to graph]
Conditions  sample   Sample A
            T        298.15   0.5   K
Columns                 time      absorbance
            quantity    Time      Absorbance
            unit        s         a.u.
            1           0         1.0120
            2           1         0.8867
Results     fit/k    0.101 +/- 0.002  s^-1     -> open in Analysis
```

**Several folders:** a table to compare them. Feusz has nothing like it now.

```text
          sample     T (K)     fit/k (s^-1)
run1      Sample A   298.15    0.101 +/- 0.002
run2      Sample A   308.15    0.171 +/- 0.002
run4      Sample B   missing   0.470 +/- 0.002
```

Conditions are filled in here for all measurements at once, a missing one is seen, and
"Collect into columns" makes the datasets of §5.6 from it.

**The top level:** the same page, with the constants and the columns that belong to no
folder. If there are no folders and no constants, the place for values is folded, and it
looks nearly as the Data mode does now.

**One part:** details at the side: its name in expressions, expression, error, format,
what it uses and where it is used. This is what the Variables mode does now. Constants with
long expressions are edited here too.

- Quantity and unit are rows above the values. They are not listed among the
  variables.
- 2D datasets and very long columns do not fit on one page: a line for each, which opens a
  view of its own.
- "Insert value" at a text offers the conditions of the plot's own measurement first.

**With the figure:** a plot names a folder and the columns in it. Choosing another folder
changes the curve, its key and the axis titles together. A folder dropped on a graph adds a
plot like the one that is there.

**The sketch** (`data_mode_prototype.html`) has all of this except 2D data, tags, folders
in folders and formats. It starts with several measurements, one table or nothing. What to
look for:

1. Is one table still as simple as now?
2. Is it clear what belongs to a folder and what to the document?
3. Is the comparing table found, and is it enough to fill in conditions? It has no errors
   and no units to edit.
4. Is the Variables mode missed?
5. Is "for each folder: `run*`" in Analysis understood?

This changes a part of D25 (separate modes for Data and Variables). What D25 is about, that each
part is edited in one place, stays.

### 5.8 Import

- **Quantity and unit:** HDF5 (netCDF-4 files are HDF5 too) from `long_name` and
  `units`; FITS from `TUNIT` and `BUNIT`; plugins by `quantity=` and `unit=` of their
  datasets.
- **Conditions:** plugins give them as variables already, into the folder of the import.
- **CSV:** the dialog can say that a row after the header is the quantity, the unit or a
  comment (#543; such rows can only be ignored now). Splitting headers such as `Time (s)` is an
  option, off by default. The dataset's name stays the whole header, as links use it.
  `voltage_mV` is not split: `x_max` looks the same.

### 5.9 Files

- `.fsz`, `.fszh5`: ordinary `SetVariable()` commands. The released versions open
  such a document; only a title with `AXISTITLE()` shows an error there. The first proposal had a
  command of its own, which they cannot read (§8).
- `.vsz`: texts are written with what they show now, the variables as `#feusz:` comments,
  as today (after F5).

## 6. What is left out

| Left out | Why |
|---|---|
| Units that convert or calculate (#138) | They would be needed in every expression, plugin, fit and constant. A partial version gives wrong answers quietly. A "convert units" operation or plugin can write the new unit |
| Classes, required conditions, inheritance | One would design types before drawing a figure. A measurement is what is in its folder |
| Free attributes (#137) | They are variables below the dataset: `run1/y/detector` |
| A label for datasets (#139) | §3 |

## 7. Risks

- **A wrong unit is worse than none.** `TickLabels/scale`, changed values and a file
  with another unit do not change it. An axis with a scale other than 1 and `AXISTITLE()`
  gets a warning on export. The rest goes into the manual.
- **The names `quantity` and `unit` get a meaning.** A user may have such a variable
  below a dataset already. It is unlikely, and it changes nothing without `AXISTITLE()`,
  except where the window shows it.
- **One mode less** is a visible change for those used to Variables. The sketch is there
  to decide it.
- **Moving everything in a folder** touches renaming, which is the most intricate part of
  the core. It needs tests for each kind of part and each kind of reference.

## 8. The first proposal, and why it was changed

It gave each dataset three fields of its own, label, quantity and unit, with a command
`DescribeData()` and functions `LABEL()` and `UNIT()`. Changed because:
- it put into a column what belongs to the measurement (§3);
- it needed a new command. Tried: the released versions refuse a file with
  `DescribeData()`. `SetDataAttr()`, the name in PR #164, is worse: they take what starts with
  `SetData` as making a dataset, and then have none of that name;
- variables in folders do the same already, and are part of expressions, undo and
  dependencies.

Also dropped: an empty key text or "Auto" that shows a name (changes old documents, no
way to leave a plot out), and copying a label into settings when the data change (§1.2, point 2).

## 9. Stages and questions

Each stage can be released alone.

| Stage | Contents | Size | Answers |
|---|---|---|---|
| 1 | Folders and datasets take all their parts along (F1–F3); names (F4, F9, F10); texts for Veusz (F5) | Medium | Faults |
| 2 | Key texts look where the data are (F6); `AXISTITLE()` and its style; names as first key texts | Medium | #139, #397, the display part of #138 |
| 3 | Data and Variables in one mode: the page of a folder, the table to compare, details | Large | #138 |
| 4 | Import of quantities and units | Medium | #543 |
| 5 | Collect, and operations for each folder (F7, F8) | Large | |

Stage 1 is worth doing whatever is decided about the others. Tests that matter most:
round trips through `.fsz`, `.fszh5` and `.vsz`; undo; every kind of reference to a renamed
folder; relative names in data scopes; Veusz' documents drawn as before.

| # | Question | Proposed |
|---|---|---|
| 1 | The folder as a measurement, as the base of all this? | Yes |
| 2 | Quantity and unit as variables with a meaning, for display only, without a label? | Yes |
| 3 | Data and Variables as one mode (changes D25)? | Yes; to be decided with the sketch (§5.7) |
| 4 | Default style of units | "Time (s)" |
| 5 | When? | Stage 1 in 0.2.1, stage 2 with it if it is ready; the others after |
