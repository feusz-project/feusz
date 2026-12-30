# Release notes for 0.3.0 (draft)

What is new since 0.2.0. To put above the list of changes that GitHub makes for the draft of the
release.

---

Data can now be kept in folders, one for each measurement, and an analysis made once is repeated in all
of them.

## Before you update

- **0.2.0 cannot open documents that 0.3.0 has saved.** 0.3.0 opens those of 0.2.0 and saves them in a
  new form. Keep copies of important ones. Until version 1.0 the format may change again.
- **Feusz no longer saves for Veusz** (`.vsz`, `.vszh5`, `.vst`). It opens these files as before.
- **Linked data are only in their files.** The document does not keep their values too, so keep the
  files with it, or use **File > Save a copy with its data…**. If a file is missing, Feusz says so and
  draws nothing in its place.
- **Documents are trusted by default**, so their Python runs when you open them. To trust only folders
  you choose, change this in Preferences > Security.

## Downloads

- **Windows:** `feusz-0.3.0-windows-x64-setup.exe` installs over 0.2.0.
  `feusz-0.3.0-windows-x64.zip` runs without installing.
- **Linux:** `feusz-0.3.0-linux-x86_64.AppImage`
- **macOS:** `feusz-0.3.0-macos-arm64.dmg` for Apple silicon, `feusz-0.3.0-macos-x86_64.dmg` for Intel.
  <!-- Delete what is not among the files below, and say that it will be added. -->

## New

- **Data mode** (Alt+2): datasets, values, functions and analyses in one tree of folders, and a table
  that compares the values of several folders. Names are read in their own folder. The spreadsheet is
  now the mode **Sheets** (Alt+3).
- **The same analysis in every folder:** **Do this in other folders…** repeats it in each folder whose
  name fits a pattern, also in those you add later. **Collect into columns** makes columns of the
  results, to plot them against a condition.
- **Fits** can start from expressions of what is in the folder, such as `max(y)`. Limits too.
- **A folder on a graph:** add it beside what is plotted, or show it instead.
- **Quantities and units** of columns and values, read from CSV, Excel, HDF5, netCDF and FITS files.
  Axes can take their titles from them.
- **Excel workbooks** (`.xlsx`, `.xlsm`) can be imported.
- **Edit > Font of the document…** changes the font of all texts at once.
- **Polar graphs** can have a key, and show a sector between two angles.
- **Rotated tick labels** can have their end at the tick.
- **Right-click** a dataset anywhere in the spreadsheet for what can be done with it, such as showing
  its file in the file manager.
- **Python:** documents are nested dicts, `doc.data` and `doc.figure`.
- **Example plugins** for EC-Lab, Ocean Optics, Tektronix, Touchstone, VASP, JSON and SQLite files.
  They were tested with made-up files only.
- Three more figures in the gallery, made from data in folders, and a new icon.

## Fixed

- The "N% dense" fills were drawn solid. They are dots now.
- Values with an error of 0 were left out of weighted moving averages.
- Short parts of broken axes had too many ticks.
- Ctrl+W closes the dialog in front, not the window behind it.

## For scripts and plugins

- Default styles are saved as `.fsz` files.
- `Save()` has no mode `'vsz'` any more.
- `MoveData()` and `RemoveData()` take the place of `RenameFolder()`, `MoveDatasets()` and
  `DeleteFolder()`.

## Good to know

- Feusz 0.x is a preview.
- The packages are not signed, so Windows SmartScreen and macOS Gatekeeper warn on the first start.
