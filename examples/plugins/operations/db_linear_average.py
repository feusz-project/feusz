# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.db_average"
# name = "Average of decibels"
# version = "1.0.0"
# api = 1
# ///
"""Averages levels in dB as powers or amplitudes.

After dB_Linear_Average of Veusz_Plugins by William W. Wallace. The mean of levels in
dB is the geometric mean of the powers. Here they are made powers (or amplitudes)
first, averaged, and made dB again.
"""

import numpy as np

import feusz.plugin as fp


@fp.operation(
    "Average of decibels",
    outputs=["average_db", "average_linear", fp.VariableOut("overall_db")],
)
def db_linear_average(
    a: fp.Data("Levels 1 (dB)"),
    b: fp.Data("Levels 2 (dB)"),
    c: fp.Data("Levels 3 (dB)", optional=True) = None,
    d: fp.Data("Levels 4 (dB)", optional=True) = None,
    scale: fp.Choice("Average the", ["Power (10 log10)", "Amplitude (20 log10)"]) =
        "Power (10 log10)",
    ignore_nan: fp.Switch("Leave out missing values") = True,
):
    """Average two to four datasets of levels point by point, and all their points as
    `overall_db`. If all have symmetric errors, so do the averages."""
    given = [s for s in (a, b, c, d) if s is not None]
    if len({len(s.data) for s in given}) > 1:
        raise fp.Error("The datasets have different lengths: " +
                       ", ".join(str(len(s.data)) for s in given))
    factor = 10 if scale.startswith("Power") else 20
    linear = 10 ** (np.array([s.data for s in given]) / factor)
    there = np.isfinite(linear)
    if not there.any():
        raise fp.Error("There are no values")

    def mean(values, use, axis):
        """The mean of those to `use`; NaN if there are none, or one is missing."""
        count = use.sum(axis=axis)
        total = np.where(use, values, 0).sum(axis=axis)
        wanted = count > 0 if ignore_nan else use.all(axis=axis)
        return np.where(wanted, total / np.maximum(count, 1), np.nan), count

    average, count = mean(linear, there, 0)
    overall, _ = mean(linear, there, None)
    if not np.isfinite(overall):
        raise fp.Error("Values are missing: there is no average of all")
    if overall <= 0:
        raise fp.Error("All powers are zero")
    with np.errstate(divide="ignore", invalid="ignore"):
        level = np.where(average > 0, factor * np.log10(average), np.nan)

    linear_error = level_error = None
    if all(s.serr is not None for s in given):
        # (d(10^(L/f)) = 10^(L/f) ln(10)/f dL)
        slope = np.log(10) / factor
        errors = linear * slope * np.array([s.serr for s in given])
        squares = np.where(there, errors, 0) ** 2
        linear_error = np.sqrt(squares.sum(axis=0)) / np.maximum(count, 1)
        with np.errstate(divide="ignore", invalid="ignore"):
            level_error = np.where(average > 0, linear_error / (average * slope), np.nan)
    return {
        "average_db": fp.Dataset(level, serr=level_error),
        "average_linear": fp.Dataset(average, serr=linear_error),
        "overall_db": fp.Value(factor * np.log10(overall)),
    }
