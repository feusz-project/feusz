# Labels and units of datasets: whether and how

Written 2026-12-29. A proposal; nothing is built. It answers Veusz #137, #139, PR #161 and
PR #164, and touches #138 (units), #397 (automatic axis titles) and #543 (several header
rows). The questions for the owner are in §7.

**Under revision:** §2 to §7 are the first proposal. In the discussion since, a folder with its
datasets and variables is seen as one measurement; the label of a dataset may then not be
needed, only its quantity and unit.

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

**Yes, in a narrow form.** A dataset gets three texts: a *label*, a *quantity* and a *unit*.
Keys and axis titles can show them and follow them.

- They are for display. Feusz does not convert units or calculate with them.
- Plots take them by a function in the text (`%{{ LABEL() }}%`), as labels already show
  variables and equations. Existing documents and scripts draw the same as before.
- Free attributes (#137) are left out until somebody has a use for them.

The reason is the purpose of Feusz (D34, D25): what a column is should be written once,
beside the data, and what shows it should follow. Today "Absorbance (a.u.)" is typed again
for every graph, and a second graph of the same data can say something else.

## 3. Is it worth it?

**For:**
- It is the wish that comes back most often among the open ones, and it helps nearly every
  figure.
- Most of what it needs exists: `%{{ … }}%` in labels, functions such as `EQ()` in them, a
  menu that inserts them, `SETTING()` relative to the widget drawn, and a value for Veusz in
  place of what it does not know.
- Import plugins and HDF5 or FITS files often know the unit, and it is lost today.

**Against:**
- One more thing to keep right. A wrong unit on an axis is worse than none (§5.6).
- Variables do part of it: a text variable `sample` and `%{{ sample }}%` work now. But it
  belongs to no dataset, so nothing connects it when the plot's data change.

**Not worth it: units that calculate** (#138). An axis that converts, `a*b` that multiplies
units, or an error for metres plus seconds would need units in every expression, plugin,
fit and constant. A partial version gives wrong answers quietly. It would also need a
library among the bundled packages. "Convert units" can be an operation or a plugin that
the user runs, which then writes the new unit; the design leaves room for it.

## 4. Two names, not one

The requests speak of one label for both the key and the axis. That fails for the most
common figure, several curves in one graph:

| Data | Key wants | Axis wants |
|---|---|---|
| Columns `time`, `voltage` | (one curve: often no key) | Time (s), Voltage (mV) |
| Columns `drugA`, `drugB`, `drugC` (gallery 05) | Drug A, Drug B, Drug C | Response (%) |
| Folders `run1/y`, `run2/y` | Sample 1, Sample 2 | Absorbance (a.u.) |

The key says *which* data they are, the axis *what* is measured. So:

| Field | Shown in | If empty |
|---|---|---|
| **Label** | Keys | The dataset's name (without its folder) |
| **Quantity** | Axis and colour bar titles | The label |
| **Unit** | Axis and colour bar titles | Nothing |

With one curve only the label is needed. All three are texts with Veusz' markup
(`cm^{-1}`, `\Delta T`). A name standing in for a missing label is escaped.

## 5. Design

### 5.1 Data

- `DatasetEntry` gets the three texts, beside `tags` and `link`. `Dataset` stays immutable
  and does not know them.
- An operation `OperationDataDescribe` sets them for some datasets in one undo step.
- **Redrawing:** `Document::replaceDatasetEntry()` now returns early if the dataset is the same object
  ("its tags or link"). It has to report a change of these texts, or plots would keep the
  old ones.

What happens to them:

| Action | The texts |
|---|---|
| Rename, move, change of values, reload, unlink | Kept |
| Duplicate, copy and paste | Copied |
| `SetData()` and other commands on an existing name | Kept (a script that updates a plot) |
| Import over an existing name | Those the file gives replace all three; if it gives none, they are removed, as it may be other data |
| Delete | Deleted (undo brings them back) |
| Expression, filter, operation | None at first. Later, operations that keep the unit (filter, smooth, mean) can pass them on; an expression never does, as Feusz cannot know its unit |

### 5.2 Commands and files

```python
DescribeData('run1/y', label='Sample 1', quantity='Absorbance', unit='a.u.')
GetDataDescription('run1/y')   # {'label': …, 'quantity': …, 'unit': …}
```

Arguments left out stay as they are; `''` clears one.

- **Order:** written after all datasets, beside `TagDatasets()` (§1.2, point 5).
- **`.fszh5`:** as commands in the script part, so that the data layout does not change.
- **`.vsz`:** as a `#feusz:` comment, which Veusz skips. Texts that use the functions of
  §5.3 are written with what they show now, as for variables. `partsForVeusz()` has to
  learn this: it stops at once in a document without variables or functions.
- **The name.** PR #164 calls it `SetDataAttr`. Do not use that. Tried today: the Feusz
  versions already released take any unknown command that starts with `SetData` as one that
  makes the dataset, and then have no dataset of that name. With another name they refuse
  the whole file with a message, which is safer than losing data. Only documents that use the texts
  are concerned; the release notes should say so.

### 5.3 Showing them in plots

Three functions for texts, all following the data:

| Function | Gives |
|---|---|
| `LABEL()` | The label of the data of this widget; `LABEL(run1.y)` of that dataset |
| `UNIT()` | Its unit, likewise |
| `AXISTITLE()` | In an axis or colour bar: quantity and unit, "Absorbance (a.u.)" |

They mix with other text: `%{{ LABEL() }}%, 25 °C`. An empty key text still means no entry
(§1.2, point 3), and no setting changes itself (§1.2, point 2). A plot whose data are exchanged
shows the new label by itself.

**Whose data `LABEL()` means:** xy: y data; polar and ternary points: the second dataset;
histogram, image, contour: their data. A plot drawn from a function has none, and gives an
empty text. Bar charts and box plots have several datasets, so they need the name.

**`AXISTITLE()` with several plots on the axis.** It never picks one silently:

- the same quantity and unit everywhere: once, "Response (%)";
- different quantities, one unit: "Voltage A, Voltage B (mV)";
- different units: each with its own, "Current (mA), Voltage (mV)".

A long list tells the user to fill in the quantity. Plots of functions, and hidden plots,
do not count.

**The style of units** is one setting of the document, as journals differ:
"Time (s)" (default), "Time / s", "Time [s]".

**A dataset is named without quotes**, as in `EQ(fit1.model)`, so that renaming a dataset
also changes the text. Names in quotes are not followed.

**Without Python:** the plain forms (no argument, or one name) are resolved in C++. A
document with static data must still draw without the runtime (principle 2). For this, which
plots are on an axis has to be known in `src/core`; `lookupAxis()` is in `src/render` now.

### 5.4 Alternatives not taken

| Alternative | Why not |
|---|---|
| Empty key text shows the label | Changes every existing document that has a key; no way to leave a plot out |
| The word "Auto" as key text | An old document may say "Auto" and mean it; does not mix with other text |
| A setting "Text from: typed / data" beside each text | Two settings for one text, in every plotter and axis |
| Copy the label into the setting when plotting | Two places again: changing one does not change the other (against D25) |
| A dictionary shown as a table (PR #164) | Makes users invent names for what everybody needs. Can be added below the three fields later |

### 5.5 In the window

- **Data mode:** Label, Quantity and Unit fields for the selected dataset; for several
  datasets, one entry sets the quantity or unit of all.
- **Data pane:** the label and unit in the tip. No new column.
- **Properties:** the menu that inserts values into a text offers "Label of the data" for
  key texts, and "Quantity and unit" for axis titles. The field shows the function, with the
  resulting text below it.
- **New plots made in the window** (Plot…) get `LABEL()` as key text, and new axes
  `AXISTITLE()`, if any of the chosen datasets has a description (question 3). `Add()` in
  scripts stays as in Veusz.

### 5.6 Import

- **HDF5** (netCDF-4 files are HDF5 too): attributes `long_name` → quantity, `units` → unit. **FITS:** `TUNIT`,
  `BUNIT`. **Plugins:** `quantity=`, `unit=` and `label=` for the datasets they give.
- **CSV:** the dialog can say that the rows after the header are the *unit*, the *quantity*
  or a *comment* (this answers #543; such rows can only be ignored now).
- **Headers such as `Time (s)`:** splitting them into quantity and unit is offered as an
  option in the dialog, off by default. The dataset's name stays the whole header, as
  links and other documents use it. `voltage_mV` is not split: `x_max` looks the same.

Risks that remain, to be written in the manual:
- `TickLabels/scale` and changed values do not change the unit. An axis with a scale other
  than 1 and `AXISTITLE()` gets a warning on export.
- A reload keeps what the user wrote, even if the file now has another unit.

## 6. Stages

Each can be released alone.

| Stage | Contents | Size | Answers |
|---|---|---|---|
| 1 | The three texts, the commands, saving, the fields in the Data mode, `LABEL()`, `UNIT()`, the insert menu | Medium | #139, PR #161, #164 |
| 2 | `AXISTITLE()`, the style of units, new plots made in the window | Medium | #397, the display part of #138 |
| 3 | Import: plugins and HDF5 first, then CSV and FITS | Medium | #543 |
| 4, if asked for | Passing on through operations; free attributes for plugins; a label for a folder, for its curves without their own | Small each | #137 |

Tests that matter most: round trips through `.fsz`, `.fszh5` and `.vsz`; the text for Veusz
in place of the functions; redrawing after a change of a label alone; undo; rename;
relative names in data scopes; Veusz' own documents drawn as before.

Stage 1 is useful without the others, and shows whether the function in the text is easy
enough. If it is not, a button can be put in front of it without changing files.

## 7. Questions for the owner

| # | Question | Proposed |
|---|---|---|
| 1 | Build it, with units for display only? | Yes; no conversion or checking of units |
| 2 | Label and quantity as two fields, or one label for both? | Two; with one curve only one has to be filled in |
| 3 | Should new plots made in the window show them by themselves? | Yes, if the data have a description; otherwise as now |
| 4 | Default style of units | "Time (s)" |
| 5 | When? | Stages 1 and 2 together after 0.2.1, as older versions cannot open documents that use it |
