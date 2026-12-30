# Release notes for 0.3.0 (draft)

To put above the list of changes that GitHub makes for the draft of the release.

---

**Documents saved by earlier versions of Feusz do not open in 0.3.0.** Keep the version you have if
you still need them. To take a document over, save it as `.vsz` in that version and open the `.vsz`
in 0.3.0; what only Feusz has, such as bindings and fits in Analysis, may be lost. Veusz documents
(`.vsz`, `.vszh5`) open as before.
Until version 1.0 the format may change again.

## Data in folders

- Data, values, functions and analyses are in one tree of folders, such as a folder for each
  measurement. Names are read in their folder: `y/y0` in `run1` means its own `y0`.
- The new **Data** mode (Alt+2) shows the tree, and compares the values of several folders in a table.
  The spreadsheet is the mode **Sheets** now.
- **Do this in other folders…** repeats an analysis in every folder whose name fits a pattern, also in
  those you add later. **Collect into columns** makes a column of the results, to plot against a
  condition.
- Put a folder on a graph like one that is plotted, beside it or in its place.
- Start values and limits of a fit can be expressions of what is in the folder, such as `max(y)`.

## Quantities and units

- Columns and values have a quantity and a unit, read from CSV, Excel, HDF5, netCDF and FITS files if
  you want. Axes can take their titles from the data.

## Files

- Documents (`.fsz`) are read and not run, and can be used from Python as nested dicts.
- Data linked to a file are only in that file, and are read when you open the document. If one is
  missing, Feusz says so and draws nothing in its place. **File > Save a copy with its data…** makes a
  document that needs no other file.
- Feusz does not save documents for Veusz (`.vsz`) any more. Default styles are saved as `.fsz` files.
- Documents are trusted by default, so their Python runs when you open them. Choose this in
  Preferences > Security.

## Also new

- Import of Excel workbooks (`.xlsx`, `.xlsm`).
- **Edit > Font of the document…** changes the font of all texts at once.
- Keys, and sectors with a lowest and highest angle, in polar graphs; a choice of the anchor of rotated
  tick labels; better ticks of broken axes; dotted fills drawn as dots.
- Example plugins for EC-Lab, Ocean Optics, Tektronix, Touchstone, VASP, JSON and SQLite files, tested
  with made-up files only.
- A new icon.
