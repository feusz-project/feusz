# SPDX-License-Identifier: GPL-3.0-or-later
"""Figures of several measurements, a folder of data for each: what is plotted
of a folder is the same for all, a rule does the analysis in each, and Collect
makes columns of the results."""

import csv

import numpy as np

from common import AMBER, INDIGO, INK, MUTED, OUT, ROSE, SKY, TEAL, figure, rng


def table(name, columns, digits=4):
    """Writes a data file whose first rows are names, quantities and units:
    {name: (quantity, unit, values)}, and returns its path."""
    path = OUT / "gallery" / name
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(columns)
        w.writerow([c[0] for c in columns.values()])
        w.writerow([c[1] for c in columns.values()])
        for row in zip(*(c[2] for c in columns.values())):
            w.writerow([v if isinstance(v, str) else "%.*g" % (digits, v) for v in row])
    return str(path)


ROWS = dict(headerrows="quantity, unit", linked=True)
TITLE = "%{{ AXISTITLE() }}%"
POINTS = dict(PlotLine__hide=True, MarkerLine__color="white", MarkerLine__width="0.5pt")


@figure
def arrhenius_folders(Figure):
    from feusz import Value
    f = Figure("arrhenius_folders", 16, 9.5)
    f.name = "gallery/56_arrhenius_folders"
    d, r = f.doc, rng(56)
    d.data["R"] = Value(8.314462, unit="J mol^{-1} K^{-1}")
    runs = [288.2, 298.1, 308.2, 318.0, 328.1, 338.2]
    t = np.array([0, 2, 4, 7, 10, 14, 19, 25, 32, 40, 50, 60.])
    for i, T in enumerate(runs, 1):
        k = 0.0195 * np.exp(-52e3 / 8.314462 * (1 / T - 1 / 308.15))
        a = r.normal(0.92, 0.03) * np.exp(-k * t)
        e = 0.008 + 0.012 * a
        path = table("56_arrhenius_folders_run%d.csv" % i, {
            "time": ("Time", "min", t), "absorbance": ("Absorbance", "", a + r.normal(0, 1, t.size) * e),
            "+-": ("", "", e)})
        d.ImportFileCSV(path, dsprefix="run%d/" % i, **ROWS)
        d.data["run%d/T" % i] = Value(T, error=0.3, unit="K")
    d.AddRule("decays", "Fit", {"x": "time", "y": "absorbance", "model": "A*exp(-k*x)", "start": {"A": 1, "k": 0.03}},
              each="run*", into="fit", units={"k": "min^{-1}"})
    d.RunOperation("decays")
    d.AddOperation("summary", "Collect", {"folders": "run*", "values": "T, fit/k"})
    d.AddOperation("arrhenius", "Fit", {"x": "summary/T", "y": "summary/k", "model": "k308*exp(-1000*Ea/R*(1/x - 1/308.15))",
                                        "start": {"k308": 0.02, "Ea": 50}})
    d.RunOperation("arrhenius")
    d.data["summary/k"].quantity = r"\italic{k}"
    d.data["arrhenius/Ea"].unit = "kJ mol^{-1}"

    f.colormap("warmth", ["#1d4ed8", "#7c3aed", "#e11d48", "#f59e0b"])
    f.title("The warmer, the faster a dye fades", "Simulated. Each run is a folder with its file, its temperature and its fit")
    color = dict(Color__min=288, Color__max=338)
    g = f.graph("decays", margins=(1.5, 7.6, 1.8, 1.3))
    f.axes(g, TITLE, TITLE, (-1.5, 62), (0, 1.02), None, dict(grid=True))
    for i, T in enumerate(runs, 1):
        f.add(g, "function", "fit%d" % i, dataScope="/run%d" % i, function="fit.model", Line__color="auto:warmth", Line__width="1.4pt", Color__value=T, **color)
        f.add(g, "xy", "run%d" % i, dataScope="/run%d" % i, xData="time", yData="absorbance", key="%{{ round(T) }}% K", markerSize="2.5pt", MarkerFill__color="auto:warmth",
              ErrorBarLine__color="auto:warmth", Color__value=T, **color, **POINTS)
    f.add(g, "binding", "temperature_color", values="summary/T",
          targets=tuple("../%s%d/Color/value" % (n, i) for n in ("run", "fit") for i in range(1, 7)))
    f.key(g, Text__size="8pt", columns=2)
    h = f.graph("arrhenius", margins=(10.3, 0.5, 1.8, 1.3))
    f.axes(h, r"1000 / \italic{T} (K^{−1})", TITLE, (2.92, 3.51), (0.003, 0.2), None, dict(log=True, grid=True))
    f.add(h, "function", "line", function="arrhenius.model(1000/x)", Line__color=INK, Line__width="1.2pt")
    f.add(h, "xy", "k", dataScope="/summary", xData="1000/T", yData="k", markerSize="3.3pt", Color__points="T", MarkerFill__colorMap="warmth",
          ErrorBarLine__color=MUTED, **color, **POINTS)
    f.text(h, "energy", r"\italic{E}_{a} = %{{ arrhenius.Ea }}% kJ mol^{−1}", 0.06, 0.06, size=9)
    return f


@figure
def film_series(Figure):
    from feusz import Value
    f = Figure("film_series", 17, 12.5)
    f.name = "gallery/57_film_series"
    d, r = f.doc, rng(57)
    energy = np.arange(1.45, 2.601, 0.0125)
    for i, (x, thick) in enumerate(((0, 412), (0.2, 398), (0.4, 431), (0.6, 405), (0.8, 420)), 1):
        folder, gap = "film%d/" % i, 1.58 + 0.38 * x + 0.32 * x * x
        a = (0.62 + 0.42 * (energy - gap)) / (1 + np.exp(-(energy - gap - 0.03) / 0.022)) + 0.25 * np.exp(-((energy - gap - 0.035) / 0.035) ** 2)
        d.ImportFileCSV(table("57_film_series_film%d_absorption.csv" % i, {
            "energy": ("Photon energy", "eV", energy), "absorbance": ("Absorbance", "", a + r.normal(0, 0.008, a.size))}), dsprefix=folder + "absorption/", **ROWS)
        e = np.linspace(gap - 0.18, gap + 0.16, 58)  # (another range and step)
        n = r.poisson(40 + 2600 * (1 - 0.6 * x) * np.exp(-((e - gap + 0.012) / 0.045) ** 2 / 2)) / 1000
        d.ImportFileCSV(table("57_film_series_film%d_emission.csv" % i, {
            "energy": ("Photon energy", "eV", e), "counts": ("Emission", "10^{3} counts", n)}), dsprefix=folder + "emission/", **ROWS)
        d.data[folder + "x"] = x
        d.data[folder + "thickness"] = Value(thick, error=10, unit="nm")
    d.AddRule("peaks", "Fit peaks", {"x": "emission/energy", "y": "emission/counts", "peaks": 1}, each="film*", into="peak",
              units={"x1": "eV", "w1": "eV"})
    d.RunOperation("peaks")
    d.AddOperation("summary", "Collect", {"folders": "film*", "values": "x, thickness, peak/x1"})
    d.AddOperation("bowing", "Fit", {"x": "summary/x", "y": "summary/x1", "model": "E0 + (E1 - E0)*x - b*x*(1 - x)", "start": {"E0": 1.6, "E1": 2.3, "b": 0.3}})
    d.RunOperation("bowing")
    d.data["summary/x1"].quantity = "Emission peak"

    f.title("More bromide, a wider gap", "Simulated films. Five graphs that differ in one setting: the folder of the film they show")
    grid = f.add(f.page, "grid", "films", rows=2, columns=3, leftMargin="1.3cm", rightMargin="0.4cm", topMargin="2.3cm", bottomMargin="1.2cm", internalMargin="1.3cm")
    for i in range(1, 6):
        g = f.graph("film%d" % i, grid, (0, 0, 0, 0), dataScope="/film%d" % i)
        f.axes(g, TITLE if i > 3 else "", TITLE if i in (1, 4) else "", (1.42, 2.62), (0, 1.35), dict(MajorTicks__manualTicks=[1.5, 2, 2.5]), dict(MajorTicks__number=4))
        f.axis(g, "y2", "", 0, 3.6, otherPosition=1, hide=True)
        f.add(g, "xy", "absorption", xData="absorption/energy", yData="absorption/absorbance", marker="none", PlotLine__color=INDIGO, PlotLine__width="1.4pt")
        f.add(g, "function", "peak", function="peak.model", yAxis="y2", Line__color=ROSE, Line__width="1.2pt", min=1.46, max=2.6)
        f.add(g, "xy", "emission", xData="emission/energy", yData="emission/counts", yAxis="y2", markerSize="1.3pt", MarkerFill__color=ROSE, PlotLine__hide=True, MarkerLine__hide=True)
        f.text(g, "about", r"\italic{x} = %{{ x }}%, %{{ round(thickness) }}% nm", 0.03, 1.04, size=9, Text__bold=True)
        f.text(g, "energy", r"%{{ round(peak.x1, 3) }}% eV", 0.97, 0.06, size=8.5, color=ROSE, alignHorz="right")
    f.text(grid + "/film1", "name1", "Absorbance", 0.97, 0.86, size=8.5, color=INDIGO, alignHorz="right")
    f.text(grid + "/film1", "name2", "Emission", 0.05, 0.86, size=8.5, color=ROSE)
    h = f.graph("summary", grid, (0.5, 0, 0, 0))
    f.axes(h, r"Bromide \italic{x}", TITLE, (-0.05, 0.9), (1.5, 2.25), None, dict(grid=True, MajorTicks__manualTicks=[1.6, 1.8, 2, 2.2]))
    f.add(h, "function", "bowing", function="bowing.model", Line__color=INK, Line__width="1.2pt")
    f.add(h, "xy", "gap", dataScope="/summary", xData="x", yData="x1", markerSize="3.2pt", MarkerFill__color=ROSE, ErrorBarLine__color=MUTED, **POINTS)
    f.text(h, "b", r"bowing %{{ round(bowing.b, 2) }}% eV", 0.97, 0.06, size=8.5, alignHorz="right")
    f.text(h, "about", "All films", 0.03, 1.04, size=9, Text__bold=True)
    return f


@figure
def growth_plate(Figure):
    from feusz import Expression, Value
    f = Figure("growth_plate", 16, 9.5)
    f.name = "gallery/58_growth_plate"
    d, r = f.doc, rng(58)
    strains = (("wild_type", "Wild type", 21.5, 0.92, 95, INDIGO), ("rpoB_mutant", r"\italic{rpoB} mutant", 29, 0.78, 120, TEAL),
               ("pump_deleted", "Pump deleted", 38, 0.55, 150, AMBER), ("compensated", "Compensated", 18.2, 1.05, 80, SKY))
    t = np.arange(0, 481, 20)
    rows = {"strain": [], "time": [], "density": [], "+-": []}
    for name, _, double, top, lag, _ in strains:
        rate = np.log(2) / double
        y = top / (1 + np.exp(-rate * (t - lag - 4.6 / rate / 1.6)))
        e = 0.006 + 0.025 * y
        rows["strain"] += [name] * t.size
        rows["time"] += list(t)
        rows["density"] += list(y + r.normal(0, 1, t.size) * e)
        rows["+-"] += list(e)
    d.ImportFileCSV(table("58_growth_plate.csv", {
        "strain": ("", "", rows["strain"]), "time": ("Time", "min", rows["time"]),
        "density": ("Optical density", "", rows["density"]), "+-": ("", "", rows["+-"])}), splitcolumn="strain", **ROWS)
    names = [s[0] for s in strains]
    d.AddRule("growth", "Fit", {"x": "time", "y": "density", "model": "K/(1 + exp(-r*(x - m)))", "start": {"K": 1, "r": 0.03, "m": 200}},
              each="*", into="fit", units={"r": "min^{-1}", "m": "min"})
    d.RunOperation("growth")
    for name, label, *_ in strains:
        d.data[name + "/label"] = label
        d.data[name + "/doubling"] = Value(Expression("log(2)/fit.r"), unit="min")
    d.AddOperation("summary", "Collect", {"folders": "*", "values": "label, doubling"})
    d.data["summary/doubling"].quantity = "Doubling time"

    f.title("Resistance has its price", "Simulated plate reader. One table, split into a folder for each strain, where the rule fits its growth")
    g = f.graph("curves", margins=(1.5, 7.9, 1.8, 1.3))
    f.axes(g, TITLE, TITLE, (-10, 490), (0, 1.42), None, dict(grid=True, MajorTicks__manualTicks=[0, 0.5, 1]))
    h = f.graph("doubling", margins=(11.3, 0.6, 1.8, 1.3))
    f.axes(h, TITLE, "", (0, 48), (4.6, 0.4), dict(grid=True), dict(mode="labels", MinorTicks__hide=True, MajorTicks__hide=True, Line__hide=True))
    for name, *_, color in reversed(strains):  # (the first in the key)
        f.add(g, "function", name + "_fit", dataScope="/" + name, function="fit.model", Line__width="1.5pt", Line__color=color)
        f.add(g, "xy", name, dataScope="/" + name, xData="time", yData="density", key="%{{ label }}%", markerSize="2.2pt", MarkerFill__color=color, ErrorBarLine__color=color, **POINTS)
    f.colormap("strains", [s[-1] for s in strains])
    f.add(h, "xy", "doubling", dataScope="/summary", xData="doubling", yData="[1, 2, 3, 4]", labels="label", Label__hide=True, markerSize="4pt", Color__points="[0, 1, 2, 3]", Color__max=3,
          MarkerFill__colorMap="strains", ErrorBarLine__color=MUTED, **POINTS)
    f.key(g, horzPosn="left", Text__size="8.5pt", columns=2, keyLength="0.6cm")
    return f
