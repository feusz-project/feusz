# Feusz future plan

Updated 2026-12-29. Work still to do, roughly in order of priority. What is
done is in `development_log.md`, background in `knowledge.md`, the plan in
`project_plan.md`.

## 0. Version 0.2.1

What the owner asked for on 2026-12-29. The designs are proposals until agreed.

- **About Feusz:** done.
- **Right-click in the Data mode.**
  - The list of datasets has no menu where nothing is selected: New dataset, New
    folder, Import, Paste and Reload there.
  - The table's cells have a menu, but it does not know the dataset clicked on. Add
    what the list has for it: rename, type, unlink or reload, use as, plot, copy its name.
  - The columns' headers only rename, change the type and make new datasets. Add the
    same as for cells, and sort, duplicate, move to a folder and delete.
  - One function makes the entries for a dataset, for the list, cells and headers.
- **Import of Excel files (`.xlsx`),** built in.
  - A tab like that for CSV, with the same rules for headers, types and directions, a
    preview, and a choice of the sheet.
  - `$SHEETNAME` beside `$FILENAME` in prefix, suffix and folder. Several sheets
    can be imported at once, each into its folder.
  - Read by Feusz itself: a ZIP file (`inflate.cpp` is there) of XML
    (`QXmlStreamReader`), without a new library. Limits of size as for other files.
  - The values saved in the file are used; formulas are not calculated. Dates are known
    by the number format of their cells, with both of Excel's calendars (1900, 1904).
  - A new command `ImportFileXLSX`, with links and reloading as for CSV. Veusz does not
    know it: a `.vsz` gets the values.
  - Not: `.xls`, `.ods`, protected files, writing.
- **Repositories.** In this order: PyPI (`pip install feusz`: needs the owner's
  account there with `wheels.yml` as trusted publisher), winget (the installer is what it
  needs), then Linux. For apt, a PPA or a repository of our own is possible; Debian's
  own takes a sponsor and long. Flathub reaches more distributions with one package.
- **The application's icon.** Four ideas were drawn; the owner chooses.
- Faults found in 0.2.0, and the disk image for arm64 if GitHub has a machine.
- Proposed, not decided: one font for the whole document, in the default styles
  (single settings back to default, one undo step); Alt+click and dragging on the eyes.

## 1. Checks on real systems and in the CI

### On real systems

- Use the GUI on macOS and Linux. The CI runs every test there, but
  offscreen only.
- Check the toolbar width at 1093 px (1366×768 at 125% scaling) on the
  packaged Windows release (Qt 6.10): button widths vary by Qt version
  (`knowledge.md` §1.3).
- Print on a real printer, and exercise the Release build in Office:
  PowerPoint's in-place behaviour, which needs a slide view; that a
  refused save leaves the editor modified, that the same edit can be
  retried and that a newer edit remains unsaved. The native test uses a
  stand-in host.
- Verify the installed macOS and Linux packages: that they start, their
  version, and that Python's licence is in them.
- Drag binding targets with a mouse, including Escape and releasing
  outside the list. The offscreen test sends the events itself.
- Cancel an export while the final file is being committed on a slow
  drive. A write already in progress finishes before export stops.

### In the CI

All jobs of `ci.yml` passed on 2026-12-26. Not seen yet:
- macOS on arm64: `ci.yml` uses `macos-26-intel`, as GitHub is short of
  arm64 runners (actions/runner-images#15291). Start the CI by hand to run
  arm64 too: differences in rounding show only there. v0.1.0 has no disk
  image for arm64. From v0.2.0 on a tag tries both kinds of macOS, and a release
  has those that were built; "Release" by hand with the tag and the package adds
  one later. Then mention it in the release's notes. Intel has Qt 6.12,
  as 6.13 is for arm64 only, so no test runs with 6.13 on macOS. Go back to
  `macos-latest` when the shortage is over; GitHub ends macOS on Intel in
  autumn 2027.
- `release.yml` ran for v0.1.0, released on 2026-12-27 for Windows, Linux and
  macOS on Intel. Its packages are still to be tried ("On real systems"). On
  2026-12-28 there were no Intel runners for it either, twice. The way it adds disk
  images to a release (2026-12-29) has not run on GitHub yet.
- The weekly fuzz job. On 2026-12-28 it stopped before fuzzing: h5py had no
  wheel for Python 3.15. It uses 3.14 now; start it by hand to see it through, and
  go to 3.15 once h5py has wheels for it.

## 2. Known differences from Veusz' UI

Those found on 2026-12-14 were decided on 2026-12-27: six are as in Veusz now,
the others are kept on purpose (`knowledge.md` §7).

## 3. Veusz' open issues

`veusz_issues_triage.csv` has the status of each issue (2026-12-23: 63
fixed, 106 resolved, 137 open, 9 open but not verified, 91 not
relevant). Every open issue is listed below.

- **macOS:** #837 (stay open after the last window), #836 (Cmd+W closes
  tool windows), and the unverified #548, #665, #666, #801, #833. Check
  them on a Mac.
- **Need reporters' files or a special setup:** #249, #444, #477.
- **Features, by group.** When choosing, count duplicate requests
  together (for example #403 and #802).

| Group | Open issues |
|---|---|
| Axes and ticks | #128/#495, #350, #544, #561, #686, #791 (probability axis), #352/#549 (polar angle range), #803 |
| Broken axes | #285, #370, #416, #490, #701 |
| Keys | #434, #517, #582 |
| Plot types | #117, #199/#325, #270, #289, #309, #359, #376, #387, #467, #474, #481, #580, #586, #591, #637, #650, #651, #709, #784, #800 |
| Drawing on the page | #45, #81, #106, #183, #337, #448, #500, #576, #624, #698, #726, #805 |
| Text | #66, #175, #222/#792, #273, #460, #506, #716 |
| Data import | #19, #146, #200, #203, #303, #321, #349, #398, #403/#802, #543, #557, #704, #817, #828 |
| Data and analysis | #97, #137, #138, #139, #195, #225, #265, #290, #296, #402, #411, #530, #579, #584, #647, #717, #718, #742/#827 (partly met by folders), #820 |
| Documents and scripting | #85, #167, #169, #193, #343, #346, #384, #392, #397, #515, #588, #668, #678, #776, #777, #778 |
| Export and integration | #274, #287, #560, #612, #631, #681, #825 |
| Plugins | #34, #89, #153, #489, #614, #664, #764 |
| SVG pictures and 3D | #65/#571 (QtSvg), #295, #317, #442 |
| Packaging | #722, #734, #755 (a user's own Python), #831 (signing and notarising) |
| Documentation | #735 |
| Other | #497 (z-order of shared axes), #807 (the fit's X and Y data first among its settings) |

## 4. Stages E–G (from the plan)

In order of priority (2026-12-27). It follows from what Feusz is for
(`project_plan.md` §1): what strengthens a figure as a document that can be
reproduced comes first, and more kinds of analysis are not a goal by
themselves.

### High

- **Documentation:** the manual is on feusz.github.io/feusz, made from `main`
  (without `docs/veusz.md`, as the owner decided). To do: a manual for each release, when they differ much; a front
  page at feusz.github.io itself (a repository of that name). The first
  guide is there (`docs/getting-started.md` with `examples/`, from the tree of
  widgets to a second measurement in the same figure); others can follow it,
  each with its document in `examples/`.
- **`pip install feusz`:** the `feusz` wheel on PyPI. `wheels.yml` makes and
  tests wheels for Windows, Linux (x86_64) and macOS (Intel; arm64 only when
  started by hand); see that the macOS jobs pass on GitHub, as they cannot be
  tried elsewhere. The source package is made and checked there too, and has the text of the
  project's page (`src/pymodule/README.md`). Left: the owner's account on PyPI
  with the workflow as a trusted publisher, then a job that uploads. A plot window with `GetClick()` only if a use for it
  comes up.
- **General release (stage F):** the table of supported systems, and
  `docs/veusz.md` kept up to date.

### Medium

- **Documents in images:** PNG and SVG have it (`svg_embedding.md`). PDF and WebP
  are to be decided.
- **Signing:** Authenticode (the programs and the installer: `SignTool` in
  `packaging/windows/feusz.iss`), Developer ID and notarisation (#831).
  Secrets in GitHub Environments. Sign the macOS bundle from the inside
  out before notarisation, instead of with `codesign --deep`.
- **Performance:**
  - measure startup with unreachable recent files (target in the plan,
    §4.3);
  - screen LOD that keeps extremes;
  - finer redraws only after measurements;
  - long-run tests for memory, caches and threads.

### Low

- **Plugins:** readers and operations are done (`docs/plugins.md`, `knowledge.md`). Commands are left until someone has a use for
  them; functions as results, `DataND` and progress for operations too. Then a
  signed static catalogue in `feusz/plugins`, searchable and installable from
  the application, which needs users first.
- **Linux packages:** Flatpak, and an APT repository or PPA.
- **Later scientific features**, when asked for: wind roses, streamlines,
  probability axes, importing matplotlib figures, true
  level-by-level adaptive refinement (with a point budget) for implicit
  functions (current `quadtree` mode refines all sign-change cells in
  one flat pass), matplotlib-style norms (symlog, centred, boundaries)
  and shared named colour scales.
- **Data formats:** Parquet and SQLite, after demand is checked.
- **Icons:** new application, splash and menu icons. The application icon
  is provisional.
- **Veusz' slow start (D15):** find the cause on three systems and
  write a workaround for Veusz users.

## 5. The window and the analysis

- **Daily use.** The window as arranged on 2026-12-26 was changed once after a
  first trial. To watch for: results added to the wrong graph, and commands
  looked for in vain.
- **Settings and Formatting on the right**, where names and values have more
  room: the docks can be dragged there now. Decide after using it so.
- **A pane for scripts** beside the console, on hold. Make it if "Run Python
  File" is used daily and going to and fro with an editor outside is a burden:
  a plain `.py` with `# %%` between its parts, which runs what is selected, a
  part or all. No numbers of runs and no saved outputs.
- **Errors** are carried to first order, and only through arithmetic, functions
  of single values, indexing and functions of the document. Datasets that
  come from one another (a dataset and its square, saved as datasets) still
  count as independent, as do errors given by an expression of their own.
- **Operations shown as commands:** more than 10,000 values that are not from a
  file, and edits of data that stay linked, are comments (`knowledge.md` §3.1).
  Large data could be written to a file beside the script.
- **Curves:** baselines other than a constant or a line, for the integral and
  under fitted peaks. Fitted peaks of other shapes (a true Voigt, one with
  unequal sides) or of several shapes at once: with "Fit" and a function of
  one's own until then.
- **Functions** of three running variables, and 3D implicit functions.
- **Translation** comes last of all (owner's decision, 2026-12-26). In Japanese
  the main window, panes, Data mode and console are translated; most names of
  settings, the dialogs, the tutorial and the texts added since are not. Other
  languages have what Veusz had. The names and settings of operations come
  from their definitions in the core and cannot be translated yet.

### UI improvements for daily use

- **The eyes of the widget tree:** Alt+click to show one widget alone; dragging
  along the eyes to switch many.
- **A one-peak-per-row table for `Fit peaks`** may read better than one row
  for each parameter.
- **Gradients in `FillSet`** (bars and contours) need Veusz' 3/10-item format
  extended: a separate decision.
- **Texts not translated into Japanese:** about 1300, most of them older:
  the settings' names and descriptions, the Colors mode, and dialogs such as
  Preferences, Import and Export. The other languages lack the new texts of the
  window too.

## 6. Doubts without a case

Behaviour that is the same in Veusz 4.2.1 and looks wrong in the source. Find a
case that shows a fault before changing it (D23).

| Behaviour | Where (Feusz / Veusz) | Suggestion |
|---|---|---|
| Broken axes: `bisect_left - 1`, positions from all breaks, the added start step | `axis.cpp` / `axisbroken.py` | No visible fault found: in an xy plot, markers at the axis minimum and at a part's start were drawn. Find a failing case first |

## 7. Revisit only if circumstances change

- **Untrusted Python in a separate process.** Accepted risk for now (see
  `knowledge.md`). Revisit if documents from untrusted sources become
  common.
- **Raster limits per export.** The 512 MiB limit is per image, not per
  export.
- **HDF5 saves** can need two new copies of the file on disk.
- **Out of memory in the GUI.** Only the Python module is tested.
- **EMF with translucency** turns the whole page into a 300 dpi bitmap.
  Compositing only the translucent items would keep the rest vector.
- **OLE clipboard:** Word and PowerPoint could not be made to paste an
  editable object by default and also offer PNG and SVG. Re-test if a
  new Office version changes its choice of formats.
