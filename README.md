# Feusz

Feusz is a free, open-source scientific figure editor for Windows, macOS and Linux.

Design publication-quality figures with your data, equations, analysis results
and page layout in one editable document. Arrange panels visually, connect
labels to fitted values and use Python to repeat the same analysis and figure
design across experiments.

Feusz is an independent fork of [Veusz](https://veusz.github.io/).

**[Download Feusz](https://github.com/feusz-project/feusz/releases)** ·
[Gallery](https://feusz-project.github.io/feusz/gallery.html) · [Get started](#get-started) · [Documentation](#documentation) ·
[Report an issue](https://github.com/feusz-project/feusz/issues)

## Gallery

<table>
  <tr>
    <td width="33%"><a href="examples/gallery/30_exoplanet_transit.fsz"><img src="examples/gallery/30_exoplanet_transit.png" alt="A planet crosses its star"></a><br><b>A planet crosses its star</b><br>Stacked panels, a model and its residuals</td>
    <td width="33%"><a href="examples/gallery/36_xps_peak_fit.fsz"><img src="examples/gallery/36_xps_peak_fit.png" alt="Chemical bonds at a surface"></a><br><b>Chemical bonds at a surface</b><br>Three peaks fitted, with their areas in the labels</td>
    <td width="33%"><a href="examples/gallery/50_morphometrics_raincloud.fsz"><img src="examples/gallery/50_morphometrics_raincloud.png" alt="Three populations of a bird"></a><br><b>Three populations of a bird</b><br>Distributions, box plots and every measurement</td>
  </tr>
  <tr>
    <td width="33%"><a href="examples/gallery/38_ashby_chart.fsz"><img src="examples/gallery/38_ashby_chart.png" alt="Choosing a material"></a><br><b>Choosing a material</b><br>Labelled points and regions on logarithmic axes</td>
    <td width="33%"><a href="examples/gallery/40_cylinder_flow.fsz"><img src="examples/gallery/40_cylinder_flow.png" alt="Flow past a cylinder"></a><br><b>Flow past a cylinder</b><br>An image, contours and arrows in one graph</td>
    <td width="33%"><a href="examples/gallery/19_antenna_radiation_polar.fsz"><img src="examples/gallery/19_antenna_radiation_polar.png" alt="An antenna and its beams"></a><br><b>An antenna and its beams</b><br>A polar graph, with measured points</td>
  </tr>
  <tr>
    <td width="33%"><a href="examples/gallery/22_higgs_potential_3d.fsz"><img src="examples/gallery/22_higgs_potential_3d.png" alt="A potential in 3D"></a><br><b>A potential in 3D</b><br>A surface and a curve on it</td>
    <td width="33%"><a href="examples/gallery/08_hr_diagram_pointcolors.fsz"><img src="examples/gallery/08_hr_diagram_pointcolors.png" alt="The stars around the Sun"></a><br><b>The stars around the Sun</b><br>Points coloured by temperature, on a dark page</td>
    <td width="33%"><a href="examples/gallery/27_epidemic_seir_dashboard.fsz"><img src="examples/gallery/27_epidemic_seir_dashboard.png" alt="An epidemic at a glance"></a><br><b>An epidemic at a glance</b><br>Four panels on one page</td>
  </tr>
</table>

These figures are made with Feusz. The
[gallery on the web](https://feusz-project.github.io/feusz/gallery.html) shows all of
them, and [examples/gallery](examples/gallery) has their documents and data, to
open, change and use for figures of your own. The data are simulated or
illustrative.

## How Feusz works

### Design the whole figure

You can start with the space your journal allows, even before you have all
your data. Set the page dimensions, arrange graphs in a grid and link axes
across panels. For example, place a measured signal and its fitted curve
above a smaller panel showing the residuals on the same time scale.

### Build with editable objects

The **Editing** tree shows how the parts of a figure fit together. Each
graph has its own axes, plots and annotations. Select any of them to change
its properties, or hide a curve temporarily to inspect the data beneath it.

```text
Document
└── Page
    └── Grid
        ├── Graph (a) — Signal
        │   ├── Axes — time and intensity
        │   ├── XY plot — measurements with error bars
        │   ├── Function — fitted decay curve
        │   └── Label — decay time and uncertainty
        └── Graph (b) — Residuals
            ├── Axes — time and residual
            └── XY plot — measured minus fitted intensity
```

### Define what depends on what

A label can refer to a fitted parameter, just as a curve can refer to a
function or an axis limit to a variable. Feusz saves these relationships
with the figure.

```mermaid
flowchart LR
    data["Measurements"] --> fit["Fit"]
    model["Decay model"] --> fit
    fit --> curve["Fitted curve"]
    fit --> label["Decay time ± uncertainty"]
    data --> residuals["Residuals"]
    curve --> residuals
```

When you replace the measurements, Feusz flags the old fit as out of date.
Run the fit again and the linked curve and label update together. You can
keep the panel layout and formatting for the next experiment.

### Switch between visual editing and Python

The graphical editor and Python commands work on the same document. You
can lay out a figure with the mouse, run a script to replace the data and
repeat the fit, then adjust a label in the editor before exporting.

```mermaid
flowchart LR
    gui["Graphical editor"] <--> doc["Editable Feusz document"]
    python["Python console or script"] <--> doc
    doc <--> exportFig["Raster or vector image"]
```

You can reopen a figure in Feusz for editing when it includes the original
document. Two options currently support this workflow.

- **PNG or SVG with an embedded document.** Enable **Embed the document** when
  exporting a PNG or SVG. Anyone can view the image, and you can reopen it in
  Feusz to edit the figure using the document script stored inside.
- **Microsoft Word and PowerPoint on Windows.** With
  [OLE integration](docs/development.md#ole-plots-windows-prototype)
  enabled, paste a figure as an embedded Feusz Plot object. Double-click
  it to edit in Feusz, then save to update the figure in your document
  or slides.

## Features

| Task | What you can do |
| --- | --- |
| **Plot in 2D and 3D** | Combine scatter plots, lines and error bars. Draw implicit curves, contours, vector fields and 3D surfaces. |
| **Prepare data** | Import CSV, Excel and HDF5 files, edit values in a spreadsheet, filter observations and derive datasets with expressions. |
| **Define variables and functions** | Reuse constants, uncertainties and parameterised functions across plots, calculations and labels. |
| **Analyse measurements** | Fit models, calculate summary statistics, build histograms, smooth signals and find peaks. |
| **Publish and automate** | Set fonts and line widths, export to PDF, SVG, EMF, PNG or TIFF, and batch-export documents from the command line. |

## Get started

1. [Download the desktop package](https://github.com/feusz-project/feusz/releases)
   for your system. Python and NumPy are included. On Windows, use the
   installer (`windows-x64-setup.exe`); the zip runs without installing.
2. Follow [Getting started](docs/getting-started.md) to make a figure with a
   fit and its residuals, then put a second measurement into it. Or choose
   **Help → Tutorial** for a guided introduction inside Feusz, or open an
   editable figure from **Help → Example documents**.
3. Select a plot in the **Editing** tree and change its line colour. Switch
   to **Data** to inspect the values behind the plot.
4. Use **File → Save As** to keep an editable copy (`.fsz` or `.fszh5`).
   Choose **File → Export** to create a figure for your paper.

To make and export figures from your own Python, without the window:

```sh
python -m pip install feusz
```

It needs Python 3.12 or newer: see
[Commands and the Python package](docs/python.md). The application is not in it.

## Documentation

Read the [manual on the web](https://feusz-project.github.io/feusz/):

- [Gallery — example figures with their documents and data](https://feusz-project.github.io/feusz/gallery.html)
- [Getting started — a decay, its fit and the residuals](https://feusz-project.github.io/feusz/getting-started.html)
- [Reference notes — analysis, shortcuts and export options](https://feusz-project.github.io/feusz/reference.html)
- [Differences from Veusz and document compatibility](docs/veusz.md)
- [Developer guide — building, testing and packaging](https://feusz-project.github.io/feusz/development.html)

## License

Feusz is licensed under the [GNU General Public License, version 3 or later](LICENSE).
See [third-party licenses](THIRD_PARTY_LICENSES.md) for individual components.

## Acknowledgements

Thank you to Jeremy Sanders and the [Veusz](https://veusz.github.io/)
contributors for the original application.
