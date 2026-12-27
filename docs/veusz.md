# Differences from Veusz

Feusz is developed independently. Its compatibility reference is Veusz 4.2.1.
Please report Feusz issues to the [Feusz project](https://github.com/feusz/feusz/issues).

## Opening existing work

Open a `.vsz` or `.vszh5` document and save a working copy as `.fsz` or
`.fszh5`. Keep the original and any linked data files. Before sharing a
figure, check the axis ranges, fits and labels against the original.

For exchange, use **File → Save As** and choose a Veusz format. Check the
warnings before sending the file. For example, a colleague may see the
current value of an analysis result without the operation that produced it.
Keep the Feusz copy if you need to rerun that analysis.

## Editing and analysis

- **Workspace.** Plot, Data, Variables, Functions and Analysis share a
  window. Edit datasets in a spreadsheet alongside the other tools. The
  object tree lets you toggle visibility directly.
- **Reusable definitions.** Named variables and functions can supply
  values to plots, labels and settings. A fit created with **Insert → Fit**
  lives in Analysis. Existing fit widgets still work and can be converted.
  Manual results are marked when their inputs change.
- **Plotting.** Feusz adds implicit curves, lets you rotate 3D graphs by
  dragging and supports snapping when you move shapes and images.
- **Office on Windows.** The experimental OLE server lets you embed a plot
  in Word or PowerPoint and edit it again in Feusz. See
  [OLE setup and limitations](development.md#ole-plots-windows-prototype).

## Results worth checking

Some numerical and rendering differences are intentional. For example,
Feusz uses the number of observations when normalising density histogram
errors, accounts for axis scaling when limiting a fit to the visible range,
and places 3D function surfaces at the data positions on logarithmic axes.
See the [comparison with Veusz 4.2.1](../dev_log/knowledge.md#7-numbers-and-drawings-that-differ-from-veusz-on-purpose)
and [scientific output notes](reference.md#checking-scientific-output).

## Scripts and extensions

Feusz uses a C++20 and Qt 6 core with embedded CPython. It does not use
PyQt or sip. A document containing a Python program needs explicit trust
even for batch export. Review scripts before trusting them. The Python
package and embedding interface are experimental. Check the
[Python notes](development.md#python-package-prototype) and
[command-line differences](reference.md#command-line) before moving
scripts or plugins.

## HDF5 documents

Use **File → Open** or drop a `.fszh5` or `.vszh5` file onto the window.
In **File → Save As**, choose Feusz HDF5 (`.fszh5`) for editing in Feusz
or Veusz HDF5 (`.vszh5`) for exchange. **Save** updates `.fszh5` files
in place. For a document opened from `.vszh5`, it suggests a `.fszh5`
copy so the original is preserved.

Both formats use the [Veusz HDF5 document layout](https://github.com/veusz/veusz/blob/master/veusz/document/doc.py).
Static datasets live under `/Veusz/Data`. The document script, including
widgets, expressions, ranges and linked imports, lives under
`/Veusz/Document` alongside the dataset tags. Linked imports still need
their source files. Feusz stores nD arrays directly in `.fszh5` and uses
`ImportStringND` in the `.vszh5` script for compatibility with the
[Veusz reader](https://github.com/veusz/veusz/blob/master/veusz/document/loader.py).

The Python API selects the output format by extension. Load only documents
you trust, since they can contain Python code.

Veusz cannot read settings and widget types that only Feusz has, such as
`fitter`, fit bounds and `implicit` plots. When you save in Veusz formats
(`.vsz`, `.vszh5`), Feusz writes those statements as `#feusz: ` comments.
Veusz skips the comments, and Feusz restores them when it opens the file.
The status bar, or a `UserWarning` in Python, lists what Veusz will ignore.
Feusz formats (`.fsz`, `.fszh5`) keep everything as ordinary statements.

```python
import feusz

doc = feusz.Document("experiment.vszh5")
doc.Save("experiment.fszh5")
doc.Load("experiment.fszh5")
doc.Save("exchange.vszh5")
```
