# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy>=2.0"]
#
# [tool.feusz]
# id = "example.baseline"
# name = "Baseline example"
# version = "1.0.0"
# api = 1
# ///
"""An example of a Feusz plugin that calculates from the data of a document.

See docs/plugins.md, which explains it line by line.
"""
import numpy as np

import feusz.plugin as fp


@fp.operation("Straight baseline", outputs=["corrected", "baseline", fp.VariableOut("area")])
def straight(
    x: fp.Data("Positions"),
    y: fp.Data("Signal"),
    left: fp.Number("From") = 0,
    right: fp.Number("To") = 1,
):
    """Subtracts the line through the signal at two positions."""
    if len(x.data) != len(y.data):
        raise fp.Error("There are %d positions for %d values" % (len(x.data), len(y.data)))
    if left == right:
        raise fp.Error("The two positions are the same")
    order = np.argsort(x.data)
    ends = np.interp([left, right], x.data[order], y.data[order])
    baseline = ends[0] + (x.data - left) * (ends[1] - ends[0]) / (right - left)
    corrected = y.data - baseline
    return {
        "corrected": fp.Dataset(corrected, serr=y.serr),
        "baseline": baseline,
        "area": fp.Value(np.trapezoid(corrected[order], x.data[order])),
    }
