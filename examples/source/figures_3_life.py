# SPDX-License-Identifier: GPL-3.0-or-later
"""Chemistry, biology and medicine."""

import datetime

import numpy as np

from common import *


@figure
def cyclic_voltammetry(Figure):
    f = Figure("cyclic_voltammetry", 14, 10.5)
    from math import sqrt

    rates = [10, 25, 50, 100, 200, 400]
    # Semi-infinite diffusion to an electrode, by finite differences. The
    # electrons pass at a limited rate k0 (cm/s, Butler and Volmer), as they
    # do for ferrocyanide on carbon: the faster the scan, the further apart
    # the peaks are.
    F_RT, D, area, conc, E0, k0 = 38.92, 7.6e-6, 0.0707, 1e-6, 0.23, 5e-3
    capacity = 20e-6  # of the electrode, F/cm2
    up = np.linspace(0.0, 0.46, 700)
    E = np.concatenate([up, up[::-1]])
    columns = {"potential": E[::10]}
    peaks = []
    for v in rates:
        dt = (up[1] - up[0]) / (v / 1000)
        dx = sqrt(D * dt / 0.45)
        c = np.ones(int(6 * sqrt(D * dt * E.size) / dx) + 5)
        i = []
        for e in E:
            c[1:-1] += 0.45 * (c[2:] - 2 * c[1:-1] + c[:-2])
            oxidation, reduction = (k0 * np.exp(s * 0.5 * F_RT * (e - E0)) for s in (1, -1))
            c[0] = (D / dx * c[1] + reduction) / (D / dx + oxidation + reduction)
            i.append(96485 * area * D * conc * (c[1] - c[0]) / dx * 1e6)
        i = np.array(i) + capacity * area * v * 1e3 * np.where(np.arange(E.size) < up.size, 1, -1)
        columns["scan%d" % v] = i[::10]
        peaks.append(i[:up.size].max())
    f.csv(columns)
    f.csv({"rate": rates, "peak": peaks, "+-": [0.02 * p + 0.15 for p in peaks]}, "-peaks")
    d = f.doc
    d.AddOperation("randles", "Fit", {"x": "sqrt(rate)", "y": "peak", "model": "m*x", "start": {"m": 1}})
    d.RunOperation("randles")
    f.colormap("ocean", ["#7dd3fc", "#38bdf8", "#6366f1", "#7c3aed", "#be185d"])
    f.title("Ferrocyanide at a carbon electrode", "Simulated cyclic voltammograms: the faster the scan, the further apart the peaks")
    g = f.graph(margins=(1.6, 2.3, 1.7, 1.3))
    f.axes(g, "Potential (V vs. Ag/AgCl)", "Current (µA)", (0, 0.46), (-29, 35), None, dict(grid=True))
    # one list of colors for all six curves
    for k, v in enumerate(rates):
        f.add(g, "xy", "scan%d" % v, xData="potential", yData="scan%d" % v, marker="none", PlotLine__width="1.6pt",
              PlotLine__color=["#7dd3fc", "#38bdf8", "#6366f1", "#7c3aed", "#a21caf", "#be185d"][k])
        f.text(g, "rate%d" % v, "%d" % v, 1.02, (columns["scan%d" % v][up.size // 10 - 1] + 29) / 64 - (0.012 if v == 10 else 0), size=8, alignVert="centre",
               color=["#7dd3fc", "#38bdf8", "#6366f1", "#7c3aed", "#a21caf", "#be185d"][k], Text__bold=True)
    f.text(g, "rates", r"mV s^{−1}", 1.02, 0.77, size=8, color=MUTED)
    h = f.graph("inset", margins=(2.9, 8.5, 2.0, 5.9))
    f.axes(h, "√scan rate", "Peak (µA)", (0, 22), (0, 34), dict(MajorTicks__number=4, TickLabels__size="7pt", Label__size="7.5pt"),
           dict(MajorTicks__number=4, TickLabels__size="7pt", Label__size="7.5pt"))
    f.add(h, "function", "line", function="randles.model", Line__color=MUTED, Line__width="1pt", min=0, max=21)
    f.add(h, "xy", "peaks", xData="sqrt(rate)", yData="peak", PlotLine__hide=True, markerSize="2.4pt", Color__points="rate", Color__min=10, Color__max=400,
          Color__scaling="log", MarkerFill__colorMap="ocean", MarkerLine__hide=True)
    return f


@figure
def nmr_spectrum(Figure):
    f = Figure("nmr_spectrum", 15, 9)
    r = rng(1)
    x = np.concatenate([np.arange(0.95, 2.25, 0.0009), np.arange(3.85, 4.4, 0.0009), np.arange(7.1, 7.45, 0.0009)])
    J = 7.1 / 400

    def lor(c, h, w=0.0032): return h / (1 + ((x - c) / w) ** 2)
    y = sum(lor(1.26 + (k - 1) * J, h) for k, h in enumerate((1, 2, 1))) * 3 / 4
    y = y + lor(2.045, 3)
    y = y + sum(lor(4.125 + (k - 1.5) * J, h) for k, h in enumerate((1, 3, 3, 1))) * 2 / 8
    y = y + lor(7.262, 0.45) + r.normal(0, 0.006, x.size)
    f.csv({"shift": x, "signal": y})
    d = f.doc
    for name, low, high in (("ch3a", 1.15, 1.37), ("ch3b", 1.95, 2.14), ("ch2", 4.0, 4.25)):
        d.AddOperation(name, "Integral", {"x": "shift", "y": "signal", "min": low, "max": high, "baseline": "zero"})
        d.SetVariable("n_" + name, "3*%s.area/ch3a.area" % name, format="%.2f")
    f.title("Ethyl acetate, proton by proton", r"^{1}H NMR spectrum at 400 MHz in CDCl_{3} (simulated), with integrals and an axis with breaks")
    g = f.graph(margins=(0.6, 0.5, 1.7, 1.3))
    f.axis(g, "x", r"Chemical shift δ (ppm)", 7.42, 0.98, kind="axis-broken", breakPoints=[7.12, 4.38, 3.87, 2.22], breakPosns=[0.13, 0.5],
           MajorTicks__manualTicks=[7.3, 4.3, 4.2, 4.1, 4.0, 3.9, 2.2, 2.0, 1.8, 1.6, 1.4, 1.2, 1.0], MinorTicks__hide=True, TickLabels__format="%.1f")
    f.axis(g, "y", "", -0.28, 3.4, hide=True)
    for name, color, cx, top, text in (("ch2", ROSE, 4.125, 1.25, r"O–C\bold{H}_{2}–CH_{3}\\quartet"), ("ch3b", INDIGO, 2.045, 3.3, r"C\bold{H}_{3}–C=O\\singlet"),
                                       ("ch3a", TEAL, 1.26, 2.05, r"CH_{2}–C\bold{H}_{3}\\triplet")):
        f.add(g, "xy", "curve_" + name, xData=name + "/x", yData="0.12 + 0.9*%s.y/ch3a.area" % name, marker="none", PlotLine__color=color, PlotLine__width="1.3pt",
              PlotLine__style="solid")
        f.text(g, "text_" + name, text, cx, top, True, 8.5, color, alignHorz="centre")
        f.text(g, "area_" + name, r"%{{ '%.2f' % n_" + name + " }}% H", cx, -0.17, True, 8.5, color, alignHorz="centre", Text__bold=True)
    f.add(g, "xy", "spectrum", xData="shift", yData="signal", marker="none", PlotLine__color=INK, PlotLine__width="0.8pt")
    f.text(g, "solvent", r"CHCl_{3}", 7.262, 0.56, True, 8, MUTED, alignHorz="centre")
    return f


@figure
def ternary_solvents(Figure):
    f = Figure("ternary_solvents", 13.5, 13)
    r = rng(6)
    # liquid miscibility: water, ethanol, ethyl acetate
    tie = np.linspace(0, 1, 7)
    left = np.array([[91 - 37 * t ** 1.6, 1 + 24.9 * t ** 0.9] for t in tie])
    right = np.array([[4 + 47 * t ** 1.5, 0.8 + 25.2 * t ** 0.85] for t in tie])
    curve = np.concatenate([left, right[::-1]])
    f.csv({"dome/water": curve[:, 0], "dome/ethanol": curve[:, 1]})
    n = 75
    p = r.dirichlet((1, 1, 1), n) * 96 + 1.3
    z = 1.36 - 0.027 * p[:, 0] / 100 + 0.004 * p[:, 1] / 100 + 0.012 * p[:, 2] / 100 + 0.021 * p[:, 0] * p[:, 1] / 1e4
    from numpy import interp
    up = np.array([0, *(0.5 * (left[:, 1] + right[:, 1]))])
    inside = p[:, 1] < interp(p[:, 0], [0, 4, 15, 36, 50, 64, 80, 91, 100], [0, 0.8, 14, 25.4, 27, 24.5, 15.5, 1, 0])
    f.csv({"water": p[~inside, 0], "ethanol": p[~inside, 1], "index": z[~inside]}, "-mixtures", digits=6)
    f.colormap("amber", ["#1e3a8a", "#0891b2", "#34d399", "#fde047", "#f97316"])
    f.title("Where three solvents mix", "Water, ethanol and ethyl acetate (illustrative data). Lines join the two liquids in balance")
    g = f.add(f.page, "ternary", "ternary1", leftMargin="1.5cm", rightMargin="1.9cm", topMargin="2cm", bottomMargin="1.3cm", mode="percentage",
              coords="bottom-right", labelbottom="Water (%)", labelright="Ethanol (%)", labelleft="Ethyl acetate (%)", Background__hide=True,
              Border__color=INK, GridLines__color=GRID, GridLines__style="solid", GridLines__hide=False, MinorTicks__hide=True, MajorTicks__length="4pt", MajorTicks__number=5)
    f.add(g, "nonorthpoint", "dome", data1="dome/water", data2="dome/ethanol", marker="none", PlotLine__color=INDIGO, PlotLine__width="1.6pt",
          Fill1__hide=False, Fill1__color=INDIGO, Fill1__transparency=86, Fill1__filltype="polygon")
    for i in range(1, len(tie) - 1):
        f.doc.SetData("tie/water%d" % i, [left[i, 0], right[i, 0]])
        f.doc.SetData("tie/ethanol%d" % i, [left[i, 1], right[i, 1]])
        f.add(g, "nonorthpoint", "tie%d" % i, data1="tie/water%d" % i, data2="tie/ethanol%d" % i, markerSize="2pt", MarkerFill__color=INDIGO, MarkerLine__hide=True,
              PlotLine__color=INDIGO, PlotLine__width="0.7pt", PlotLine__style="dashed")
    f.add(g, "nonorthpoint", "mixtures", data1="water", data2="ethanol", PlotLine__hide=True, markerSize="3.2pt", Color__points="index", Color__min=1.33,
          Color__max=1.38, MarkerFill__colorMap="amber", MarkerLine__color="white", MarkerLine__width="0.6pt")
    f.text(f.page, "two", "two liquids", 0.5, 0.17, size=9.5, color=INDIGO, alignHorz="centre", Text__bold=True)
    f.colorbar(g, "mixtures", "Refractive index", horzManual=0.86, vertPosn="top", fullLength=False, height="4cm", TickLabels__format="%.2f", MajorTicks__number=4)
    return f


@figure
def enzyme_inhibition(Figure):
    f = Figure("enzyme_inhibition", 15, 9.5)
    r = rng(30)
    s = np.array([0.5, 1, 2, 4, 8, 16, 32, 64, 128])
    doses, rows = (0, 5, 20, 60), {"substrate": s}
    for c in doses:
        v = 48.0 * s / (6.2 * (1 + c / 9.5) + s)
        e = 0.6 + 0.03 * v
        rows["rate%d" % c] = v + r.normal(0, 1, s.size) * e
        rows["+-|%d" % c] = e
    f.csv(rows)
    d = f.doc
    colors = ["#0f766e", "#14b8a6", AMBER, ROSE]
    f.title("A competitive inhibitor hides the enzyme from its substrate", "Simulated rates, each series with its fit in the document")
    g = f.graph("rates", margins=(1.5, 6.4, 1.7, 1.3))
    f.axes(g, "Substrate (µM)", r"Rate (µM min^{−1})", (0.4, 160), (0, 52), dict(log=True, TickLabels__format="%g", MajorTicks__manualTicks=[1, 10, 100]), dict(grid=True))
    for c, color in zip(doses, colors):
        name = "dose%d" % c
        d.AddOperation(name, "Fit", {"x": "substrate", "y": "rate%d" % c, "model": "Vmax*x/(Km + x)", "start": {"Vmax": 50, "Km": 6 + c}})
        d.RunOperation(name)
        f.add(g, "function", "fit%d" % c, function=name + ".model", Line__color=color, Line__width="1.7pt", steps=200, Band__hide=False, Band__color=color,
              Band__transparency=82, Band__sigma=2)
        f.add(g, "xy", "rate%d" % c, xData="substrate", yData="rate%d" % c, PlotLine__hide=True, markerSize="2.7pt", MarkerFill__color=color, MarkerLine__color="white",
              MarkerLine__width="0.6pt", ErrorBarLine__color=color, key="%d µM inhibitor" % c if c else "no inhibitor")
    f.key(g, horzPosn="left", Text__size="8pt")
    h = f.graph("apparent", margins=(10.4, 0.5, 1.7, 1.3))
    f.csv({"dose": doses, "apparent_km": [d.GetVariable("dose%d/Km" % c) for c in doses], "+-": [d.GetVariable("dose%d/Km" % c, "error") for c in doses]}, "-km")
    d.AddOperation("line", "Fit", {"x": "dose", "y": "apparent_km", "model": "Km*(1 + x/Ki)", "start": {"Km": 6, "Ki": 10}})
    d.RunOperation("line")
    f.axes(h, "Inhibitor (µM)", r"Apparent \italic{K}_{m} (µM)", (0, 65), (0, 52), dict(MajorTicks__number=4), dict(grid=True))
    f.add(h, "function", "line", function="line.model", Line__color=INK, Line__width="1.3pt")
    f.colormap("dose", colors)
    f.add(h, "xy", "km", xData="dose", yData="apparent_km", PlotLine__hide=True, markerSize="3.3pt", Color__points="[0, 1, 2, 3]", Color__max=3, MarkerFill__colorMap="dose",
          MarkerLine__color="white", MarkerLine__width="0.6pt", ErrorBarLine__color=MUTED)
    f.text(h, "ki", r"\italic{K}_{i} = %{{ line.Ki }}% µM\\\italic{K}_{m} = %{{ line.Km }}% µM", 0.07, 0.96, size=9, alignVert="top")
    return f


@figure
def gene_expression_volcano(Figure):
    f = Figure("gene_expression_volcano", 14, 11.5)
    r = rng(44)
    n = 4200
    effect = np.where(r.random(n) < 0.13, r.normal(0, 1.75, n), r.normal(0, 0.28, n))
    se = r.uniform(0.18, 0.45, n)
    fold = effect + r.normal(0, 1, n) * se * 0.55
    from math import erfc
    p = np.array([max(erfc(abs(a / b) / 2 ** 0.5), 1e-60) for a, b in zip(fold, se)])
    score = np.minimum(-np.log10(p), 32) * r.uniform(0.75, 1, n)
    names = ["gene%04d" % i for i in range(n)]
    known = {"IFIT1": (4.6, 27.5), "MX1": (4.1, 23.4), "CXCL10": (4.9, 20.5), "ISG15": (3.6, 29.2), "OAS1": (2.9, 18.8), "STAT1": (2.2, 24.6), "MYC": (-2.5, 17.8),
             "CCND1": (-3.2, 20.9), "CDK1": (-3.9, 16.2), "MKI67": (-4.4, 22.3)}
    f.csv({"gene": names + list(known), "fold": np.append(fold, [v[0] for v in known.values()]), "score": np.append(score, [v[1] for v in known.values()])}, digits=4)
    f.csv({"marked/gene": list(known), "marked/fold": [v[0] for v in known.values()], "marked/score": [v[1] for v in known.values()]}, "-marked")
    d = f.doc
    d.SetVariable("least_fold", 1.0)
    d.SetVariable("least_score", 2.0)
    parts = ("up", "(fold > least_fold) & (score > least_score)", ROSE), ("down", "(fold < -least_fold) & (score > least_score)", SKY), \
        ("rest", "(abs(fold) <= least_fold) | (score <= least_score)", "#cbd5e1")
    f.title("Interferon switches the antiviral genes on", "Simulated RNA sequencing. The limits are variables: genes, lines and counts follow them")
    g = f.graph(margins=(1.5, 0.5, 1.8, 1.4))
    f.axes(g, r"Change in expression, log_{2} (treated / control)", r"Significance, −log_{10} \italic{P}", (-6.2, 6.2), (0, 36))
    for name, expression, color in parts[::-1]:
        d.AddOperation(name, "Filter", {"expr": expression, "datasets": ["fold", "score"]})
        d.AddOperation("n_" + name, "Statistics", {"data": name + ".fold"})
        f.add(g, "xy", name, xData=name + "/fold", yData=name + "/score", PlotLine__hide=True, markerSize="1.5pt" if name != "rest" else "1.1pt", MarkerFill__color=color,
              MarkerFill__transparency=35, MarkerLine__hide=True)
    for i, (kind, value) in enumerate((("x", "least_fold"), ("x", "-least_fold"), ("y", "least_score"))):
        f.add(g, "function", "limit%d" % i, function=value, variable="y" if kind == "x" else "x", Line__color=MUTED, Line__style="dashed", Line__width="0.7pt")
    f.add(g, "xy", "marked", xData="marked/fold", yData="marked/score", PlotLine__hide=True, markerSize="2.6pt", MarkerFill__color=INK, MarkerLine__color="white",
          MarkerLine__width="0.7pt", labels="marked/gene", Label__size="8pt", Label__posnHorz="right", Label__italic=True)
    f.text(g, "count_up", r"\bold{%{{ '%d' % n_up.n }}%} genes up", 0.985, 0.97, size=10, color=ROSE, alignHorz="right", alignVert="top")
    f.text(g, "count_down", r"\bold{%{{ '%d' % n_down.n }}%} genes down", 0.015, 0.97, size=10, color=SKY, alignVert="top")
    return f


@figure
def cell_atlas(Figure):
    f = Figure("cell_atlas", 14, 12)
    r = rng(9)
    kinds = [("CD4 T cells", -6, 3.2, 1.3, 0.9, 0.5, 900, INDIGO), ("CD8 T cells", -3.3, 5.4, 1.0, 0.8, -0.3, 520, SKY), ("NK cells", -0.6, 6.6, 0.8, 0.6, 0.2, 330, TEAL),
             ("B cells", 5.6, 4.4, 1.0, 1.2, -0.2, 560, AMBER), ("Monocytes", 3.4, -4.4, 1.5, 1.0, 0.55, 780, ROSE), ("Dendritic cells", 6.6, -2.0, 0.6, 0.6, 0, 160, ORANGE),
             ("Platelets", -4.6, -5.0, 0.5, 0.45, 0, 120, VIOLET)]
    cols = {"x": [], "y": [], "cell_type": []}
    for name, x, y, sx, sy, rho, n, _ in kinds:
        a, b = r.standard_normal((2, n))
        t = r.standard_gamma(6, n) / 6
        cols["x"] += list(x + sx * a / np.sqrt(t))
        cols["y"] += list(y + sy * (rho * a + np.sqrt(1 - rho ** 2) * b) / np.sqrt(t) + 0.12 * sy * (a ** 2 - 1))
        cols["cell_type"] += [name.replace(" ", "_")] * n
    f.csv(cols, splitcolumn="cell_type", digits=4)
    f.title("An atlas of blood cells", "3370 simulated cells placed by the likeness of their genes, with the ellipse of each kind (2 σ)")
    g = f.graph(margins=(0.6, 0.6, 1.8, 0.6))
    f.axes(g, "", "", (-10, 10), (-8.2, 9.2), dict(hide=True), dict(hide=True))
    where = {"CD4 T cells": (-9.4, 5.9), "CD8 T cells": (-6.4, 7.9), "NK cells": (0.9, 7.9), "B cells": (7.2, 7.2), "Monocytes": (0.6, -7.5), "Dendritic cells": (6.2, -0.2),
             "Platelets": (-5.8, -6.9)}
    for name, *_, n, color in kinds:
        low = name.lower().replace(" ", "_")
        f.add(g, "xy", low, dataScope=name.replace(" ", "_"), xData="x", yData="y", PlotLine__hide=True, markerSize="1.2pt", MarkerFill__color=color,
              MarkerFill__transparency=45, MarkerLine__hide=True)
        f.add(g, "covariance", low + "_ellipse", dataScope=name.replace(" ", "_"), xData="[mean(x)]", yData="[mean(y)]", covxx="[4*var(x)]", covyy="[4*var(y)]",
              covxy="[4*mean((x - mean(x))*(y - mean(y)))]", covyx="[4*mean((x - mean(x))*(y - mean(y)))]", Line__color=color, Line__width="1.1pt", Line__steps=80,
              Fill__hide=False, Fill__color=color, Fill__transparency=88)
        f.text(g, low + "_name", name, *where[name], True, 10, color, Text__bold=True)
    f.add(g, "line", "arrow_x", mode="length-angle", xPos=[0.0], yPos=[0.0], length=[0.12], angle=[0], arrowright="arrow", arrowSize="2.5pt", Line__color=MUTED, Fill__color=MUTED)
    f.add(g, "line", "arrow_y", mode="length-angle", xPos=[0.0], yPos=[0.0], length=[0.12], angle=[270], arrowright="arrow", arrowSize="2.5pt", Line__color=MUTED, Fill__color=MUTED)
    f.text(g, "name_x", "UMAP 1", 0.012, 0.012, size=7.5, color=MUTED)
    f.text(g, "name_y", "UMAP 2", -0.022, 0.0, size=7.5, color=MUTED, angle=270)
    return f


@figure
def spike_trains(Figure):
    f = Figure("spike_trains", 13, 12)
    r = rng(15)
    trials, times, rows = 40, [], []
    for i in range(trials):
        t = np.arange(-0.5, 1.5, 0.001)
        latency = r.normal(0.06, 0.008)
        rate = 6 + 78 * np.exp(-(t - latency) / 0.09) * (t > latency) + 24 * ((t > latency) & (t < 0.62)) + 16 * np.exp(-((t - 0.72) / 0.05) ** 2)
        s = t[r.random(t.size) < rate * 0.001]
        times += list(s)
        rows += [i + 1] * s.size
    f.csv({"time": times, "trial": rows})
    d = f.doc
    d.AddOperation("counts", "Histogram", {"expr": "time", "bins": 80, "min": -0.5, "max": 1.5})
    d.AddOperation("rate", "Smooth", {"x": "counts.bins", "y": "counts.values/40/0.025", "points": 5, "degree": 2})
    f.title("A neuron answers a flash of light", "40 trials of a simulated neuron: each spike, and the rate over all trials")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=1, scaleRows=[1.5, 1], leftMargin="1.6cm", rightMargin="0.6cm", topMargin="2cm", bottomMargin="1.3cm", internalMargin="0.3cm")
    a = f.graph("raster", grid, (0, 0, 0, 0))
    f.axes(a, "", "Trial", (-0.5, 1.5), (0, 41), dict(hide=True), dict(MajorTicks__manualTicks=[1, 20, 40], MinorTicks__hide=True))
    f.add(a, "xy", "spikes", xData="time", yData="trial", marker="linevert", markerSize="2.2pt", PlotLine__hide=True, MarkerLine__color=INK, MarkerLine__width="0.8pt")
    b = f.graph("histogram", grid, (0, 0, 0, 0))
    f.axes(b, "Time after the flash (s)", r"Rate (spikes s^{−1})", (-0.5, 1.5), (0, 90), None, dict(grid=True, MajorTicks__number=4))
    f.add(b, "bar", "bars", lengths=("counts/values",), posn="counts/bins", barfill=0.9, errorstyle="none", yAxis="ycounts",
          BarFill__fills=[("solid", "#c7d2fe", False)], BarLine__lines=[("solid", "0.5pt", "black", True)])
    f.axis(b, "ycounts", "", 0, 90, hide=True, datascale=1.0)
    f.add(b, "xy", "smooth", xData="rate/x", yData="rate/y", marker="none", PlotLine__color=INDIGO, PlotLine__width="2pt")
    for graph in (a, b):
        f.doc.To(graph)
        f.doc.Add("rect", name="light", autoadd=False, widget=graph, positioning="axes", sizeMode="axes", xPos=[0.25], yPos=[45], width=[0.5], height=[90], clip=True,
                  Fill__hide=False, Fill__color="#fde68a", Fill__transparency=62, Border__hide=True)
    f.text(a, "light_text", "light on", 0.25, 41.6, True, 8.5, "#b45309", alignHorz="centre", Text__bold=True)
    return f


@figure
def survival_curves(Figure):
    f = Figure("survival_curves", 14, 11)
    r = rng(23)
    d = f.doc
    f.title("Survival after two treatments", "Kaplan–Meier estimates of a simulated trial, 95 % confidence bands; ticks mark patients who left the study")
    g = f.graph(margins=(2.6, 0.5, 1.7, 3.3))
    f.axes(g, "Months since randomisation", "Surviving", (0, 48), (0, 1.02), dict(MajorTicks__manualTicks=[0, 12, 24, 36, 48]),
           dict(grid=True, TickLabels__format="%.0f%%", TickLabels__scale=100))
    for k, (name, text, median, color) in enumerate((("new", "New drug", 37, INDIGO), ("standard", "Standard care", 20, AMBER))):
        n = 160
        event = r.weibull(1.25, n) * median / np.log(2) ** (1 / 1.25)
        leave = np.minimum(r.uniform(14, 85, n), 48)
        t, dead = np.minimum(event, leave), event <= leave
        order = np.argsort(t)
        t, dead = t[order], dead[order]
        risk = n - np.arange(n)
        s = np.cumprod(1 - dead / risk)
        var = np.cumsum(dead / (risk * np.maximum(risk - dead, 1)))
        z = 1.96 * np.sqrt(var) / np.minimum(np.log(np.clip(s, 1e-9, 0.99999)), -1e-5)
        low, high = s ** np.exp(-z), s ** np.exp(z)
        keep = dead | (t >= 47.99)
        time = np.concatenate([[0], t[keep], [48]])
        f.csv({name + "/month": time, name + "/surviving": np.concatenate([[1], s[keep], [s[-1]]]), name + "/low": np.concatenate([[1], np.minimum(low, high)[keep], [min(low[-1], high[-1])]]),
               name + "/high": np.concatenate([[1], np.maximum(low, high)[keep], [max(low[-1], high[-1])]]),
               name + "/left": t[~dead & (t < 47.9)], name + "/left_at": s[~dead & (t < 47.9)]}, "-" + name)
        # (a dotted name is a dataset in a folder)
        f.add(g, "xy", name + "_band", dataScope=name, xData="month", yData="high", marker="none", PlotLine__steps="left", PlotLine__color=color, PlotLine__transparency=100,
              PlotLine__width="0.1pt", FillBelow__hide=False, FillBelow__toData="low", FillBelow__color=color, FillBelow__transparency=82)
        f.add(g, "xy", name, dataScope=name, xData="month", yData="surviving", marker="none", PlotLine__steps="left", PlotLine__color=color, PlotLine__width="2pt")
        f.add(g, "xy", name + "_left", dataScope=name, xData="left", yData="left_at", marker="linevert", markerSize="2.2pt", PlotLine__hide=True, MarkerLine__color=color, MarkerLine__width="0.8pt")
        f.text(g, name + "_name", text, *((33.5, 0.66) if k == 0 else (8, 0.36)), True, 9.5, color, Text__bold=True)
        y = -0.31 - 0.075 * k
        f.text(g, name + "_risk", text, -0.03, y, size=8, color=color, alignHorz="right", Text__bold=True)
        for m in (0, 12, 24, 36, 48):
            f.text(g, "%s_risk%d" % (name, m), "%d" % (t >= m).sum(), m / 48, y, size=8, alignHorz="centre")
    f.text(g, "risk", "Patients at risk", -0.03, -0.235, size=8, color=MUTED, alignHorz="right")
    f.add(g, "function", "half", function="0.5", Line__color=MUTED, Line__style="dashed", Line__width="0.7pt")
    return f


@figure
def meta_analysis_forest(Figure):
    f = Figure("meta_analysis_forest", 15, 10)
    studies = [("Aldana 2009", 0.71, 0.24), ("Brandt 2011", 0.92, 0.17), ("Chen 2012", 0.63, 0.29), ("Dubois 2014", 0.84, 0.11), ("Eriksen 2015", 1.12, 0.21), ("Fofana 2017", 0.77, 0.14),
               ("Garcia 2018", 0.58, 0.34), ("Haddad 2020", 0.81, 0.08), ("Ito 2022", 0.88, 0.12)]
    hr, se = np.array([s[1] for s in studies]), np.array([s[2] for s in studies])
    f.csv({"study": [s[0] for s in studies], "row": np.arange(len(studies), 0, -1.0), "ratio": hr, "+": hr * (np.exp(1.96 * se) - 1), "-": hr * (np.exp(-1.96 * se) - 1), "se": se})
    d = f.doc
    d.SetDataExpression("weight", "100/se**2/sum(1/se**2)", linked=True)
    d.SetVariable("log_ratio", "sum(log(ratio)/se**2)/sum(1/se**2)")
    d.SetVariable("log_error", "sqrt(1/sum(1/se**2))")
    for name, k in (("pooled", 0), ("pooled_low", -1.96), ("pooled_high", 1.96)):
        d.SetVariable(name, "exp(log_ratio %+g*log_error)" % k, format="%.2f")
    f.title("Nine trials, one answer", "Forest plot of a meta-analysis (invented trials). Squares grow with the weight of a trial")
    g = f.graph(margins=(3.6, 4.6, 2.3, 1.4))
    f.axes(g, "Hazard ratio with 95 % confidence interval", "", (0.28, 2.4), (-0.9, 9.7), dict(log=True, MajorTicks__manualTicks=[0.3, 0.5, 1, 2], MinorTicks__hide=True, TickLabels__format="%g"), dict(hide=True))
    f.doc.Add("rect", name="shade", autoadd=False, widget=g, positioning="axes", sizeMode="axes", xPos="[pooled]", yPos=[4.4], width="[pooled_high - pooled_low]", height=[10.6],
              Fill__hide=False, Fill__color=INDIGO, Fill__transparency=90, Border__hide=True, clip=True)
    f.add(g, "function", "none", function="1", variable="y", Line__color=INK, Line__width="0.8pt")
    f.add(g, "xy", "trials", xData="ratio", yData="row", marker="square", markerSize="2.6pt", scalePoints="sqrt(weight/8)", PlotLine__hide=True, MarkerFill__color=INDIGO, MarkerLine__hide=True,
          ErrorBarLine__color=INDIGO, ErrorBarLine__width="1.2pt")
    d.SetData("diamond_y", [0, 0.28, 0, -0.28])
    f.add(g, "polygon", "pooled", positioning="axes", xPos="[pooled_low, pooled, pooled_high, pooled]", yPos="diamond_y", Fill__hide=False, Fill__color=ROSE, Line__hide=True)
    for i, (name, *_ ) in enumerate(studies):
        y = (len(studies) - i + 0.9) / 10.6
        f.text(g, "study%d" % i, name, -0.33, y, size=9, alignVert="centre")
        f.text(g, "value%d" % i, r"%%{{ '%%.2f' %% DATA('ratio')[%d] }}%%" % i, 1.12, y, size=9, alignVert="centre", alignHorz="centre")
        f.text(g, "weight%d" % i, r"%%{{ '%%.0f' %% DATA('weight')[%d] }}%% %%" % i, 1.42, y, size=9, alignVert="centre", alignHorz="right")
    for name, text, x, align in (("h1", "Trial", -0.33, "left"), ("h2", "Ratio", 1.12, "centre"), ("h3", "Weight", 1.42, "right")):
        f.text(g, name, text, x, 1.03, size=9, alignHorz=align, Text__bold=True)
    f.text(g, "all", "All trials", -0.33, 0.9 / 10.6, size=9, color=ROSE, alignVert="centre", Text__bold=True)
    f.text(g, "all_value", r"%{{ pooled }}% (%{{ pooled_low }}%–%{{ pooled_high }}%)", 1.42, 0.9 / 10.6, size=9, color=ROSE, alignVert="centre", alignHorz="right", Text__bold=True)
    f.text(g, "better", "← favours treatment", 0.93, 9.95, True, 7.5, MUTED, alignHorz="right")
    f.text(g, "worse", "favours control →", 1.07, 9.95, True, 7.5, MUTED)
    return f


@figure
def morphometrics_raincloud(Figure):
    f = Figure("morphometrics_raincloud", 14, 11)
    r = rng(52)
    species = (("Lowland", 38.7, 2.6, 151, AMBER), ("Coastal", 47.6, 3.1, 123, TEAL), ("Alpine", 50.9, 3.3, 68, VIOLET))
    columns = {}
    for name, mean, sd, n, _ in species:
        v = r.normal(mean, sd, n)
        if name == "Coastal":
            v[:20] = r.normal(55.5, 1.3, 20)
        columns[name.lower()] = v
        h = 1.05
        y = np.linspace(28, 64, 145)
        k = np.exp(-0.5 * ((y[:, None] - v) / h) ** 2).sum(1) / n / h / np.sqrt(2 * np.pi)
        columns.setdefault("length", y)
        columns[name.lower() + "_density"] = k
        columns[name.lower() + "_jitter"] = r.uniform(-1, 1, n)
    f.csv(columns)
    f.title("Bill length in three populations of a bird", "Simulated birds: every measurement, its box plot and its distribution")
    g = f.graph(margins=(2.2, 0.6, 1.8, 1.3))
    f.axes(g, "Bill length (mm)", "", (28, 64), (0.45, 3.95), dict(grid=True), dict(hide=True))
    for i, (name, *_, n, color) in enumerate(species):
        low, base = name.lower(), 3 - i
        f.add(g, "xy", low + "_cloud", xData="length", yData="%g + 3.6*%s_density" % (base + 0.17, low), marker="none", PlotLine__color=color, PlotLine__width="1.2pt",
              FillBelow__hide=False, FillBelow__toData="%g + 0*length" % (base + 0.17), FillBelow__color=color, FillBelow__transparency=55)
        f.add(g, "xy", low + "_rain", xData=low, yData="%g + 0.09*%s_jitter" % (base - 0.2, low), PlotLine__hide=True, markerSize="1.5pt", MarkerFill__color=color, MarkerFill__transparency=40,
              MarkerLine__hide=True)
        f.add(g, "boxplot", low + "_box", values=(low,), posn=str(base + 0.04), direction="horizontal", fillfraction=0.13, Fill__color="white", Border__color=color, Border__width="1.3pt",
              Whisker__color=color, Whisker__width="1.3pt", meanmarker="none", outliersmarker="none")
        f.text(g, low + "_name", name, -0.02, (base + 0.05 - 0.45) / 3.5, size=10, color=color, alignHorz="right", Text__bold=True)
        f.text(g, low + "_n", r"\italic{n} = %d" % n, -0.02, (base - 0.1 - 0.45) / 3.5, size=8, color=MUTED, alignHorz="right")
    return f


@figure
def epidemic_variants(Figure):
    f = Figure("epidemic_variants", 15, 10.5)
    r = rng(61)
    days = np.arange(0, 7 * 78, 7)
    start = datetime.datetime(2021, 1, 4)
    names, colors = ("Original", "Alpha", "Delta", "Omicron"), ("#94a3b8", AMBER, TEAL, INDIGO)
    score = np.array([0 * days, 0.075 * (days - 60), 0.145 * (days - 145), 0.25 * (days - 243)], float)
    share = np.exp(score - score.max(0))
    share /= share.sum(0)
    cases = 900 + 5200 * np.exp(-((days - 95) / 32) ** 2) + 8200 * np.exp(-((days - 232) / 40) ** 2) + 34000 * np.exp(-((days - 386) / 28) ** 2) + 12500 * np.exp(-((days - 480) / 30) ** 2)
    cases *= np.exp(r.normal(0, 0.07, days.size))
    f.csv({"week (date)": [(start + datetime.timedelta(days=int(d))).strftime("%Y-%m-%d") for d in days], "cases": np.round(cases),
           **{n.lower(): share[i] for i, n in enumerate(names)}})
    f.title("Each wave has its variant", "Simulated epidemic: weekly cases, and the share of the variants among the samples")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=1, scaleRows=[1.25, 1], leftMargin="1.7cm", rightMargin="0.5cm", topMargin="1.9cm", bottomMargin="1cm", internalMargin="0.35cm")
    low, high = "2021-01-01", "2022-07-01"
    f.axis(grid, "x", "", low, high, mode="datetime", TickLabels__format="%VDb\\\\%VDY", MajorTicks__number=8)
    a, b = f.graph("cases", grid, (0, 0, 0, 0)), f.graph("shares", grid, (0, 0, 0, 0))
    f.axis(a, "y", "Cases a week (thousand)", 0, 40, datascale=0.001, grid=True)
    f.axis(b, "y", "Share", 0, 1, TickLabels__scale=100, TickLabels__format="%.0f%%", MajorTicks__number=3)
    f.add(a, "bar", "bars", lengths=tuple(n.lower() + "_cases" for n in names), posn="week", mode="stacked", barfill=0.9, BarFill__fills=[("solid", c, False) for c in colors],
          BarLine__lines=[("solid", "0.5pt", "black", True)] * 4)
    for n in names:
        f.doc.SetDataExpression(n.lower() + "_cases", n.lower() + "*cases", linked=True)
    f.add(b, "bar", "area", lengths=tuple(n.lower() for n in names), posn="week", mode="stacked-area", BarFill__fills=[("solid", c, False) for c in colors], BarLine__lines=[("solid", "0.8pt", "white", False)] * 4)
    for n, x in zip(names, (0.06, 0.25, 0.57, 0.84)):
        f.text(b, "name_" + n.lower(), n, x, 0.42, size=10, color="white", Text__bold=True, alignHorz="centre")
    return f


@figure
def expression_heatmap(Figure):
    f = Figure("expression_heatmap", 14.5, 12)
    r = rng(40)
    tissues = ["Brain", "Heart", "Muscle", "Liver", "Kidney", "Lung", "Spleen", "Skin"]
    genes = ["SYN1", "GFAP", "SNAP25", "MYH6", "TNNT2", "ACTA1", "CKM", "ALB", "APOA1", "CYP3A4", "UMOD", "AQP2", "SFTPC", "SFTPB", "CD19", "PTPRC", "KRT10", "LOR"]
    where = [(0,), (0,), (0,), (1,), (1, 2), (2,), (2, 1), (3,), (3,), (3,), (4,), (4,), (5,), (5,), (6,), (6, 5), (7,), (7,)]
    v = r.normal(-0.7, 0.35, (len(genes), len(tissues)))
    for i, k in enumerate(where):
        for order, t in enumerate(k):
            v[i, t] = (2.4 if order == 0 else 1.2) + r.normal(0, 0.25)
    f.grid2d("z", v[::-1], (0.5, len(tissues) + 0.5), (0.5, len(genes) + 0.5), digits=3)
    f.csv({"tissue": tissues, "tissue_at": np.arange(1, 9), "mean": v.mean(0)}, "-tissues")
    f.csv({"gene": genes[::-1], "gene_at": np.arange(1, 19), "peak": v.max(1)[::-1]}, "-genes")
    f.colormap("teal_rose", ["#0f766e", "#5eead4", "#f8fafc", "#fda4af", "#be123c"])
    f.title("Every tissue has its genes", "Expression of marker genes as z scores (simulated), with the highest value of each gene")
    g = f.graph(margins=(1.9, 6.2, 1.9, 1.3))
    label = dict(mode="labels", MajorTicks__hide=True, MinorTicks__hide=True, Line__hide=True)
    f.axes(g, "", "", (0.5, 8.5), (0.5, 18.5), dict(label, TickLabels__rotate="45"), dict(label, TickLabels__italic=True, TickLabels__size="8pt"))
    f.add(g, "image", "map", data="z", colorMap="teal_rose", min=-3, max=3, drawMode="rectangles")
    f.add(g, "xy", "tissues", xData="tissue_at", yData="0*tissue_at - 5", labels="tissue", hide=False, PlotLine__hide=True, marker="none", Label__hide=True)
    f.add(g, "xy", "genes", xData="0*gene_at - 5", yData="gene_at", labels="gene", PlotLine__hide=True, marker="none", Label__hide=True)
    f.colorbar(g, "map", "z score", horzPosn="manual", horzManual=1.7, fullLength=False, height="4cm", vertPosn="top")
    h = f.graph("peaks", margins=(8.6, 3.0, 1.9, 1.3))
    f.axes(h, "Peak", "", (0, 3), (0.5, 18.5), dict(MajorTicks__number=4, grid=True), dict(hide=True, match="../../graph1/y"))
    f.add(h, "bar", "bars", lengths=("peak",), posn="gene_at", direction="horizontal", barfill=0.62, BarFill__fills=[("solid", "#fb7185", False)], BarLine__lines=[("solid", "0.5pt", "black", True)])
    return f
