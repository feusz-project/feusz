# Feusz manual

Feusz makes figures for science from measured data, functions and fits. A figure
is a document that you can open, change and make again with other data. It is
free software for Windows, macOS and Linux:
[download](https://github.com/feusz/feusz/releases) it, or see the
[source code](https://github.com/feusz/feusz).

````{container} gallery

```{figure} ../examples/gallery/27_exoplanet_transit_publication.png
:alt: A planet crosses its star
:target: gallery.html

**A planet crosses its star**

A fitted model with its residuals, colour bands and a histogram
```

```{figure} ../examples/gallery/33_xps_peak_fit.png
:alt: Which bonds does the surface have?
:target: gallery.html

**Which bonds does the surface have?**

Three peaks fitted, with their areas in the labels
```

```{figure} ../examples/gallery/47_morphometrics_raincloud.png
:alt: Three populations of a bird
:target: gallery.html

**Three populations of a bird**

Distributions, box plots and every measurement
```

```{figure} ../examples/gallery/35_ashby_chart.png
:alt: Choosing a material
:target: gallery.html

**Choosing a material**

Labelled points and regions on logarithmic axes
```

```{figure} ../examples/gallery/37_cylinder_flow.png
:alt: Flow past a cylinder
:target: gallery.html

**Flow past a cylinder**

An image, contours and arrows in one graph
```

```{figure} ../examples/gallery/18_antenna_radiation_polar.png
:alt: An antenna and its beams
:target: gallery.html

**An antenna and its beams**

A polar graph, with measured points
```

```{figure} ../examples/gallery/21_higgs_potential_3d.png
:alt: A potential in 3D
:target: gallery.html

**A potential in 3D**

A surface and a curve on it
```

```{figure} ../examples/gallery/08_hr_diagram_pointcolors.png
:alt: The stars around the Sun
:target: gallery.html

**The stars around the Sun**

Points coloured by temperature, on a dark page
```

```{figure} ../examples/gallery/26_epidemic_seir_dashboard.png
:alt: An epidemic at a glance
:target: gallery.html

**An epidemic at a glance**

Four panels on one page
```

````

[See all the figures of the gallery](gallery.md)

This manual is for the development version. The latest release may lack some of
what it describes.

- New here: [Getting started](getting-started.md) makes a figure step by step.
- What it can make: the [gallery](gallery.md), with the documents and data to
  open in Feusz.
- For details of the window and the command line: [Reference notes](reference.md).
- For scripts: the [commands and the Python package](python.md) and the
  [widgets and their settings](widgets/index.md).
- To read files that Feusz does not know: [Writing a plugin](plugins.md).

```{toctree}
:hidden:
:caption: Using Feusz

getting-started
gallery
reference
```

```{toctree}
:hidden:
:caption: Scripts

python
widgets/index
plugins
```

```{toctree}
:hidden:
:caption: Developing

development
```
