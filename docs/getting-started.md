# Getting started: a decay, its fit and the residuals

In about fifteen minutes you make this figure from a file of measurements,
then put a second measurement into it.

![Measured decay with a fitted curve and its decay time, above a panel of residuals](figures/getting-started/decay.png)

You need three files. Feusz 0.3.0 and later have them in the `examples`
folder; you can also download them here.

| File | |
| --- | --- |
| [decay-1.csv](../examples/getting_started/decay-1.csv) | The first measurement: time, intensity and its error (`+-`) |
| [decay-2.csv](../examples/getting_started/decay-2.csv) | The second one, with the same columns |
| [decay.fsz](../examples/getting_started/decay.fsz) | The finished figure, to compare with yours |

The measurements are invented. If something goes wrong, **Edit → Undo** takes
back one step at a time.

## A figure is a tree

Feusz starts with a page and an empty graph. The **Editing** pane at the
left shows them as a tree:

```text
Document
└── page1
    └── graph1
        ├── x
        └── y
```

Everything in a figure is a part in this tree, called a *widget*. Three rules
explain most of the window:

- **What is inside belongs together.** A curve is inside a graph, and a graph
  is inside a page. Move, hide or delete the graph, and all in it goes along.
- **You change what is selected.** Click a widget in the tree or on the page.
  **Properties** then shows what it draws, and **Formatting** how it looks.
- **New widgets go where you are.** Select a graph before you add a curve to it.

The figure you are going to make is this tree:

```text
Document
└── page1
    └── grid1                 arranges the two graphs
        ├── graph1            the measurement
        │   ├── x, y          its axes
        │   ├── xy1           measured points
        │   ├── function1     fitted curve
        │   └── label1        decay time
        └── graph2            the residuals
            ├── x, y
            └── xy1
```

## 1. Import and plot the measurement

1. Choose **Data → Import…**, then **Browse…**, and open `decay-1.csv`.
   Feusz turns to the **CSV** tab.
2. Under **General options**, clear the **Folder** box and untick
   **Link datasets to file**. If your computer writes decimals with a comma,
   set **Numerics** to **English**. Click **Import**, then **Close**.

   ![The import dialog with the CSV tab](figures/getting-started/import.png)

   The **Data** pane now has two datasets, `time` and `intensity`. The `+-`
   column became the error of `intensity`. (With a folder, the names would be
   `decay-1/time` and so on. A linked dataset stays in its file, which is read
   whenever the document is opened; here the document has the values itself.)
3. Select `graph1` in the tree and click **XY** on the toolbar. In
   **Properties**, set **X data** to `time` and **Y data** to `intensity`.
4. The points are joined by a line. In **Formatting**, open the **Plot line**
   tab and tick **Hide**. (The tabs are icons. Point at one to see its name.)
5. Select the axis `x` and type `Time (ns)` as its **Label**. Give `y` the label
   `Intensity (counts)`.

![The window with the measured points plotted](figures/getting-started/points.png)

## 2. Fit a decay

1. Select `xy1` and choose **Insert → Fit…**. Feusz goes to the **Analysis**
   mode, with a new fit of the data of `xy1`.
2. Type this as the **Function** and press Enter:

   ```text
   A*exp(-x/tau) + c
   ```

   Feusz finds the parameters in it and lists them.
3. A fit needs values to start from. Under **Start**, enter `1000` for `A`,
   `5` for `tau` and `0` for `c`.
4. Click **Calculate**. The decay time `tau` is 3.19 ± 0.07.
5. Click **Add curve** to draw the fitted function in the graph.

![The Analysis mode with the fit and its results](figures/getting-started/fit.png)

The fit is not a drawing in the graph. It is kept in the document under the
name `fit1`, and what it gives has names too: `fit1.tau`, the function
`fit1.model` and the dataset `fit1/residuals`. The curve you added only says
"draw `fit1.model`".

## 3. Write the decay time in the graph

1. Click **Plot** at the far left to return to the page. Select `function1` and,
   in the **Plot line** tab of **Formatting**, set the **Width** to `1.5pt`.
2. Select `graph1`, then **Insert → Annotate → Add label**. Enter as its
   **Label**:

   ```text
   \tau = %{{ fit1.tau }}% ns
   ```

3. Drag the label on the page to an empty place.

The part between `%{{` and `}}%` is not text. It is the value of the fit, with
its error, so nobody has to copy the number.

## 4. Add the residuals below

A **grid** arranges graphs in rows and columns. Put one around the graph you
have:

1. Select `page1` and choose **Insert → Graph → Add grid**.
2. In the tree, drag `graph1` onto `grid1`. The axes, points, curve and label
   go with it.
3. Select `grid1` and set the **Number of columns** to `1`.
4. With `grid1` selected, choose **Insert → Graph → Add graph**. This is
   `graph2`, below the first.
5. Click **XY**. Set **X data** to `time` and **Y data** to `fit1/residuals`, and
   hide the line as before.
6. Label the axes of `graph2` `Time (ns)` and `Residual`.

Now make the two panels one figure:

1. Select the axis `x` of `graph2`, and choose the `x` of `graph1` as its
   **Match**. The two now always have the same range.
2. Select `grid1`. Set **Row scalings** to `2, 1`, so that the upper panel is
   twice as high, and click **Zero margins** to join the panels.
3. Select the axis `x` of `graph1`. Delete its **Label** and, in the
   **Tick labels** tab of **Formatting**, tick **Hide**.

![The window with both panels and the whole tree](figures/getting-started/residuals.png)

Choose **File → Save As…** and save the figure as a Feusz document (`.fsz`).

## 5. Put in the second measurement

This is where the names pay off.

1. Import `decay-2.csv` the same way, again with an empty **Folder** and without
   the link. Its columns have the same names, so they replace the first
   measurement.
2. The points change at once, but the curve and the label do not. They are
   marked as out of date, since they still tell the result of the first
   measurement.

   ![The second measurement with the old fit marked as out of date](figures/getting-started/out-of-date.png)

3. Click **1 operation(s) to calculate again** at the bottom right, then
   **Calculate**.

The curve, the decay time and the residuals all follow. Nothing in the layout
had to be touched.

Feusz does not fit again by itself unless you ask for it, so a published number
does not change unnoticed. To have it do so, tick **Calculate again whenever
something it uses changes** in the fit.

## 6. Export it

Choose **File → Export…** and pick a format.

- **PDF** or **SVG** for a paper: lines and text stay sharp at any size.
- **PNG** for a slide or a message.

With **Embed the document**, a PNG or SVG file can be opened in Feusz again, to
edit the figure.

## 7. Do it for every measurement

What you did in the window can be done by Python commands too. Save this as
`decay.py` in the folder of the two CSV files:

```python
from pathlib import Path

here = Path(__file__).parent
for run in ("decay-1", "decay-2"):
    ImportFileCSV(str(here / f"{run}.csv"), linked=False)
    RunOperation("fit1")
    Export(str(here / f"{run}.pdf"))
```

With your figure open, choose **Tools → Run a Python file…** and select it. It
makes a PDF for each measurement, both with the same design. One **Undo** takes
back what the script did to the document.

An ordinary Python can do the same without the window, with the
[Python package](development.md#python-package-prototype), which you have to
build for now. There, commands belong to a document that you open:

```python
from pathlib import Path

import feusz

here = Path(__file__).parent
doc = feusz.Document(here / "decay.fsz")
for run in ("decay-1", "decay-2"):
    doc.ImportFileCSV(str(here / f"{run}.csv"), linked=False)
    doc.RunOperation("fit1")
    doc.Export(here / f"{run}.pdf", strict=True)
    doc.Save(here / f"{run}.fsz")
```

`strict=True` stops with an error if data in the figure is missing. The saved
documents open in Feusz, ready to be finished by hand.

## Where to go next

- **Rename** widgets that you will look for later: select one and press F2.
- **Help → Tutorial** practises the first steps inside Feusz.
- **Help → Example documents** has more figures to take apart. Select a widget
  and see how it is made.
- [Reference notes](reference.md) tell more about variables, functions, analysis,
  the console and the command line.
