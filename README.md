# Feusz

Feusz is a free, open-source desktop application for creating publication-quality
scientific figures on Windows, macOS and Linux.

Build a figure panel by panel, from the first scatter plot to the final
annotations. Feusz keeps your data, equations, analysis results and page
layout together in one editable document. When new measurements arrive,
you can update the data and repeat a fit without rebuilding the figure.

Feusz is an independent fork of [Veusz](https://veusz.github.io/).

**[Download Feusz](https://github.com/feusz/feusz/releases)** ·
[Documentation](#documentation) ·
[Report an issue](https://github.com/feusz/feusz/issues)

![Two panels comparing observed X-ray spectra and model spectra on a shared wavelength scale](docs/figures/spectrum.png)

*Exported from Feusz. Open **Help → Example documents → spectrum** to explore
the data, axes and annotations behind this figure.*

## What you can do

- **Compose multi-panel figures.** Arrange graphs on a page, link axes across
  panels and edit each curve, legend or label in the object tree.
- **Plot measurements and models.** Combine data points, error bars and
  fitted curves. Explore distributions with histograms and box plots, or
  visualise fields with contours, vector plots and 3D surfaces.
- **Connect analysis to the figure.** Import data from CSV or HDF5, define
  functions and fit them to your measurements. Use fitted parameters and
  their uncertainties directly in labels. Feusz flags results that need
  recalculation when the inputs change.
- **Repeat a workflow.** Try commands in the built-in Python console, save
  them as a script or export a batch of documents from the command line.
- **Prepare figures for publication.** Set the page dimensions, fonts and
  line widths, then export to PDF, SVG, EMF or raster formats including PNG
  and TIFF.

## Get started

1. Choose a package for your system from [GitHub Releases](https://github.com/feusz/feusz/releases).
   The desktop packages include Python and NumPy.
2. Open **Help → Tutorial** for a guided introduction, or start with an
   editable figure under **Help → Example documents**.
3. Save your own copy with **File → Save As** (`.fsz` or `.fszh5`). Use
   **File → Export** to create a figure for your paper.

## Documentation

- [Reference notes — analysis, shortcuts and export options](docs/reference.md)
- [Differences from Veusz and document compatibility](docs/veusz.md)
- [Developer guide — building, testing and packaging](docs/development.md)

## License

Feusz is licensed under the [GNU General Public License, version 3 or later](LICENSE).
See [third-party licenses](THIRD_PARTY_LICENSES.md) for individual components.

## Acknowledgements

Thank you to Jeremy Sanders and the [Veusz](https://veusz.github.io/)
contributors for the original application, its plotting model and the
example documents, including the spectrum shown above.
