# Feusz future plan

Updated 2026-12-27. Work still to do, roughly in order of priority. What is
done is in `development_log.md`, background in `knowledge.md`, the plan in
`project_plan.md`.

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
  image for arm64. Once runners are free: CI by hand
  on `main`, then "Release" by hand with the tag of the release and "macOS
  arm64", which adds the image to it; then mention it in the release's notes. Intel has Qt 6.12,
  as 6.13 is for arm64 only, so no test runs with 6.13 on macOS. Go back to
  `macos-latest` when the shortage is over; GitHub ends macOS on Intel in
  autumn 2027.
- `release.yml` ran for v0.1.0, released on 2026-12-27 for Windows, Linux and
  macOS on Intel. Its packages are still to be tried ("On real systems").
- The weekly fuzz job on its schedule.

## 2. Known differences from Veusz' UI

From the side-by-side check on 2026-12-14, looked at again on 2026-12-27 in the
code and on the screen (Windows, 100 %). The last column is a proposal: the owner
has not decided yet. What stays goes to `knowledge.md`, for the migration guide.

| # | Where | Now | Proposal |
|---|---|---|---|
| 1 | Properties | The blank strip at the left is there only if a row opens, and is 12 px wide. Veusz has a "+" in the label | Keep |
| 2 | Data pane | The columns are Dims and Type, and Type is "numeric" also for expressions. Veusz' Type says "1D", "2D", "Expression", "Filtered"… The dataset editor and the groups by type use Veusz' names already | **Fix:** Veusz' names in Type. Dims can then go |
| 3 | Status bar | Nothing is said when a document is opened. Veusz: "Opened <file>" | **Fix** |
| 4 | Preferences | No "Override system locale", no Plugins tab; Colors is second, not fourth | Keep; Plugins comes with loading plugins from files (§4). Look at the locale when numbers in the UI follow it |
| 5 | Default styles | Formatting in one list. Veusz has tabs, as has Feusz' own Formatting pane | **Fix:** the tabs of the Formatting pane |
| 6 | Dialogs | Smaller than Veusz': Reload 301×296 (587×381), Export 363×368 (540×680), Filter 340×502 (468×528), Custom definitions 600×400 (621×644), Preferences 472×424 (763×389) | **Fix** Export and Filter, which cut off the path and the last column, and Reload, whose list of files needs width. Keep the others |
| 7 | Export | File names with "/" on Windows | **Fix:** `\`, as elsewhere in Feusz |
| 8 | Filter | The boxes are at the names, not in a column Select. The names' column fits them now | Keep; the width comes with 6 |
| 9 | File menu | Export before Print | Keep: export is used more |
| 10 | Shortcuts | Redo is Ctrl+Y only (Veusz: Ctrl+Shift+Z). Copy as Image is Ctrl+Shift+C (Ctrl+Alt+C). Rename has F2 (none) | **Fix** Redo: both. Keep the others; Ctrl+Alt is AltGr on many keyboards |
| 11 | Help | Example documents are in the packages, not in development builds. Python Diagnostics is Feusz' own | Keep |

The groups of the Insert menu are Feusz' own (`knowledge.md` §3.1).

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

- **Signing:** Authenticode, Developer ID and notarisation (#831).
  Secrets in GitHub Environments. Sign the macOS bundle from the inside
  out before notarisation, instead of with `codesign --deep`.
- **Publishing:** wheels for Linux (`auditwheel`) and macOS (`delocate`);
  the `feusz` wheel on PyPI, tested beside PyQt and PySide and without a
  Qt development setup. Linux: Flatpak, and an APT repository or PPA.
- **Release for migration (stage F):** a migration guide, the table of
  supported systems, the known differences from Veusz, distribution
  channels.
- **Documentation:** a Sphinx manual with the API generated, and English
  getting-started material with editable samples. Web site at
  feusz.github.io.
- **Plugins:** a signed static catalogue in `feusz/plugins`, searchable
  and installable from the application. Python plugins first.
- **Icons:** new application, splash and menu icons (low priority). The
  application icon is provisional.
- **Documents in images:** decide SVG, PDF and WebP one by one. Check
  where metadata is lost (image optimisers, pasting into Office).
- **Performance:**
  - measure startup with unreachable recent files (target in the plan,
    §4.3);
  - screen LOD that keeps extremes;
  - finer redraws only after measurements;
  - long-run tests for memory, caches and threads.
- **Veusz' slow start (D15):** find the cause on three systems and
  write a workaround for Veusz users.
- **Later scientific features:** wind roses, streamlines, probability
  axes, importing matplotlib figures, true
  level-by-level adaptive refinement (with a point budget) for implicit
  functions (current `quadtree` mode refines all sign-change cells in
  one flat pass), matplotlib-style norms (symlog, centred, boundaries)
  and shared named colour scales.
- **Data formats:** Parquet, Excel and SQLite, after demand is checked.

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
- **Operations shown as commands:** customs, imports, tags removed, data of
  more than 100 values and going back to a default are comments.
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
  the settings' names and descriptions, and dialogs such as Preferences,
  Import, Export and Palettes. The other languages lack the new texts of the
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
