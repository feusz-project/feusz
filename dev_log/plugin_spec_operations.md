# Operation and command plugins

Written by Opus on 2026-12-28, after import plugins (`plugin_spec.md`) were built.
**Agreed by the owner on 2026-12-28, as proposed. Steps 1 to 4 are built.** The file, its block,
settings, loading, trust and the Plugins tab are those of import plugins and are not
repeated here. Where this differs from the three proposals, this page counts.

## Are they needed?

| | Without it | What a plugin adds | |
|---|---|---|---|
| **Operation** | A function from Python with a custom import, in an expression | Several results at once, also variables and functions; settings with controls; the figure opens without the Python code | Worth doing |
| **Command** | A script in the console, or with `import feusz` | A menu entry and a dialog | Small. After operations, when someone has a use for it |

The last point of the first row is the reason. An expression that uses somebody's
module has no values on another computer.

## An operation

```python
@fp.operation("Baseline (straight line)",
              outputs=["corrected", "baseline", fp.VariableOut("area")])
def baseline(
    x: fp.Data("Positions"),
    y: fp.Data("Signal"),
    left: fp.Number("From") = 0,
    right: fp.Number("To") = 1,
):
    """Subtracts the line through the signal at two positions."""
    ends = np.interp([left, right], x.data, y.data)
    line = ends[0] + (x.data - left) * (ends[1] - ends[0]) / (right - left)
    return {
        "corrected": fp.Dataset(y.data - line, serr=y.serr),
        "baseline": line,
        "area": fp.Value(np.trapezoid(y.data - line, x.data)),
    }
```

- The document has `AddOperation('b1', 'someone.spectra:baseline', {…})`, and the
  results are `b1/corrected`, `b1/baseline` and `b1.area`, as for Feusz' own
  operations. It is listed in the Analysis mode under New.
- **New settings:** `Data` (a dataset or an expression; `data`, `serr`, `perr`,
  `nerr`), `Data2D`, `TextData`. `optional=True` allows none. The arrays are copies
  that cannot be written to. All settings of readers are there too.
- **Results** are those of readers. Outputs are declared, as the document needs their
  names and kinds without calculating: a name is a dataset of numbers, others are
  `Data2DOut`, `TextOut`, `DateOut`, `VariableOut`. A function of the settings can give the list
  if it depends on them. Giving another name, or not all of them, is an error.
- **Later:** functions as results (fitted curves), `DataND`, progress.
- **Only the inputs count.** The function gets no document, no file and no path.

## The document

Decided for import plugins, and the same here: **values are always saved**, and
**nothing runs for an untrusted document**. So the results of an operation of a
plugin are saved also when it is automatic, with digests of what they were calculated
from, as those of manual ones are now. The names and kinds of the outputs are saved
too: without the plugin nothing else tells them.

| | Nothing changed since | An input or a setting changed |
|---|---|---|
| Plugin there, document trusted | The saved results, without calculating | Calculated again |
| Another version or content of the plugin | The saved results; told that Run calculates with the new one | Calculated with the new one, and told |
| Plugin missing, off, failing, or document not trusted | The saved results | **An error at what uses them**, not old numbers. A manual one keeps them and is marked out of date, as now |

- Opening a figure therefore never changes its numbers, and needs no Python.
- `strict=True` in exporting fails for results that could not be calculated again
  although something changed.
- `saved` also has `version` and `sha256`. `UsePlugin`, proposed before, is not
  needed (as for imports).
- For Veusz the results are written as values, as for Feusz' own operations.

## In the window

- The function runs on a thread, with Cancel, as readers do. While it runs, its
  results have no values, and what uses them says that it is being calculated.
- An automatic operation runs a moment after a change. If it takes more than 2
  seconds, it waits for Run, and says so. This is the rule of the import dialog.
- An export waits for what is being calculated: its copy of the document calculates
  it.
- In the console of the window, results may not be there right after a change:
  `RunOperation('b1')` calculates at once.

This is the hard part: Feusz' own operations are calculated at the moment their
values are asked for, also while drawing. A plugin may take minutes there.

## A command

`@fp.command("Title")`, with a `doc` that has the commands of the console and nothing
else, and settings as above. One undo step; all is undone after an error. The document
does not mention it.

## Steps

1. **Saved results without the kind** (done, 2026-12-28). A manual operation of a kind
   that was not there kept its command, but its results could not be used. Names and
   kinds of the outputs are saved, and the table above holds.
2. **`fp.operation`**, for scripts, the command line and documents (done,
   2026-12-28). *Accepted when* a figure opens and exports the same without the plugin, and a changed input there
   gives an error.
3. **The Analysis mode**: New, the settings, running in the background, Stop (done,
   2026-12-28).
4. **The manual**, with an example a test runs (done, 2026-12-28:
   `examples/plugins/baseline`).
5. **Commands**, if wanted.

## Decided by the owner

| # | Question | Decided | The other way |
|---|---|---|---|
| 1 | An input changed and the plugin is not there | An error where the results are used | Old results with a warning: the figure stays whole, but may be wrong without anyone noticing |
| 2 | Opening with another version of the plugin | The saved results, and it is told | Calculate again, as linked files are read again: always up to date, but an old figure changes by itself |
| 3 | Commands | Not now | With operations |
