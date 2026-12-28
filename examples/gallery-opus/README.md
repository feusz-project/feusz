# Gallery

34 figures from different sciences that show what Feusz can do. Each has a
document (`.fsz`, open it in Feusz), its data (`.csv` or `.dat`, linked, so
that the figure follows a changed file) and the picture made from it
(`.png`).

**The data are simulated, or typical or invented values.** They show how such
data look, and are not results to cite.

## Space and particles

| Figure | Field | Shows |
| --- | --- | --- |
| [star-cluster-hr-diagram](star-cluster-hr-diagram.png) | Astronomy | Points colored by a dataset, reversed log axis, second axis, functions with parameters |
| [exoplanet-transit](exoplanet-transit.png) | Astronomy | Stacked graphs, residuals, results in a label, key |
| [galaxy-rotation-curve](galaxy-rotation-curve.png) | Astrophysics | Functions that use other functions, gradient fill, error bars |
| [supernova-hubble-diagram](supernova-hubble-diagram.png) | Cosmology | Data in folders, log axis, several models, shared x axis |
| [four-lepton-resonance](four-lepton-resonance.png) | Particle physics | Stacked histograms, Poisson errors, arrow |

## Matter and engineering

| Figure | Field | Shows |
| --- | --- | --- |
| [hydrogen-orbitals](hydrogen-orbitals.png) | Quantum physics | Images with contours, color maps of the document, grid of graphs |
| [graphene-band-structure](graphene-band-structure.png) | Solid state physics | Ticks with names, graphs that share an axis, fills |
| [dirac-cones-3d](dirac-cones-3d.png) | Solid state physics | 3D surfaces of functions, light, color maps |
| [xps-peak-fit](xps-peak-fit.png) | Surface science | Fit of several peaks with a baseline, areas in labels, fills between curves |
| [xray-diffraction](xray-diffraction.png) | Crystallography | Peak search, labels from a dataset, offset curves |
| [ashby-chart](ashby-chart.png) | Materials | One file split into a folder for each family, labeled points, log axes |
| [solar-cell](solar-cell.png) | Photovoltaics | Two y axes, variables in labels, line and fill in the colors of the spectrum |
| [cylinder-flow](cylinder-flow.png) | Fluid dynamics | Image, contours, vector field, color bar, shape with a gradient |
| [filter-bode](filter-bode.png) | Electronics | Functions with parameters, shared log axis, grid |
| [antenna-pattern](antenna-pattern.png) | Radio engineering | Polar graph with fills, clockwise from the top |
| [tokamak-flux](tokamak-flux.png) | Plasma physics | Implicit curves F(x, y) = 0 with variables |

## Chemistry, biology and medicine

| Figure | Field | Shows |
| --- | --- | --- |
| [cyclic-voltammetry](cyclic-voltammetry.png) | Electrochemistry | Inset, fit of an expression, log color scale |
| [nmr-spectrum](nmr-spectrum.png) | Organic chemistry | Axis with breaks, integrals with their areas, subscripts and bold parts |
| [ternary-solvents](ternary-solvents.png) | Physical chemistry | Ternary graph, polygons, color bar |
| [enzyme-inhibition](enzyme-inhibition.png) | Biochemistry | Four fits with confidence bands, a fit of results, K with its error in a label |
| [gene-expression-volcano](gene-expression-volcano.png) | Genomics | Filters driven by variables, counts in labels, named points |
| [cell-atlas](cell-atlas.png) | Cell biology | Covariance ellipses, data scopes, transparency |
| [expression-heatmap](expression-heatmap.png) | Genomics | Axes with labels, image as cells, matched horizontal bars |
| [spike-trains](spike-trains.png) | Neuroscience | Raster of events, histogram, smoothing, shaded time |
| [survival-curves](survival-curves.png) | Medicine | Steps, confidence bands, table below the graph |
| [meta-analysis-forest](meta-analysis-forest.png) | Medicine | Results computed in the document, points sized by weight, polygon, table beside the graph |
| [morphometrics-raincloud](morphometrics-raincloud.png) | Zoology | Box plots, distributions and single points together |
| [epidemic-variants](epidemic-variants.png) | Epidemiology | Date axis, stacked bars and areas, linked expressions |

## Earth and mathematics

| Figure | Field | Shows |
| --- | --- | --- |
| [climate-scenarios](climate-scenarios.png) | Climate | Ranges filled between datasets, smoothing, last values in labels |
| [ocean-water-masses](ocean-water-masses.png) | Oceanography | Contours with labels, points colored by depth on a square root scale |
| [cyclone](cyclone.png) | Meteorology | Image, contours, arrows and a track on one map |
| [wind-rose](wind-rose.png) | Meteorology | Stacked sectors in a polar graph |
| [subduction-earthquakes](subduction-earthquakes.png) | Seismology | 3D points with size and color, transparent surface |
| [lorenz-attractor](lorenz-attractor.png) | Mathematics | 3D line colored by an expression |

## Making them again

The scripts are in [`source`](source). With the `feusz` module and NumPy
installed:

```
cd source
python make.py                 # all figures
python make.py wind-rose       # one figure
```

`source/common.py` has the look they share: fonts, colors, margins and axes.
It is a starting point for figures of your own.
