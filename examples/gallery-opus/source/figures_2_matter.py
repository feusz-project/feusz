# SPDX-License-Identifier: GPL-3.0-or-later
"""Physics of matter, materials and photonics."""

import numpy as np

from common import *


@figure
def hydrogen_orbitals(Figure):
    f = Figure("hydrogen_orbitals", 14, 14.6, dark=True)
    f.colormap("glow", ["#0b1020", "#2a1560", "#7a1fa2", "#e0457b", "#ff9f5a", "#fff3c4"])
    d = f.doc
    n = 121
    axis = np.linspace(-1, 1, n)
    f.title("Electron clouds of the hydrogen atom", "Probability density in the plane y = 0, with contours at 5, 20 and 60 % of the largest value")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=2, leftMargin="0.5cm", rightMargin="0.5cm", topMargin="1.7cm",
                 bottomMargin="0.4cm", internalMargin="0.25cm")
    X, Z = np.meshgrid(axis, axis)
    for name, title, size, psi in (
            ("s2", r"2\italic{s}", 11, lambda x, z, r: (2 - r) * np.exp(-r / 2)),
            ("p3", r"3\italic{p}_{\italic{z}}", 20, lambda x, z, r: (6 - r) * z * np.exp(-r / 3)),
            ("d3", r"3\italic{d}_{\italic{z}^2}", 22, lambda x, z, r: (3 * z ** 2 - r ** 2) * np.exp(-r / 3)),
            ("f4", r"4\italic{f}_{\italic{xz}^2}", 34, lambda x, z, r: x * (5 * z ** 2 - r ** 2) * np.exp(-r / 4))):
        x, z = X * size, Z * size
        p = psi(x, z, np.hypot(x, z)) ** 2
        f.grid2d(name, p / p.max(), (-size, size), (-size, size), "-" + name, digits=3)
        g = f.graph(name, grid, (0, 0, 0, 0), aspect=1.0)
        f.axes(g, "", "", (-size, size), (-size, size), dict(hide=True), dict(hide=True))
        f.add(g, "image", "density", data=name, colorMap="glow", colorScaling="sqrt", min=0, max=1, drawMode="resample-smooth")
        f.add(g, "contour", "levels", data=name, scaling="manual", manualLevels=[0.05, 0.2, 0.6], numLevels=3, ContourLabels__hide=True,
              Lines__lines=[("solid", "0.5pt", "#ffffff66", False)], SubLines__hide=True)
        f.text(g, "name", title, 0.05, 0.94, size=13, color="white", alignVert="top")
        bar = {11: 5, 20: 10, 22: 10, 34: 20}[size]
        f.add(g, "line", "scale", mode="point-to-point", positioning="axes", xPos=[size * 0.9 - bar], yPos=[-size * 0.88],
              xPos2=[size * 0.9], yPos2=[-size * 0.88], Line__color="white", Line__width="1.5pt")
        f.text(g, "scale_text", r"%d \italic{a}_{0}" % bar, size * 0.9 - bar / 2, -size * 0.84, True, 8, "white", alignHorz="centre")
    return f


@figure
def graphene_band_structure(Figure):
    f = Figure("graphene_band_structure", 15, 10)
    t, tp = 2.8, 0.1
    a = 1.42
    K = np.array([4 * np.pi / (3 * np.sqrt(3) * a), 0])
    M = np.array([np.pi / (np.sqrt(3) * a), np.pi / (3 * a)])
    path = [np.zeros(2), K, M, np.zeros(2)]
    pts, dist, ticks = [], [], [0]
    for p, q in zip(path, path[1:]):
        s = np.linspace(0, 1, 90)[:, None]
        pts.append(p + (q - p) * s)
        dist.append(ticks[-1] + s[:, 0] * np.linalg.norm(q - p))
        ticks.append(dist[-1][-1])

    def bands(k):
        kx, ky = k[..., 0], k[..., 1]
        g = 2 * np.cos(np.sqrt(3) * kx * a) + 4 * np.cos(np.sqrt(3) / 2 * kx * a) * np.cos(1.5 * ky * a)
        root = np.sqrt(np.clip(3 + g, 0, None))
        # (from the energy where the bands touch)
        return t * root - tp * (g + 3), -t * root - tp * (g + 3)

    k, s = np.concatenate(pts), np.concatenate(dist)
    up, down = bands(k)
    f.csv({"k": s, "conduction": up, "valence": down})
    r = np.random.default_rng(1)
    u = r.random((400000, 2))
    b1, b2 = 2 * np.pi / (3 * a) * np.array([np.sqrt(3), 1]), 2 * np.pi / (3 * a) * np.array([-np.sqrt(3), 1])
    e = np.concatenate(bands(u[:, :1] * b1 + u[:, 1:] * b2))
    h, edges = np.histogram(e, 150, (-11, 11))
    f.csv({"energy": (edges[1:] + edges[:-1]) / 2, "states": h / 400000 / (edges[1] - edges[0])}, "-dos")
    f.title("Graphene: bands that touch in a point", "Tight-binding bands along Γ–K–M–Γ and the density of states")
    grid = f.add(f.page, "grid", "grid1", rows=1, columns=2, scaleCols=[2.6, 1], leftMargin="1.6cm", rightMargin="0.5cm",
                 topMargin="1.7cm", bottomMargin="1.3cm", internalMargin="0.3cm")
    g = f.graph("bands", grid, (0, 0, 0, 0))
    ylim = (-10.5, 9)
    f.axes(g, "", "Energy (eV)", (0, ticks[-1]), ylim, dict(TickLabels__hide=True, MajorTicks__manualTicks=ticks, MinorTicks__hide=True, grid=True))
    for i, name in enumerate(("Γ", "K", "M", "Γ")):
        f.text(g, "point%d" % i, name, ticks[i], ylim[0] - 1.3, True, 10, alignHorz="centre")
    for name, color, gradient in (("valence", INDIGO, "bottom"), ("conduction", ROSE, "top")):
        f.add(g, "xy", name, xData="k", yData=name, marker="none", PlotLine__color=color, PlotLine__width="2pt")
    f.add(g, "function", "fermi", function="0", Line__color=MUTED, Line__style="dashed")
    f.text(g, "fermi_text", r"\italic{E}_{F}", 0.05, 0.25, True, 9, MUTED)
    f.text(g, "cone", "Dirac point", ticks[1] + 0.12, 0.35, True, 8.5)
    f.text(g, "pi", "π*", 0.45, 7.7, True, 10, ROSE)
    f.text(g, "pi0", "π", 0.45, -6.2, True, 10, INDIGO)
    b = f.graph("dos", grid, (0, 0, 0, 0))
    f.axes(b, r"States (eV^{−1})", "", (0, 0.36), ylim, dict(MajorTicks__number=3), dict(TickLabels__hide=True))
    f.doc.AddOperation("filled", "Filter", {"expr": "energy <= 0.05", "datasets": ["energy", "states"]})
    f.add(b, "xy", "all", xData="states", yData="energy", marker="none", PlotLine__color=ROSE, PlotLine__width="1.2pt", FillBelow__hide=False,
          FillBelow__fillto="left", FillBelow__color=ROSE, FillBelow__transparency=80)
    f.add(b, "xy", "occupied", xData="filled/states", yData="filled/energy", marker="none", PlotLine__color=INDIGO, PlotLine__width="1.2pt",
          FillBelow__hide=False, FillBelow__fillto="left", FillBelow__color=INDIGO, FillBelow__transparency=55)
    f.text(b, "filled", "filled", 0.03, -3.2, True, 8.5, INDIGO)
    f.text(b, "empty", "empty", 0.03, 5.6, True, 8.5, ROSE)
    return f


@figure
def dirac_cones_3d(Figure):
    f = Figure("dirac_cones_3d", 13, 12.5, dark=True)
    f.colormap("cones", ["#22d3ee", "#3b82f6", "#312e81", "#1e1b4b", "#7e22ce", "#ec4899", "#fdba74"])
    d = f.doc
    d.SetVariable("hopping", 2.8, format="%.1f")
    d.SetFunction("structure", "sqrt(abs(3 + 2*cos(sqrt(3)*x) + 4*cos(sqrt(3)/2*x)*cos(1.5*y)))", over=["x", "y"])
    f.title("Energy surfaces of graphene", r"Both bands are functions in the document: \italic{E} = ± \italic{t} |\italic{f}(\italic{k})|, \italic{t} = %{{ hopping }}% eV")
    scene = f.add(f.page, "scene3d", "scene3d1", xRotation=-72, yRotation=28, zRotation=0, distance=6, leftMargin="0.2cm",
                  rightMargin="0.2cm", topMargin="1.2cm", bottomMargin="0cm", Lighting1__x=2, Lighting1__y=3, Lighting1__z=-3, Lighting1__intensity=85,
                  rendermode="painters")
    g = f.add(scene, "graph3d", "graph3d1")
    style = dict(autoMirror=False, Line__color="#475a86", MajorTicks__color="#475a86", MinorTicks__hide=True, GridLines__hide=False, GridLines__color="#1c2747",
                 TickLabels__size="7.5pt", Label__size="9pt", TickLabels__color=PALE)
    for name, label, lim in (("x", r"\italic{k}_{x} (1/\italic{a})", (-3.2, 3.2)), ("y", r"\italic{k}_{y} (1/\italic{a})", (-3.2, 3.2)), ("z", "Energy (eV)", (-9, 9))):
        f.add(g, "axis3d", name, direction=name, label=label, min=lim[0], max=lim[1], **style)
    for name, sign in (("upper", ""), ("lower", "-")):
        f.add(g, "function3d", name, mode="z=fn(x,y)", fnz=sign + "hopping*structure(x, y)", fncolor="(%shopping*structure(x, y) + 8.4)/16.8" % sign,
              surfacesteps=64, Surface__colorMap="cones", Surface__reflectivity=25, GridLine__hide=True, Line__hide=True)
    return f


@figure
def xps_peak_fit(Figure):
    f = Figure("xps_peak_fit", 14, 11)
    r = rng(17)
    x = np.arange(281.5, 293.01, 0.08)

    def gauss(x, c, h, w): return h * np.exp(-4 * np.log(2) * ((x - c) / w) ** 2)
    y = 900 + 26 * (x - 281.5) + gauss(x, 284.8, 9800, 1.15) + gauss(x, 286.4, 4300, 1.3) + gauss(x, 288.7, 2650, 1.35)
    y = r.poisson(y).astype(float)
    f.csv({"energy": x, "counts": y, "+-": np.sqrt(y)}, digits=6)
    d = f.doc
    d.AddOperation("carbon", "Fit peaks", {"x": "energy", "y": "counts", "peaks": 3, "shape": "gaussian", "baseline": "line"})
    d.RunOperation("carbon")
    f.title("Which bonds does the surface have?", "C 1s photoelectron spectrum of a polyester film (simulated), with three fitted peaks")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=1, scaleRows=[4, 1], leftMargin="1.7cm", rightMargin="0.5cm", topMargin="1.7cm",
                 bottomMargin="1.3cm", internalMargin="0.2cm")
    a = f.graph("spectrum", grid, (0, 0, 0, 0))
    f.axes(a, "", r"Intensity (10^{3} counts)", (293, 281.5), (0, 14200), dict(TickLabels__hide=True), dict(TickLabels__scale=0.001))
    for i, (color, name, dx) in enumerate(((SKY, "C–C, C–H", 0.62), (TEAL, "C–O", 0.35), (VIOLET, "O–C=O", 0.35)), 1):
        base = "carbon.b0 + carbon.b1*energy"
        f.add(a, "xy", "peak%d" % i, xData="energy", yData="%s + carbon.h%d*exp(-4*log(2)*((energy - carbon.x%d)/carbon.w%d)**2)" % (base, i, i, i),
              marker="none", PlotLine__color=color, PlotLine__width="1pt", FillBelow__hide=False, FillBelow__toData=base, FillBelow__color=color,
              FillBelow__transparency=72)
        f.doc.SetVariable("share%d" % i, "100*carbon.area%d/(carbon.area1 + carbon.area2 + carbon.area3)" % i, format="%.0f")
    f.add(a, "xy", "measured", xData="energy", yData="counts", PlotLine__hide=True, markerSize="1.7pt", MarkerFill__color="white", MarkerLine__color=MUTED,
          MarkerLine__width="0.6pt", errorStyle="none")
    f.add(a, "function", "sum", function="carbon.model", steps=500, Line__color=ROSE, Line__width="1.8pt")
    for i, x0, y0, c, name in ((1, 284.8, 11500, SKY, "C–C, C–H"), (2, 286.75, 6400, TEAL, "C–O"), (3, 288.7, 4500, VIOLET, "O–C=O")):
        f.text(a, "text%d" % i, r"\bold{%s}\\%%{{ '%%.1f' %% carbon.x%d }}%% eV\\%%{{ '%%.0f' %% share%d }}%% %%" % (name, i, i), x0, y0, True, 8.5, c, alignHorz="centre")
    b = f.graph("rest", grid, (0, 0, 0, 0))
    f.axes(b, "Binding energy (eV)", "Rest (σ)", (293, 281.5), (-4, 4), None, dict(MajorTicks__manualTicks=[-3, 0, 3], MinorTicks__hide=True, grid=True))
    f.add(b, "xy", "residual", xData="energy", yData="carbon.residuals/sqrt(counts)", errorStyle="none", marker="none", PlotLine__color=ROSE, PlotLine__width="0.8pt")
    return f


@figure
def xray_diffraction(Figure):
    f = Figure("xray_diffraction", 15, 10)
    r = rng(5)
    x = np.arange(20, 90, 0.05)
    lam, a = 1.5406, 5.4116  # CeO2, fluorite structure
    lines = {(1, 1, 1): 100, (2, 0, 0): 27, (2, 2, 0): 46, (3, 1, 1): 34, (2, 2, 2): 6, (4, 0, 0): 6, (3, 3, 1): 11, (4, 2, 0): 7, (4, 2, 2): 9}
    pos = {hkl: 2 * np.degrees(np.arcsin(lam * np.sqrt(sum(i * i for i in hkl)) / 2 / a)) for hkl in lines}
    columns = {"angle": x}
    for name, width in (("fired_400", 1.7), ("fired_600", 0.8), ("fired_900", 0.22)):
        y = 60 + 90 * np.exp(-(x - 20) / 18)
        for hkl, i in lines.items():
            w = np.hypot(width, 0.09) / np.cos(np.radians(pos[hkl] / 2))
            y = y + 5.2 * i * (0.75 / np.hypot(w, 0.25)) / (1 + 4 * ((x - pos[hkl]) / w) ** 2)
        columns[name] = r.poisson(y).astype(float)
    f.csv(columns)
    f.csv({"line/angle": list(pos.values()), "line/hkl": ["(%d%d%d)" % h for h in lines]}, "-reference")
    d = f.doc
    d.AddOperation("sharp", "Smooth", {"x": "angle", "y": "fired_900", "points": 5, "degree": 2})
    d.AddOperation("top", "Peaks", {"x": "angle", "y": "sharp.y", "prominence": 110})
    f.title("Heating makes the crystals grow", "Diffraction of ceria (CeO_{2}) powder, simulated for three firing temperatures")
    g = f.graph(margins=(1.2, 0.5, 1.6, 1.3))
    f.axes(g, "Diffraction angle 2θ (°)", "Intensity (offset)", (20, 90), (-260, 3150), None,
           dict(TickLabels__hide=True, MajorTicks__hide=True, MinorTicks__hide=True))
    for i, (name, text, color) in enumerate((("fired_400", "400 °C, 5 nm", AMBER), ("fired_600", "600 °C, 11 nm", ROSE), ("fired_900", "900 °C, 45 nm", INDIGO))):
        f.add(g, "xy", name, xData="angle", yData="%s + %d" % (name, 850 * i), marker="none", PlotLine__color=color, PlotLine__width="0.9pt")
        f.text(g, "text_" + name, text, 40.5, 850 * i + 170, True, 8.5, color, alignHorz="centre", Text__bold=True)
    f.add(g, "xy", "indexed", xData="line/angle", yData="interp(line.angle, angle, sharp.y) + 1760", marker="none", PlotLine__hide=True, labels="line/hkl",
          Label__posnVert="top", Label__posnHorz="centre", Label__size="7.5pt", Label__color=MUTED)
    f.add(g, "xy", "found", xData="top/x", yData="top.y + 1740", marker="triangledown", markerSize="1.8pt", PlotLine__hide=True, MarkerFill__color=INDIGO,
          MarkerLine__hide=True)
    f.add(g, "xy", "reference", xData="line/angle", yData="-130 + 0*`line/angle`", marker="linevert", markerSize="3.5pt", PlotLine__hide=True,
          MarkerFill__color=INK, MarkerLine__color=INK, MarkerLine__width="1pt")
    f.text(g, "ref", "reference", 20.6, -200, True, 8, MUTED)
    return f


@figure
def ashby_chart(Figure):
    f = Figure("ashby_chart", 14, 12.5)
    groups = (("Metals", "#64748b", -26, [("Mg alloys", 1.8, 45), ("Al alloys", 2.7, 70), ("Ti alloys", 4.5, 115), ("Steels", 7.8, 205), ("Cu alloys", 8.6, 120), ("W alloys", 18, 360)]),
              ("Ceramics", AMBER, -20, [("Alumina", 3.9, 380), ("Boron carbide", 2.5, 450), ("Si", 2.33, 150), ("WC", 15.4, 640), ("Brick", 1.8, 18)]),
              ("Composites", VIOLET, -40, [("CFRP", 1.55, 110), ("GFRP", 1.85, 28)]),
              ("Polymers", SKY, 0, [("PE", 0.95, 0.8), ("Polycarbonate", 1.2, 2.2), ("PEEK", 1.3, 3.8), ("PTFE", 2.2, 0.5), ("Epoxy", 1.35, 6)]),
              ("Elastomers", ROSE, 0, [("Natural rubber", 0.93, 0.0025), ("Silicone", 1.2, 0.006), ("EVA", 0.95, 0.03), ("Polyurethane", 1.1, 0.012)]),
              ("Woods", LIME, -35, [("Pine, along", 0.5, 10), ("Pine, across", 0.5, 0.7), ("Oak, along", 0.75, 13), ("Oak, across", 0.75, 1.4), ("Balsa", 0.17, 3.5)]),
              ("Foams", TEAL, -50, [("PS foam", 0.04, 0.01), ("PU foam", 0.08, 0.02), ("PVC foam", 0.13, 0.09), ("Metal foam", 0.45, 1.0)]))
    rows = [(name, g[0], rho, e) for g in groups for name, rho, e in g[3]]
    f.csv({"material": [m[0] for m in rows], "family": [m[1] for m in rows], "density": [m[2] for m in rows], "modulus": [m[3] for m in rows]}, splitcolumn="family")
    d = f.doc
    f.title("Stiff and light: choosing a material", "Young’s modulus and density, typical values. Dashed: beams of equal stiffness and weight")
    g = f.graph(margins=(1.8, 0.5, 1.7, 1.4))
    f.axes(g, r"Density (g cm^{−3})", "Young’s modulus (GPa)", (0.025, 30), (1e-3, 2000),
           dict(log=True, TickLabels__format="%g"), dict(log=True, grid=True, MinorTicks__hide=True))
    d.SetFunction("same_beam", "(c*x)**2", params={"c": 1})
    for i, c in enumerate((0.5, 2, 8)):
        f.add(g, "function", "index%d" % i, function="same_beam(x, c=%g)" % c, Line__color="#cbd5e1", Line__style="dashed", Line__width="0.8pt")
    f.text(g, "better", "lighter beams", 0.05, 200, True, 8.5, MUTED, Text__italic=True)
    f.add(g, "line", "arrow", mode="point-to-point", positioning="axes", xPos=[0.16], yPos=[90], xPos2=[0.07], yPos2=[170], arrowright="arrow", arrowSize="3pt",
          Line__color=MUTED, Fill__color=MUTED)
    where = {"Metals": (9.5, 26), "Ceramics": (0.9, 700), "Composites": (0.42, 170), "Polymers": (1.9, 6.5), "Elastomers": (1.65, 0.05), "Woods": (0.2, 22), "Foams": (0.045, 0.1)}
    for name, color, angle, members in groups:
        low = name.lower()
        lx, ly = np.log10([m[1] for m in members]), np.log10([m[2] for m in members])
        c = np.cov(lx, ly) if len(members) > 2 else np.diag([0.004, 0.09])
        c = c * 2.6 + np.diag([0.006, 0.03])
        t = np.linspace(0, 2 * np.pi, 73)
        xy = np.linalg.cholesky(c) @ np.array([np.cos(t), np.sin(t)]) * 1.25
        d.SetData("outline/%s_x" % low, 10 ** (lx.mean() + xy[0]))
        d.SetData("outline/%s_y" % low, 10 ** (ly.mean() + xy[1]))
        f.add(g, "polygon", "region_" + low, positioning="axes", xPos="outline/%s_x" % low, yPos="outline/%s_y" % low, Fill__hide=False, Fill__color=color, Fill__transparency=80,
              Line__color=color, Line__width="0.8pt")
        # (the file is split into a folder for each family)
        f.add(g, "xy", low, dataScope=name, xData="density", yData="modulus", PlotLine__hide=True, markerSize="2pt", MarkerFill__color=color,
              MarkerLine__color="white", MarkerLine__width="0.5pt", labels="material", Label__size="6.5pt", Label__color=INK, Label__posnHorz="right")
        f.text(g, "name_" + low, name, *where[name], True, 9.5, color, Text__bold=True)
    return f


@figure
def solar_cell(Figure):
    f = Figure("solar_cell", 15, 10)
    r = rng(2)
    kT, q = 0.02585, 1.0

    def curve(v, jl, j0, n=1.45, rs=1.8, rsh=900):
        j = np.full_like(v, jl)
        for _ in range(300):
            arg = np.clip((v + j * rs * 1e-3) / (n * kT), None, 60)
            f_ = jl - j0 * (np.exp(arg) - 1) - (v + j * rs * 1e-3) / rsh * 1e3 - j
            df = -j0 * np.exp(arg) * rs * 1e-3 / (n * kT) - rs / rsh - 1
            j = j - np.clip(f_ / df, -2, 2)
        return j
    v = np.linspace(0, 1.2, 49)
    light = curve(v, 24.6, 24.6 / np.exp(1.13 / 1.45 / kT))
    reference = curve(v, 22.1, 22.1 / np.exp(1.02 / 1.9 / kT), 1.9, 4.5, 500)
    f.csv({"voltage": v, "passivated": light + r.normal(0, 0.05, v.size), "untreated": reference + r.normal(0, 0.05, v.size)})
    wl = np.arange(320, 861, 10.0)
    eqe = 91 / (1 + np.exp(-(wl - 352) / 14)) / (1 + np.exp((wl - 782) / 9)) * (1 - 0.055 * np.cos((wl - 420) / 55))
    f.csv({"wavelength": wl, "eqe": eqe + r.normal(0, 0.35, wl.size)}, "-eqe")
    d = f.doc
    d.SetDataExpression("power", "voltage*passivated", linked=True)
    d.SetVariable("best", "max(power)", format="%.1f")
    d.SetVariable("best_v", "voltage[argmax(power)]", format="%.2f")
    d.SetVariable("best_j", "passivated[argmax(power)]", format="%.1f")
    d.SetVariable("fill_factor", "100*best/(1.13*24.6)", format="%.0f")
    f.title("A perovskite solar cell with a passivated surface", "Simulated cell under one sun (100 mW cm^{−2})")
    g = f.graph("jv", margins=(1.5, 8.0, 1.8, 1.3))
    f.axes(g, "Voltage (V)", r"Current density (mA cm^{−2})", (0, 1.2), (0, 27), None, dict(grid=True))
    f.axis(g, "ypower", r"Power (mW cm^{−2})", 0, 27, otherPosition=1, TickLabels__color=AMBER, Label__color=AMBER, Line__color=AMBER,
           MajorTicks__color=AMBER, MinorTicks__color=AMBER)
    f.add(g, "rect", "best_box", positioning="axes", sizeMode="axes", rounding=0, Fill__hide=False, Fill__color=INDIGO, Fill__gradient="diagonal up",
                Fill__gradientColor="#a5b4fc", Fill__transparency=82, Border__hide=True, xPos="[best_v/2]", yPos="[best_j/2]", width="[best_v]", height="[best_j]")
    f.add(g, "xy", "power", xData="voltage", yData="power", yAxis="ypower", marker="none", PlotLine__color=AMBER, PlotLine__width="1.4pt", PlotLine__style="dashed")
    f.add(g, "xy", "untreated", xData="voltage", yData="untreated", marker="none", PlotLine__color="#94a3b8", PlotLine__width="1.8pt", clip="axes")
    f.add(g, "xy", "passivated", xData="voltage", yData="passivated", marker="none", PlotLine__color=INDIGO, PlotLine__width="2.4pt")
    f.add(g, "xy", "best_point", xData="[best_v]", yData="[best_j]", markerSize="3.4pt", MarkerFill__color="white", MarkerLine__color=INDIGO, MarkerLine__width="1.4pt")
    f.text(g, "result", r"\bold{%{{ best }}% %} efficiency\\fill factor %{{ fill_factor }}% %", 0.4, 7, True, 9.5, INDIGO, alignVert="top")
    f.text(g, "without", "Untreated surface", 0.08, 19.6, True, 8.5, MUTED)
    h = f.graph("spectrum", margins=(9.9, 0.5, 1.8, 1.3))
    f.axes(h, "Wavelength (nm)", "Quantum efficiency (%)", (320, 860), (0, 100), dict(MajorTicks__number=4), dict(grid=True))
    f.colormap("visible", ["#6d28d9", "#4338ca", "#0284c7", "#10b981", "#a3e635", "#facc15", "#f97316", "#dc2626", "#991b1b", "#7f1d1d"])
    f.add(h, "xy", "eqe", xData="wavelength", yData="eqe", marker="none", PlotLine__color=INK, PlotLine__width="1.6pt", Color__points="wavelength",
          Color__min=380, Color__max=780, PlotLine__colorMap="visible", FillBelow__hide=False, FillBelow__color=VIOLET, FillBelow__gradient="horizontal",
          FillBelow__gradientColor=ROSE, FillBelow__transparency=75)
    return f


@figure
def cylinder_flow(Figure):
    f = Figure("cylinder_flow", 15, 9.4)
    x, y = np.linspace(-3, 6, 181), np.linspace(-2.5, 2.5, 101)
    X, Y = np.meshgrid(x, y)
    # potential flow past a cylinder with a Kármán street of Lamb–Oseen vortices behind it
    R2 = np.maximum(X ** 2 + Y ** 2, 1e-3)
    psi = Y * (1 - 0.25 / R2)
    u = 1 - 0.25 * (X ** 2 - Y ** 2) / R2 ** 2
    v = -0.5 * X * Y / R2 ** 2
    vort = np.zeros_like(X)
    for i in range(9):
        x0, sign = 0.85 + 0.72 * i, 1 if i % 2 else -1
        # (clockwise above, as the flow over the cylinder turns them)
        y0, gamma, core = -0.28 * sign * min(1, 0.55 + 0.1 * i), 1.5 * sign, 0.24 + 0.028 * i
        r2 = (X - x0) ** 2 + (Y - y0) ** 2 + 1e-9
        k = gamma / 2 / np.pi / r2 * (1 - np.exp(-r2 / core ** 2)) * np.where(X > 0.2, 1, 0.4)
        u -= k * (Y - y0)
        v += k * (X - x0)
        vort += gamma / np.pi / core ** 2 * np.exp(-r2 / core ** 2) / (1 + np.exp(-(X - 0.55) / 0.08))
    inside = X ** 2 + Y ** 2 < 0.25
    vort[inside] = 0
    u[inside] = v[inside] = np.nan
    f.grid2d("vorticity", vort, (-3, 6), (-2.5, 2.5), "-vorticity")
    s = 7
    f.grid2d("u", u[3::s, 3::s], (-3, 6), (-2.5, 2.5), "-u")
    f.grid2d("v", v[3::s, 3::s], (-3, 6), (-2.5, 2.5), "-v")
    f.colormap("spin", ["#1e3a8a", "#2563eb", "#7dd3fc", "#ffffff", "#fda4af", "#e11d48", "#881337"])
    f.title("Vortices shed by a cylinder", "Model of a Kármán vortex street: vorticity (colour) and velocity (arrows)")
    g = f.graph(margins=(1.5, 2.0, 1.6, 1.3))
    f.axes(g, r"\italic{x} / diameter", r"\italic{y} / diameter", (-3, 6), (-2.5, 2.5))
    f.add(g, "image", "field", data="vorticity", colorMap="spin", min=-6, max=6, drawMode="resample-smooth")
    f.add(g, "contour", "rings", data="vorticity", scaling="manual", manualLevels=[-4, -2, -1, 1, 2, 4], ContourLabels__hide=True, SubLines__hide=True,
          Lines__lines=[("solid", "0.4pt", "#1f293766", False)])
    f.add(g, "vectorfield", "velocity", data1="u", data2="v", baselength="6pt", arrowsize="1.6pt", arrowfront="arrow", Line__color="#1f2937", Line__transparency=35,
          Fill__color="#1f2937", Fill__transparency=35, Line__width="0.6pt")
    f.add(g, "ellipse", "cylinder", positioning="axes", sizeMode="axes", xPos=[0], yPos=[0], width=[1], height=[1], Fill__hide=False, Fill__color="#94a3b8",
          Fill__gradient="radial", Fill__gradientColor="#334155", Border__color=INK, Border__width="0.8pt")
    f.colorbar(g, "field", r"Vorticity (\italic{U}/\italic{D})", MajorTicks__number=5)
    return f
