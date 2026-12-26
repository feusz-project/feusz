# Feusz future plan

Updated 2026-12-26. Work still to do, roughly in order of priority. What is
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
  arm64 too, and have it pass before a release: one of the disk images is
  for arm64, and differences in rounding show only there. Intel has Qt 6.12,
  as 6.13 is for arm64 only, so no test runs with 6.13 on macOS. Go back to
  `macos-latest` when the shortage is over; GitHub ends macOS on Intel in
  autumn 2027.
- `release.yml` since its changes of 2026-12-24: the AppImage tools by
  checksum, the comparison of versions, TIFF and WebP in the packages, the
  disk image for Intel, and the oldest macOS taken from Qt.
- The weekly fuzz job on its schedule.

## 2. Known differences from Veusz' UI

From the side-by-side check on 2026-12-14. Some may be intended; decide
each one (fix, or record as a deliberate difference).

| # | Where | Difference |
|---|---|---|
| 1 | Properties | A blank strip on the left for grouped settings' arrows. Veusz shows a "+" in the label |
| 2 | Data pane | Type is always "numeric". Veusz shows "1D", "2D", "Expression" and so on |
| 3 | Status bar | No "Opened <file>" message |
| 4 | Preferences | No "Override system locale" option; another tab order; no Plugins tab |
| 5 | Default styles | Formatting in one list, not in tabs |
| 6 | Dialogs | Open at the size of their contents, often smaller than Veusz' (Reload, Custom definitions) |
| 7 | Export | File names with "/" on Windows |
| 8 | Filter | Narrow name column; the boxes are in the name column, not in a Select column |
| 9 | File menu | Export before Print |
| 10 | Shortcuts | Redo Ctrl+Y (Veusz Ctrl+Shift+Z); Copy as Image Ctrl+Shift+C (Ctrl+Alt+C); Rename F2 (none) |
| 11 | Help | Example documents disabled in development builds; Python Diagnostics is Feusz' own |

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

### Next-stage UI defects (review of `6018dc7`)

1. **Fill Type switching with expressions and bindings.** In
   `setFillKind()`, switching Type silently deletes an `= expression` on
   `hide` (when currently true), `style` or `gradient`, and a bound
   setting is rewritten back with no explanation. Leave expression/bound
   `hide` untouched with a notice ("hidden by expression"), and disable
   Type with a reason when `style` or `gradient` is driven by an
   expression or binding.
2. **`calculateAll()` cancellation, double execution and dependencies.**
   Clicking Cancel in `calculate()` is treated as failure, continues to
   remaining operations, and re-runs `failed.first()` a second time just
   to display the error; operations depending on a failed one still run
   on stale inputs, and failure is reported only in the status bar for
   8 s. Have `calculate()` return succeeded / failed / cancelled plus the
   reason, stop on cancel, and skip dependents of failed operations.
3. **Remaining `dataScope` edge cases.** `fitSettings()` silently falls
   back to top-level `x`/`y` when it cannot convert the selected `xy`'s
   expression (should keep the selection and explain why instead).
   `drawPreview()` fails or draws other data if the document root `/` has
   a `dataScope` *(from code)* (clear root `dataScope` on the preview
   snapshot). `plotFunction()`, `showEquation()`, `showValue()`,
   `showSummary()` and `Add peaks` can be shadowed by a same-named part
   inside a non-empty scope.
4. **Bound settings hidden by dynamic switches.** `hiddenByFillKind()` and
   `hiddenBySwitch()` keep settings with an `= expression` visible, but do
   not check `bindingOf()`, hiding bound settings and making them hard to
   unbind.
5. **No mode-bar indicator for evaluation errors.** Only manual
   out-of-date operations and Console errors show badges on the left bar;
   errors (`!ok`) in Variables, Functions or automatic Analysis operations
   are invisible until that mode is opened. Add an error badge/count.
6. **Command search (`Ctrl+Shift+P`) gaps.** New Analysis operations
   (`Fit peaks`, `Statistics`, `Smooth`, `Derivative`, `Integral`,
   `Peaks`), New Variable, New Function and Data Find are not in `menuBar()`
   and therefore missing from `CommandSearch`. Actions belonging to
   another mode report a misleading `"not possible with what is chosen now"`.
   Add a "New" submenu under Analysis (and include mode-switch hints).
7. **Console running on close, cross-window blocking and detach.**
   Closing an unmodified document stops running Python without asking;
   closing a modified one asks to save without noting that Python is
   running (risking saving mid-run state). `~Console()` waits up to 2 s on
   the UI thread; long C calls (`time.sleep(60)`) block consoles in other
   windows (`"still running"`), and GIL-holding C calls can stall
   `stop()`. Dragging a detached console back in and floating it again is
   unverified (likely reverts to a standard always-on-top Qt floating dock).
8. **Dark mode contrast and focus issues** *(enabled button, borders and
   title bar seen on `out/feusz-ui`; the rest from code; ratios
   calculated)*:
   - Disabled `Calculate` / `Plot the chosen…` use `palette(mid)` (~1.5:1
     contrast — nearly invisible); use the disabled text colour instead.
   - `ClickModes` and `TargetButton` borders are ~1.5:1.
   - Enabled `Calculate` in Breeze Dark draws white text on light cyan
     (~2.4:1); pick black or white by contrast ratio rather than a
     `lightnessF() > 0.6` threshold.
   - In `ClickModes`, `:checked` overrides `:focus`, hiding the focus ring
     on the selected tool.
   - Breeze Dark leaves the Windows title bar light (unlike System Dark).
9. **Windows 11 `SetHide` checkbox check** *(unverified on desktop)*.
   The `QCheckBox` palette fix (`propertyeditor.cpp:1052`) covers
   `Bool`/`BoolSwitch` only, not `SetHide` inside `FillSet`/`LineSet` rows.
10. **Small omissions.** `PlotDataDialog` still labels the target `"Into"`
    instead of `"Add to:"`. `resetLayout()` does not reset `m_dataShown`
    or `PartsPane` splitter widths, and has only been tested from Plot
    mode.

### UI improvements for daily use

- **Per-button label priority in `fitBar()`.** On `out/feusz-ui` (Qt 6.9.1)
  at 1200 px and 1093 px, nothing overflows into `»`, but Plot and Analysis
  drop all labels but those of the click tools (`Icons`) despite 116–383 px
  of spare room. Assign per-button priorities so the main labels stay
  visible as space allows *(calculated from the measured widths: at 1200 px,
  Page/Graph/Axis/XY/Plot in Plot and Calculate/Add curve/peaks/results/Fit/
  Statistics/Curve in Analysis; at 1093 px, Graph/Axis/Plot and
  Calculate/Add curve/peaks/results)* and add a 1093 px regression test. If
  packaged Qt 6.10 ever overflows at 1093 px, `Back`/`Forward` (~68 px) are
  the first candidates to move off the bar.
- **`Fit peaks` parameter table (`AnalysisParams`).** At 1200 px the
  `Result` column clips values (`"20.016 ±…"`), and 15–20 rows create
  nested scrolling inside the middle scroll area. Size `Fixed` to its
  contents, widen `Result`, expand rows when height allows, and consider a
  one-peak-per-row table later.
- **`FillPopup` (`FillSet` in bars and contours).** Align the popup with
  Color / Pattern grouping and allow alpha-channel selection. Adding
  gradients to `FillSet` requires extending Veusz' 3/10-item format and
  needs a separate decision.
- **Badges, previews and heavy auto-operations.** Use red for the Console
  error badge to distinguish it from amber out-of-date; style the
  `Preview`/`Page` switch like `ClickModes`; follow `uiColor("page")` for
  preview backgrounds and move heavy function/analysis preview renders off
  the UI thread; guard against UI stalls when setting heavy `Fit peaks` to
  auto-calculate.
- **Accessibility and visual polish.** Add an accessible name to the
  Console `⋯` button; check `Console` `Told` contrast in light mode
  (~4:1) and re-theme existing console output on scheme change; give
  feedback on pressing Enter on disabled `CommandSearch` items (and check
  screen-reader announcements while focus stays in the input); unify the
  remaining `kde-*`/`veusz-*` menu icons with `feusz-*` (low priority).
- **Toolbar translations.** Untranslated Japanese labels such as `Add to:`,
  `Statistics`, `Curve`, `More`, `Calculate all`, `Add peaks` and
  `Read points` wait for the translation pass (translation comes last).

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
