# SPDX-License-Identifier: GPL-3.0-or-later
"""Astronomy and particle physics."""

import numpy as np

from common import *


@figure
def star_cluster_hr_diagram(Figure):
    f = Figure("star_cluster_hr_diagram", 13, 13, dark=True)
    r = rng(4)
    # an old open cluster: main sequence up to a turn-off, then giants
    n = 1500
    mass = 0.25 * (1 - r.random(n) * (1 - (0.25 / 1.62) ** 1.1)) ** (-1 / 1.1)
    lum = np.where(mass < 0.43, 0.23 * mass ** 2.3, mass ** 4)
    radius = np.where(mass < 1, mass ** 0.8, mass ** 0.57)
    temp = 5772 * (lum / radius ** 2) ** 0.25
    binary = r.random(n) < 0.22
    lum = lum * np.where(binary, 1 + r.random(n) ** 0.4, 1)
    t = r.random(150)
    glum = 10 ** (0.75 + 2.1 * t ** 1.7)
    gtemp = 5250 - 1500 * t ** 0.8
    early = r.random(70)
    slum, stemp = 10 ** (0.83 + 0.06 * np.sin(4 * early)), 6900 - 1700 * early
    clump = 45
    clum, ctemp = 10 ** r.normal(1.72, 0.04, clump), r.normal(4800, 45, clump)
    wtemp = 10 ** r.uniform(3.8, 4.45, 45)
    wlum = 4 * np.pi * (0.0125 * 6.957e8) ** 2 * 5.67e-8 * wtemp ** 4 / 3.828e26
    temp = np.concatenate([temp, gtemp, stemp, ctemp, wtemp]) * 10 ** r.normal(0, 0.006, n + 310)
    lum = np.concatenate([lum, glum, slum, clum, wlum]) * 10 ** r.normal(0, 0.03, n + 310)
    f.csv({"temperature": temp, "luminosity": lum})
    f.colormap("starlight", ["#ff5a36", "#ff9d5c", "#ffd9a0", "#fff4e8", "#cfdcff", "#8fb2ff"])
    g = f.graph(margins=(1.6, 0.6, 2.4, 1.4))
    f.title("Hertzsprung–Russell diagram of an old star cluster",
            "Simulated cluster of 1810 stars. Dashed lines: stars of equal radius")
    f.axes(g, "Effective temperature (K)", r"Luminosity (\italic{L}_{☉})", (28000, 2900), (2e-4, 1e3),
           dict(log=True, MajorTicks__manualTicks=[3000, 5000, 10000, 20000], TickLabels__format="%'d",
                MinorTicks__hide=True),
           dict(log=True, MinorTicks__hide=True))
    f.doc.SetFunction("equal_radius", "R**2*(x/5772)**4", params={"R": 1})
    for name, radius, x, y in (("dwarf", 0.01, 13500, 8e-4), ("sun", 1, 24000, 420), ("giant", 10, 3900, 26)):
        f.add(g, "function", "radius_" + name, function="equal_radius(x, R=%g)" % radius, Line__color="#475a86",
              Line__style="dashed", Line__width="0.6pt")
        f.text(g, "label_" + name, r"%g \italic{R}_{☉}" % radius, x, y, True, 7.5, "#8ea0cc", angle=27)
    f.add(g, "xy", "stars", xData="temperature", yData="luminosity", PlotLine__hide=True, markerSize="1.3pt",
          Color__points="log10(temperature)", Color__min=3.5, Color__max=4.15, MarkerFill__colorMap="starlight",
          MarkerFill__transparency=15, MarkerLine__hide=True,
          scalePoints="clip(1+0.35*log10(luminosity+1), 0.8, 2)")
    for name, text, x, y in (("ms", "Main sequence", 4450, 0.55), ("rgb", "Red giants", 4050, 380),
                             ("wd", "White dwarfs", 12200, 3.6e-3), ("to", "Turn-off", 8300, 10)):
        f.text(g, "name_" + name, text, x, y, True, 8.5, "#f1f5f9",
               alignHorz="right" if name in ("to", "rgb") else "left")
    f.axis(g, "xspectral", "", kind="axis-function", linked=True, linkedaxis="x", function="x",
           otherPosition=1, reflect=True, mode="numeric", log=True, MinorTicks__hide=True,
           MajorTicks__manualTicks=[3700, 5200, 6000, 7500, 10000], TickLabels__hide=True)
    for name, t in (("M", 3300), ("K", 4400), ("G", 5600), ("F", 6700), ("A", 8600), ("B", 16500)):
        f.text(g, "class_" + name, name, t, 1180, True, 8.5, alignHorz="centre")
    return f


@figure
def exoplanet_transit(Figure):
    f = Figure("exoplanet_transit", 14, 11)
    r = rng(12)
    t = np.linspace(-3.2, 3.2, 320)

    def transit(t, depth=0.0105, half=1.45, edge=0.17, u=0.35):
        z = np.abs(t) / half
        mu = np.sqrt(np.clip(1 - np.clip(z, 0, 1) ** 2 * 0.92, 0, 1))
        limb = (1 - u * (1 - mu)) / (1 - u / 3)
        return 1 - depth * limb / (1 + np.exp((np.abs(t) - half) / (edge / 3)))

    sigma = 0.0011
    flux = transit(t) + r.normal(0, sigma, t.size)
    f.csv({"time": t, "flux": 100 * flux, "+-": np.full(t.size, 100 * sigma)}, digits=6)
    fine = np.linspace(-3.2, 3.2, 500)
    f.csv({"model_time": fine, "model": 100 * transit(fine)}, "-model", digits=6)
    d = f.doc
    d.SetVariable("star_radius", 0.79, kind="number")
    d.AddOperation("inside", "Filter", {"expr": "abs(time) < 1.1", "datasets": ["flux"]})
    d.AddOperation("outside", "Filter", {"expr": "abs(time) > 1.9", "datasets": ["flux"]})
    d.AddOperation("low", "Statistics", {"data": "inside.flux", "weighted": True})
    d.AddOperation("high", "Statistics", {"data": "outside.flux", "weighted": True})
    d.SetVariable("depth", "high.mean - low.mean", format="%.2f")
    d.DatasetPlugin("RebinXY", {"ds_x": "time", "ds_y": "flux", "binsize": 10, "mode": "average",
                                "ds_xout": "binned_time", "ds_yout": "binned_flux"})
    f.title("A hot Jupiter crosses its star", "Simulated photometry folded on the orbital period")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=1, scaleRows=[3, 1], leftMargin="1.7cm", rightMargin="0.5cm",
                 topMargin="1.6cm", bottomMargin="1.3cm", internalMargin="0.25cm")
    a = f.graph("light", grid, (0, 0, 0, 0))
    f.axes(a, "", "Relative flux (%)", (-3.2, 3.2), (98.2, 100.4), dict(TickLabels__hide=True), dict(grid=True))
    f.add(a, "rect", "duration", xPos=[0], yPos=[99.5], width=[2.9], height=[2], positioning="axes", sizeMode="axes",
          Fill__color=SKY, Fill__transparency=91, Fill__hide=False, Border__hide=True, clip=True)
    f.add(a, "xy", "raw", xData="time", yData="flux", PlotLine__hide=True, markerSize="1.4pt", MarkerFill__color="#94a3b8",
          MarkerFill__transparency=40, MarkerLine__hide=True, errorStyle="none", key="Single")
    f.add(a, "xy", "model", xData="model_time", yData="model", marker="none", PlotLine__color=ROSE, PlotLine__width="1.6pt",
          key="Model")
    f.add(a, "xy", "binned", xData="binned_time", yData="binned_flux", PlotLine__hide=True, markerSize="3pt",
          MarkerFill__color=INDIGO, MarkerLine__color="white", MarkerLine__width="0.7pt", ErrorBarLine__color=INDIGO,
          key="Average")
    f.text(a, "depth", r"Depth %{{ depth }}% %\\\italic{R}_{p}/\italic{R}_{★} = %{{ '%.3f' % sqrt(depth/100) }}%", 0, 99.55, True,
           alignHorz="centre", alignVert="centre")
    f.key(a, vertPosn="bottom", horzPosn="centre", columns=3, Text__size="8pt", keyLength="0.6cm")
    b = f.graph("rest", grid, (0, 0, 0, 0))
    f.axes(b, "Time from mid-transit (h)", "O − C (%)", (-3.2, 3.2), (-0.45, 0.45), None, dict(grid=True, MajorTicks__number=3))
    f.add(b, "xy", "residual", xData="time", yData="flux - interp(time, model_time, model)", PlotLine__hide=True, markerSize="1.2pt",
          MarkerFill__color="#94a3b8", MarkerLine__hide=True, errorStyle="none")
    f.add(b, "function", "zero", function="0", Line__color=ROSE, Line__width="1.2pt")
    return f


@figure
def galaxy_rotation_curve(Figure):
    f = Figure("galaxy_rotation_curve", 14, 10)
    r = rng(8)
    x = np.linspace(0.6, 25, 34)

    def halo(R): return 165 * np.sqrt(1 - 5.0 / R * np.arctan(R / 5.0))
    def disc(R): return 250 * np.sqrt(R / 3.4) * np.exp(-R / 8.6) / 1.46
    def bulge(R): return 118 * np.sqrt(R) / (R + 0.7)
    v = np.sqrt(halo(x) ** 2 + disc(x) ** 2 + bulge(x) ** 2)
    e = 4 + 5 * r.random(x.size)
    f.csv({"radius": x, "velocity": v + r.normal(0, 1, x.size) * e, "+-": e})
    d = f.doc
    d.SetFunction("halo", "165*sqrt(1 - 5/x*arctan(x/5))")
    d.SetFunction("disc", "250/1.46*sqrt(x/3.4)*exp(-x/8.6)")
    d.SetFunction("bulge", "118*sqrt(x)/(x + 0.7)")
    d.SetFunction("total", "sqrt(halo(x)**2 + disc(x)**2 + bulge(x)**2)")
    d.SetFunction("visible", "sqrt(disc(x)**2 + bulge(x)**2)")
    f.title("Stars alone cannot hold a spiral galaxy together", "Rotation curve of a simulated galaxy, with the parts of its mass model")
    g = f.graph(margins=(1.6, 0.5, 1.7, 1.3))
    f.axes(g, "Distance from the centre (kpc)", r"Rotation speed (km s^{−1})", (0, 25), (0, 190), None, dict(grid=True))
    common = dict(min=0.05, max=25, steps=300)
    f.add(g, "function", "f_halo", function="halo(x)", Line__color=VIOLET, Line__width="1.4pt", FillBelow__hide=False,
          FillBelow__color=VIOLET, FillBelow__gradient="vertical", FillBelow__gradientColor="white", FillBelow__transparency=72, **common)
    f.add(g, "function", "f_visible", function="visible(x)", Line__color=INK, Line__style="dashed", Line__width="1.1pt", **common)
    f.add(g, "function", "f_disc", function="disc(x)", Line__color=SKY, Line__width="1.4pt", **common)
    f.add(g, "function", "f_bulge", function="bulge(x)", Line__color=AMBER, Line__width="1.4pt", **common)
    f.add(g, "function", "f_total", function="total(x)", Line__color=ROSE, Line__width="2.2pt", **common)
    f.add(g, "xy", "observed", xData="radius", yData="velocity", PlotLine__hide=True, markerSize="2.7pt", MarkerFill__color="white",
          MarkerLine__color=INK, MarkerLine__width="0.9pt", ErrorBarLine__color=INK, errorStyle="bar")
    for name, text, x0, y0, c in (("t", "Observed speed and its model", 8.5, 172, ROSE), ("h", "Dark halo", 13.2, 114, VIOLET),
                                  ("v", "Stars and gas", 17.3, 64, INK), ("d", "Disc", 5.2, 101, SKY), ("b", "Bulge", 18, 14, AMBER)):
        f.text(g, "name_" + name, text, x0, y0, True, 8.5, c, Text__bold=True)
    return f


@figure
def supernova_hubble_diagram(Figure):
    f = Figure("supernova_hubble_diagram", 14, 11)
    r = rng(3)
    z = np.sort(np.concatenate([10 ** r.uniform(-1.9, -0.9, 90), r.uniform(0.1, 0.8, 190), r.uniform(0.7, 1.6, 34)]))

    def modulus(z, om, ol, h0=70):
        out = []
        for one in np.atleast_1d(z):
            s = np.linspace(0, one, 200)
            e = 1 / np.sqrt(om * (1 + s) ** 3 + (1 - om - ol) * (1 + s) ** 2 + ol)
            chi, k = np.sum((e[1:] + e[:-1]) / 2 * np.diff(s)), 1 - om - ol
            chi = np.sinh(np.sqrt(k) * chi) / np.sqrt(k) if k > 1e-9 else chi
            out.append(5 * np.log10((1 + one) * chi * 299792.458 / h0) + 25)
        return np.array(out)

    err = 0.1 + 0.06 * r.random(z.size) + 0.07 * z
    f.csv({"z": z, "mu": modulus(z, 0.3, 0.7) + r.normal(0, 1, z.size) * err, "+-": err,
           "survey": np.where(z < 0.1, "nearby", np.where(z < 0.75, "ground", "space")).tolist()})
    zz = np.geomspace(0.01, 2, 160)
    f.csv({"model/z": zz, "model/dark_energy": modulus(zz, 0.3, 0.7), "model/open": modulus(zz, 0.3, 0),
           "model/matter_only": modulus(zz, 1, 0)}, "-models", digits=6)
    d = f.doc
    f.title("Distant supernovae are fainter than a universe of matter allows", "Hubble diagram of 314 simulated type Ia supernovae")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=1, scaleRows=[2, 1.15], leftMargin="1.7cm", rightMargin="0.5cm",
                 topMargin="1.6cm", bottomMargin="1.3cm", internalMargin="0.25cm")
    a = f.graph("diagram", grid, (0, 0, 0, 0))
    ticks = dict(log=True, MajorTicks__manualTicks=[0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2], MinorTicks__hide=True, TickLabels__format="%g")
    f.axes(a, "", "Distance modulus (mag)", (0.01, 2), (32.5, 47), dict(ticks, TickLabels__hide=True), dict(grid=True))
    b = f.graph("difference", grid, (0, 0, 0, 0))
    f.axes(b, "Redshift", "Δ from empty model", (0.01, 2), (-1.15, 0.85), ticks, dict(grid=True, MajorTicks__number=4))
    models = (("dark_energy", ROSE, "solid", "30 % matter, 70 % dark energy"), ("open", SKY, "dashed", "30 % matter only"),
              ("matter_only", MUTED, "dash-dot", "100 % matter"))
    for i, (survey, color, text) in enumerate((("nearby", TEAL, "Nearby"), ("ground", INDIGO, "Ground-based"), ("space", AMBER, "Space telescope"))):
        look = dict(PlotLine__hide=True, MarkerFill__color=color, MarkerLine__color="white", MarkerLine__width="0.3pt", markerSize="2.1pt",
                    ErrorBarLine__color=color, ErrorBarLine__transparency=55, ErrorBarLine__width="0.5pt", errorStyle="bar")
        d.AddOperation(survey, "Filter", {"expr": {"nearby": "z < 0.1", "ground": "(z >= 0.1) & (z < 0.75)", "space": "z >= 0.75"}[survey],
                                          "datasets": ["z", "mu"]})
        f.add(a, "xy", "sn_" + survey, xData=survey + ".z", yData=survey + ".mu", key=text, **look)
        f.add(b, "xy", "sn_" + survey, xData=survey + ".z", yData="%s.mu - interp(%s.z, model.z, model.open)" % (survey, survey), **look)
    for name, color, style, text in models:
        line = dict(marker="none", PlotLine__color=color, PlotLine__style=style, PlotLine__width="1.5pt")
        f.add(a, "xy", "m_" + name, xData="model/z", yData="model/" + name, key=text, **line)
        f.add(b, "xy", "m_" + name, xData="model/z", yData="model.%s - model.open" % name, **line)
    f.key(a, horzPosn="left", vertPosn="top", Text__size="8pt")
    return f


@figure
def four_lepton_resonance(Figure):
    f = Figure("four_lepton_resonance", 13, 12)
    r = rng(21)
    low, high, bins = 70, 170, 50
    edges = np.linspace(low, high, bins + 1)
    mid = (edges[1:] + edges[:-1]) / 2
    zpeak = 5200 / ((mid - 91.2) ** 2 + 2.6 ** 2)
    parts = {"zz": zpeak * 0.42 + 9.5 / (1 + np.exp(-(mid - 182) / 14)) + 5.5,
             "fake": 16 * np.exp(-(mid - 70) / 38) + 1.2, "rare": 2.4 + 1.8 * np.exp(-((mid - 140) / 40) ** 2)}
    signal = 27 * np.exp(-0.5 * ((mid - 125.1) / 2.2) ** 2)
    data = r.poisson(sum(parts.values()) + signal).astype(float)
    f.csv({"mass": mid, "zz": parts["zz"], "rare": parts["rare"], "fake": parts["fake"], "signal": signal, "data": data, "+-": np.sqrt(np.maximum(data, 1))})
    f.title("A new resonance above the known background", "Simulated four-lepton events, 2 GeV bins")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=1, scaleRows=[3, 1], leftMargin="1.6cm", rightMargin="0.5cm",
                 topMargin="1.6cm", bottomMargin="1.3cm", internalMargin="0.2cm")
    a = f.graph("spectrum", grid, (0, 0, 0, 0))
    f.axes(a, "", "Events / 2 GeV", (70, 170), (0, 60), dict(TickLabels__hide=True), dict(grid=True))
    fills = [("solid", "#fcd34d", False), ("solid", "#5eead4", False), ("solid", "#818cf8", False), ("solid", ROSE, False)]
    f.add(a, "bar", "expected", lengths=("fake", "rare", "zz", "signal"), posn="mass", mode="stacked", barfill=1.0,
          keys=("Misidentified leptons", "Rare processes", r"\italic{ZZ}, \italic{Z} + γ*", r"Signal, \italic{m} = 125 GeV"), keyOrder="reversed",
          BarFill__fills=fills, BarLine__lines=[("solid", "0.3pt", c[1], False) for c in fills], errorstyle="none")
    f.add(a, "xy", "observed", xData="mass", yData="data", PlotLine__hide=True, markerSize="2.2pt", MarkerFill__color=INK, MarkerLine__hide=True,
          ErrorBarLine__color=INK, ErrorBarLine__width="0.8pt", key="Observed")
    f.text(a, "z", r"\italic{Z}", 91.2, 56, True, 8, "white", alignHorz="centre")
    f.key(a, Text__size="8.5pt")
    f.add(a, "line", "arrow", mode="point-to-point", positioning="axes", xPos=[125], yPos=[54], xPos2=[125], yPos2=[46], arrowright="arrow",
          arrowSize="3pt", Line__color=ROSE, Line__width="1.2pt", Fill__color=ROSE)
    b = f.graph("excess", grid, (0, 0, 0, 0))
    f.axes(b, "Invariant mass of four leptons (GeV)", r"Excess (σ)", (70, 170), (-4, 8), None, dict(grid=True, MajorTicks__number=4))
    f.doc.SetDataExpression("excess", "(data - fake - rare - zz)/sqrt(fake + rare + zz)", linked=True)
    f.add(b, "bar", "pull", lengths=("excess",), posn="mass", barfill=0.8, errorstyle="none",
          BarFill__fills=[("solid", "#94a3b8", False)], BarLine__lines=[("solid", "0.5pt", "black", True)])
    f.add(b, "function", "zero", function="0", Line__color=INK, Line__width="0.6pt")
    return f
