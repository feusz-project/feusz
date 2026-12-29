# SPDX-License-Identifier: GPL-3.0-or-later
"""The earth, engineering and mathematics."""

import datetime

import numpy as np

from common import *


@figure
def climate_scenarios(Figure):
    f = Figure("climate_scenarios", 15, 9.5)
    r = rng(12)
    past = np.arange(1850, 2025)
    warm = 1.28 / (1 + np.exp(-(past - 1996) / 21.0)) * 1.25 - 0.02
    noise = np.convolve(r.normal(0, 0.13, past.size + 4), [0.1, 0.25, 0.3, 0.25, 0.1], "valid") * 1.3 + r.normal(0, 0.05, past.size)
    future = np.arange(2024, 2101)
    t = (future - 2024) / 76
    start = warm[-1]
    cols = {"past/year": past, "past/anomaly": warm + noise, "future/year": future}
    for name, rise, bend in (("low", 0.35, 2.4), ("middle", 1.55, 1.15), ("high", 3.3, 1.35)):
        mid = start + (rise * (1 - (1 - t) ** bend) if name == "low" else rise * t ** bend)
        cols["future/" + name] = mid
        cols["future/%s_from" % name] = mid - 0.1 - (0.28 + 0.13 * rise) * t
        cols["future/%s_to" % name] = mid + 0.1 + (0.34 + 0.2 * rise) * t
    f.csv(cols)
    f.doc.AddOperation("trend", "Smooth", {"x": "past.year", "y": "past.anomaly", "points": 25, "degree": 2})
    f.title("One century, three futures", "Change of the global mean temperature from 1850–1900 (simulated series), with the likely range of three scenarios")
    g = f.graph(margins=(1.4, 2.9, 1.7, 1.0))
    f.axes(g, "", "Temperature change (°C)", (1850, 2100), (-0.6, 6), dict(TickLabels__format="%d", MajorTicks__manualTicks=[1850, 1900, 1950, 2000, 2050, 2100]), dict(grid=True))
    f.colormap("warming", ["#1d4ed8", "#93c5fd", "#fde68a", "#fb923c", "#dc2626"])
    f.add(g, "bar", "years", lengths=("past/anomaly",), posn="past/year", barfill=1.0, BarFill__fills=[("solid", "#e2e8f0", False)], BarLine__lines=[("solid", "0.5pt", "black", True)])
    f.add(g, "xy", "past", xData="past/year", yData="past/anomaly", PlotLine__hide=True, markerSize="1.6pt", MarkerLine__hide=True, Color__points="past/anomaly",
          Color__min=-0.3, Color__max=1.5, MarkerFill__colorMap="warming")
    f.add(g, "xy", "trend", xData="trend/x", yData="trend/y", marker="none", PlotLine__color=INK, PlotLine__width="1.6pt")
    for name, text, color in (("high", "High emissions", ROSE), ("middle", "Middle", AMBER), ("low", "Low emissions", SKY)):
        f.add(g, "xy", name + "_band", xData="future/year", yData="future/%s_to" % name, marker="none", PlotLine__hide=True, FillBelow__hide=False,
              FillBelow__toData="future/%s_from" % name, FillBelow__color=color, FillBelow__transparency=78)
        f.add(g, "xy", name, xData="future/year", yData="future/" + name, marker="none", PlotLine__color=color, PlotLine__width="2pt")
        end = cols["future/" + name][-1]
        f.text(g, name + "_name", text, 1.015, (end + 0.6) / 6.6 + 0.018, size=9, color=color, alignVert="centre", Text__bold=True)
        f.text(g, name + "_value", r"%%{{ '%%+.1f' %% DATA('future/%s')[-1] }}%% °C" % name, 1.015, (end + 0.6) / 6.6 - 0.032, size=8, color=color, alignVert="centre")
    f.add(g, "function", "paris", function="1.5", Line__color=MUTED, Line__style="dashed", Line__width="0.7pt")
    f.text(g, "paris_name", "1.5 °C", 1852, 1.56, True, 8, MUTED)
    return f


@figure
def arctic_sea_ice(Figure):
    f = Figure("arctic_sea_ice", 16, 9.5)
    r = rng(3)
    # the year's course, from monthly means of the 1980s and of the 2020s
    middle = np.array([15, 46, 74, 105, 135, 166, 196, 227, 258, 288, 319, 349])
    early = [14.6, 15.6, 15.8, 15.0, 13.6, 12.1, 9.9, 7.9, 7.1, 9.1, 11.4, 13.3]
    late = [13.3, 14.4, 14.6, 13.8, 12.5, 10.7, 7.6, 5.4, 4.5, 6.0, 9.0, 11.8]
    days = np.arange(365)

    def course(means):
        turn = 2 * np.pi * np.arange(-4, 5)
        a = np.exp(1j * np.outer(middle / 365, turn))
        c = np.linalg.lstsq(a, np.array(means, complex), rcond=None)[0]
        return (np.exp(1j * np.outer(days / 365, turn)) @ c).real

    years, september, daily = np.arange(1980, 2025), [], {}
    for y in years:
        k = (y - 1985) / 38
        slow = np.convolve(r.normal(0, 1, 365 + 60), np.ones(61) / 61 ** 0.5, "valid")
        v = course(early) * (1 - k) + course(late) * k + 0.09 * slow + r.normal(0, 0.42) * np.exp(-((days - 255) / 45) ** 2)
        september.append(v[243:273].mean())
        daily[y] = v
    shown = np.arange(1980, 2025, 5)
    dates = [(datetime.date(2001, 1, 1) + datetime.timedelta(days=int(i))).isoformat() for i in days[::4]]
    f.csv({"day (date)": dates, **{"extent_%d" % y: daily[y][::4] for y in shown}})
    f.csv({"year": years, "september": september, "curve_year": shown}, "-september", 4)
    f.colormap("years", ["#1e3a8a", "#2563eb", "#22b8cf", "#f59e0b", "#e11d48"])
    f.title("The summer ice of the Arctic Ocean shrinks", "Simulated extent of the sea ice; the color of a curve or a point is its year")
    place = dict(Color__min=1980, Color__max=2024)

    g = f.graph("seasons", margins=(1.4, 7.0, 1.8, 1.0))
    f.axes(g, "", "Sea ice extent (million km^{2})", ("2001-01-01", "2002-01-01"), (0, 18), dict(mode="datetime", TickLabels__format="%VDb", MajorTicks__number=6), dict(grid=True, MajorTicks__manualTicks=[0, 5, 10, 15]))
    for y in shown:
        f.add(g, "xy", "y%d" % y, xData="day", yData="extent_%d" % y, marker="none", PlotLine__color="auto:years", PlotLine__width="1.5pt", Color__value=float(y), **place)
    f.add(g, "binding", "year_of_curves", values="curve_year", targets=tuple("../y%d/Color/value" % y for y in shown))
    f.text(g, "first", "1980", 0.70, 0.52, size=9, color="auto:years", Text__bold=True, alignHorz="centre", Color__value=1980.0, **place)
    f.text(g, "last", "2020", 0.70, 0.17, size=9, color="auto:years", Text__bold=True, alignHorz="centre", Color__value=2020.0, **place)
    f.text(g, "a", "The course of the year", 0.03, 1.03, size=9, Text__bold=True)

    d = f.doc
    d.AddOperation("trend", "Fit", {"x": "year", "y": "september", "model": "a + b*(x - 2000)/10", "start": {"a": 6, "b": -0.5}})
    d.RunOperation("trend")
    h = f.graph("september", margins=(10.6, 0.5, 1.8, 1.0))
    f.axes(h, "", "September mean (million km^{2})", (1978, 2026), (0, 9), dict(TickLabels__format="%d", MajorTicks__manualTicks=[1980, 1990, 2000, 2010, 2020]), dict(grid=True))
    f.add(h, "function", "trend", function="trend.model", Line__color=INK, Line__width="1.3pt", Band__hide=False, Band__color=INK, Band__transparency=85, Band__sigma=2)
    f.add(h, "xy", "means", xData="year", yData="september", PlotLine__hide=True, markerSize="2.6pt", Color__points="year", MarkerFill__colorMap="years", MarkerLine__color="white",
          MarkerLine__width="0.5pt", **place)
    f.text(h, "rate", r"%{{ trend.b }}% million km^{2}\\per decade", 0.06, 0.12, size=9, alignVert="centre")
    f.text(h, "b", "Every September", 0.03, 1.03, size=9, Text__bold=True)
    return f


@figure
def ocean_water_masses(Figure):
    f = Figure("ocean_water_masses", 14, 11.5)
    r = rng(31)
    z = np.concatenate([np.linspace(2, 300, 80), np.linspace(310, 5000, 130)])
    cols = {"depth": [], "salinity": [], "temperature": []}
    for k in range(5):
        t = 1.9 + 20.5 * np.exp(-z / 430) + 2.4 * np.exp(-z / 1700) - 0.35 * z / 5000 + r.normal(0, 0.05, z.size) + (k - 2) * 0.35 * np.exp(-z / 500)
        s = 34.9 + 1.75 * np.exp(-z / 320) - 0.62 * np.exp(-((z - 860) / 270) ** 2) + 0.03 * np.exp(-((z - 2600) / 800) ** 2) - 0.2 * np.clip((z - 3200) / 1800, 0, 1) \
            + r.normal(0, 0.008, z.size) + (k - 2) * 0.05 * np.exp(-z / 400)
        cols["depth"] += list(z)
        cols["salinity"] += list(s)
        cols["temperature"] += list(t)
    f.csv(cols)
    f.colormap("deep", ["#fde68a", "#34d399", "#0891b2", "#1e3a8a", "#0b1020"])
    # the density of sea water at the surface (UNESCO 1981)
    S, T = np.meshgrid(np.linspace(34, 37.2, 65), np.linspace(-1, 27, 57))
    rho = 999.842594 + 6.793952e-2 * T - 9.09529e-3 * T ** 2 + 1.001685e-4 * T ** 3 - 1.120083e-6 * T ** 4 + 6.536332e-9 * T ** 5 \
        + S * (0.824493 - 4.0899e-3 * T + 7.6438e-5 * T ** 2 - 8.2467e-7 * T ** 3 + 5.3875e-9 * T ** 4) \
        + S ** 1.5 * (-5.72466e-3 + 1.0227e-4 * T - 1.6546e-6 * T ** 2) + 4.8314e-4 * S ** 2
    f.grid2d("density", rho - 1000, (34, 37.2), (-1, 27), "-density", 5)
    f.title("Water masses of a warm ocean", "Five simulated profiles over lines of equal density σ_{0} (kg m^{−3})")
    g = f.graph(margins=(1.4, 2.2, 1.8, 1.4))
    f.axes(g, "Salinity (g kg^{−1})", "Temperature (°C)", (34, 37.2), (-1, 27), dict(MajorTicks__number=7))
    f.add(g, "contour", "density", data="density", scaling="manual", manualLevels=[23, 24, 25, 26, 27, 28, 29], Lines__lines=[("dashed", "0.6pt", "#94a3b8", False)],
          ContourLabels__hide=False, ContourLabels__format="%.0f", ContourLabels__size="7.5pt", ContourLabels__color=MUTED, ContourLabels__rotate=True)
    f.add(g, "xy", "profile", xData="salinity", yData="temperature", PlotLine__hide=True, markerSize="1.9pt", MarkerLine__hide=True, Color__points="depth", Color__min=0, Color__max=5000,
          Color__scaling="sqrt", MarkerFill__colorMap="deep")
    f.colorbar(g, "profile", "Depth (m)", TickLabels__format="%.0f")
    for name, text, x, y, tx, ty in (("surface", "Surface water", 36.55, 22.8, 35.55, 24.4), ("middle", "Intermediate water", 34.45, 5.4, 34.25, 11.2),
                                     ("deep", "Deep water", 34.94, 2.7, 35.5, 1.6)):
        f.text(g, name, text, tx, ty, True, 9.5, INK, Text__bold=True)
    return f


@figure
def cyclone(Figure):
    f = Figure("cyclone", 14, 12, dark=True)
    lon, lat = np.linspace(128, 144, 129), np.linspace(20, 34, 113)
    X, Y = np.meshgrid(lon, lat)
    x0, y0 = 136.2, 26.6
    dx, dy = (X - x0) * 111 * np.cos(np.radians(27)), (Y - y0) * 111
    R = np.hypot(dx, dy) + 1e-6
    # Holland's profile of pressure and wind
    rm, B, dp = 45.0, 1.5, 78.0
    pressure = 932 + dp * np.exp(-(rm / R) ** B)
    cor = 6.6e-5
    wind = np.sqrt(B / 1.15 * (rm / R) ** B * dp * 100 * np.exp(-(rm / R) ** B) + (R * 1000 * cor / 2) ** 2) - R * 1000 * cor / 2
    a = np.arctan2(dy, dx)
    turn = np.radians(20)
    u = -wind * np.sin(a + turn) + 3.5
    v = wind * np.cos(a + turn) + 5.0
    f.grid2d("speed", np.hypot(u, v), (128, 144), (20, 34), "-speed", 3)
    f.grid2d("pressure", pressure, (128, 144), (20, 34), "-pressure", 6)
    skip = (slice(4, None, 8), slice(4, None, 8))
    f.grid2d("east", u[skip], (128, 144), (20, 34), "-east", 3)
    f.grid2d("north", v[skip], (128, 144), (20, 34), "-north", 3)
    day = np.arange(0, 9)
    f.csv({"track/lon": 142.2 - 7.2 * (1 - np.exp(-day / 2.6)) * 1.05 + 0.02 * day ** 1.9, "track/lat": 21.9 + 0.42 * day + 0.105 * day ** 2,
           "track/pressure": [998, 990, 978, 962, 945, 932, 940, 958, 975]}, "-track")
    f.colormap("wind", ["#0b1020", "#1e3a8a", "#0891b2", "#34d399", "#fde047", "#f97316", "#e11d48"])
    f.title("The eye of a cyclone", "Holland's model: wind (colour and arrows), pressure in hPa (lines) and the track, one point a day")
    g = f.graph(margins=(1.5, 2.2, 1.9, 1.3), aspect=1.02)
    f.axes(g, "Longitude (°E)", "Latitude (°N)", (128, 144), (20, 34))
    f.add(g, "image", "speed", data="speed", colorMap="wind", min=0, max=50, drawMode="resample-smooth")
    f.add(g, "contour", "pressure", data="pressure", scaling="manual", manualLevels=[950, 970, 985, 995, 1000, 1004], Lines__lines=[("solid", "0.6pt", "#cbd5e1", False)],
          ContourLabels__hide=False, ContourLabels__format="%.0f", ContourLabels__size="7pt", ContourLabels__color="white")
    f.add(g, "vectorfield", "arrows", data1="east", data2="north", baselength="0.32pt", arrowfront="arrow", arrowsize="1.6pt", scalearrow=False, Line__color="white", Line__width="0.6pt",
          Line__transparency=35, Fill__color="white", Fill__transparency=35)
    f.add(g, "xy", "track", xData="track/lon", yData="track/lat", PlotLine__color="#f9a8d4", PlotLine__width="1.6pt", PlotLine__style="dotted", markerSize="2.6pt",
          MarkerFill__color="#f472b6", MarkerLine__color="white", MarkerLine__width="0.6pt")
    f.colorbar(g, "speed", "Wind (m s^{−1})")
    return f


@figure
def wind_rose(Figure):
    f = Figure("wind_rose", 13, 12)
    r = rng(16)
    n = 8760
    main = r.random(n)
    direction = np.where(main < 0.55, r.normal(245, 32, n), np.where(main < 0.8, r.normal(45, 25, n), r.uniform(0, 360, n))) % 360
    speed = r.weibull(2.0, n) * (4.5 + 3.8 * np.exp(-((direction - 245) / 50) ** 2))
    sectors = np.arange(0, 360, 22.5)
    limits = [2, 4, 6, 9, 13, 40]
    names = ["2–4", "4–6", "6–9", "9–13", "over 13"]
    colors = ["#bae6fd", "#38bdf8", "#6366f1", "#a21caf", "#e11d48"]
    which = np.round(direction / 22.5).astype(int) % 16
    cols = {"direction": sectors}
    total = np.zeros(16)
    for k in range(5):
        share = np.array([((which == i) & (speed >= limits[k]) & (speed < limits[k + 1])).sum() for i in range(16)]) * 100 / n
        cols["share%d" % k] = share
    f.csv(cols)
    f.title("Where the wind comes from", "A year of hourly winds at a coastal station (simulated): a ring for each 5 % of the hours")
    g = f.add(f.page, "polar", "polar1", leftMargin="1cm", rightMargin="3.4cm", topMargin="2.3cm", bottomMargin="0.9cm", units="degrees", direction="clockwise", position0="top", TickLabels__hideradial=True, RadiiLine__number=4,
              Background__hide=True, minradius=0, maxradius=16, Border__hide=True, SpokeLine__color=GRID, RadiiLine__color=GRID, SpokeLine__style="solid", RadiiLine__style="solid", SpokeLine__number=8, TickLabels__hidetangential=True)
    for a, name in enumerate(("N", "NE", "E", "SE", "S", "SW", "W", "NW")):
        t = np.radians(45 * a)
        f.text(f.page, name, name, 0.408 + 0.355 * np.sin(t), 0.442 + 0.385 * np.cos(t), size=10, alignHorz="centre", alignVert="centre", Text__bold=True)
    for k in range(5):
        inner, outer = total.copy(), total + cols["share%d" % k]
        total = outer
        # each petal goes out along one side, over its arc and back on the inner arc
        A, R = [], []
        for i, a in enumerate(sectors):
            arc = a + np.linspace(-9, 9, 13)
            A += [*arc, *arc[::-1], arc[0], np.nan]
            R += [*np.full(13, outer[i]), *np.full(13, inner[i]), outer[i], np.nan]
        f.doc.SetData("petals/angle%d" % k, A)
        f.doc.SetData("petals/radius%d" % k, R)
        f.add(g, "nonorthpoint", "speed%d" % k, data1="petals/radius%d" % k, data2="petals/angle%d" % k, marker="none", PlotLine__color="white", PlotLine__width="0.5pt",
              Fill1__hide=False, Fill1__color=colors[k], Fill1__filltype="polygon")
        f.text(f.page, "name%d" % k, names[k], 0.835, 0.52 + 0.045 * k, size=9, alignVert="centre")
        f.add(f.page, "rect", "swatch%d" % k, xPos=[0.805], yPos=[0.52 + 0.045 * k], width=[0.028], height=[0.03], Fill__hide=False, Fill__color=colors[k], Border__hide=True)
    f.text(f.page, "unit", "Speed (m s^{−1})", 0.79, 0.755, size=9, alignVert="centre", Text__bold=True)
    calm = 100 - total.sum()
    f.text(f.page, "calm", "calm (under 2): %.0f %%" % calm, 0.79, 0.46, size=8, color=MUTED, alignVert="centre")
    return f


@figure
def subduction_earthquakes(Figure):
    f = Figure("subduction_earthquakes", 15, 12, dark=True)
    r = rng(77)
    n = 900
    along = r.uniform(0, 600, n)
    down = np.minimum(r.gamma(1.6, 130, n), 640)
    dip = np.radians(12 + 38 * np.clip(down / 260, 0, 1))
    x = 60 + down * np.cos(np.radians(28)) + 25 * np.sin(along / 95) + r.normal(0, 9, n)
    z = -(8 + down * np.sin(dip) * 0.95 + r.normal(0, 8, n))
    z = np.minimum(z, -2)
    m = 4 + r.exponential(0.45, n)
    f.csv({"across": x, "along": along, "elevation": z, "depth": -z, "magnitude": m}, digits=4)
    gx, gy = np.linspace(0, 700, 57), np.linspace(0, 600, 49)
    X, Y = np.meshgrid(gx, gy)
    d = np.clip(X - 60 - 25 * np.sin(Y / 95), 0, None) / np.cos(np.radians(28))
    slab = -(8 + d * np.sin(np.radians(12 + 38 * np.clip(d / 260, 0, 1))) * 0.95)
    slab[slab < -590] = np.nan
    f.grid2d("slab", slab, (0, 700), (0, 600), "-slab", 4)
    f.colormap("fire", ["#fef08a", "#fb923c", "#e11d48", "#7e22ce", "#312e81"])
    f.title("A plate sinks into the mantle", "900 simulated earthquakes: size shows the magnitude, colour the depth")
    s = f.add(f.page, "scene3d", "scene3d1", leftMargin="0.8cm", rightMargin="0.8cm", topMargin="2.5cm", bottomMargin="0.3cm", xRotation=-72, yRotation=28, zRotation=0, distance=6)
    g = f.add(s, "graph3d", "graph3d1", xSize=1.2, ySize=1.0, zSize=0.9)
    for name, label, low, high in (("x", "Across the trench (km)", 0, 700), ("y", "Along the trench (km)", 0, 600), ("z", "Elevation (km)", -600, 0)):
        f.add(g, "axis3d", name, direction=name, label=label, min=low, max=high, GridLines__hide=False, GridLines__color="#26304d", TickLabels__size="8pt", Label__size="9pt")
    f.add(g, "surface3d", "slab", data="slab", Surface__color="#60a5fa", Surface__transparency=72, Line__hide=True)
    f.add(g, "point3d", "quakes", xData="across", yData="along", zData="elevation", scalePoints="(magnitude - 3)**1.4/2", markerSize=1.3, MarkerFill__color="auto", MarkerLine__hide=True,
          Color__points="depth", Color__min=0, Color__max=550, MarkerFill__colorMap="fire")
    return f


@figure
def lorenz_attractor(Figure):
    f = Figure("lorenz_attractor", 13, 12, dark=True)

    def rhs(q):
        return np.array([10 * (q[1] - q[0]), q[0] * (28 - q[2]) - q[1], q[0] * q[1] - 8 / 3 * q[2]])

    def step(p, h):
        a = rhs(p)
        b = rhs(p + h / 2 * a)
        c = rhs(p + h / 2 * b)
        e = rhs(p + h * c)
        return p + h / 6 * (a + 2 * b + 2 * c + e)
    p, path = np.array([1.0, 1.0, 20.0]), []
    for i in range(9000):
        p = step(p, 0.006)
        if i > 500 and i % 2 == 0:
            path.append(p)
    path = np.array(path)
    f.csv({"x": path[:, 0], "y": path[:, 1], "z": path[:, 2], "time": np.arange(len(path)) * 0.012}, digits=5)
    f.colormap("aurora", ["#22d3ee", "#6366f1", "#d946ef", "#fb7185", "#fde047"])
    f.title("Order in chaos: the Lorenz attractor", r"σ = 10, ρ = 28, β = 8/3. The colour is the speed along the path")
    s = f.add(f.page, "scene3d", "scene3d1", leftMargin="0cm", rightMargin="0cm", topMargin="1.2cm", bottomMargin="0cm", xRotation=-80, yRotation=-48, zRotation=0, distance=4.6)
    g = f.add(s, "graph3d", "graph3d1", Back__hide=True, Border__hide=True)
    f.doc.SetDataExpression("speed", "sqrt((10*(y - x))**2 + (x*(28 - z) - y)**2 + (x*y - 8*z/3)**2)", linked=True)
    for name, low, high in (("x", -20, 20), ("y", -28, 28), ("z", 0, 50)):
        f.add(g, "axis3d", name, direction=name, min=low, max=high, hide=True)
    f.add(g, "point3d", "path", xData="x", yData="y", zData="z", marker="none", PlotLine__hide=False, PlotLine__width=1.4, PlotLine__reflectivity=0, Color__points="speed", Color__min=0, Color__max=260, PlotLine__colorMap="aurora")
    return f


@figure
def tokamak_flux(Figure):
    f = Figure("tokamak_flux", 12, 13.5, dark=True)
    f.doc.SetVariable("kappa", 1.7)
    f.doc.SetVariable("delta", 0.33)
    f.doc.SetFunction("psi", "((x - 1)/0.32 + delta*(y/(kappa*0.32))**2)**2 + (y/(kappa*0.32))**2", over=["x", "y"])
    rows = []
    for z in np.linspace(-0.75, 0.75, 9):
        rows += [(1.52 - 0.36 * abs(z) ** 1.6, z)]
    f.csv({"probe/r": [a for a, _ in rows], "probe/z": [b for _, b in rows]}, "-probes")
    f.title("Magnetic surfaces in a tokamak", "Each line is an equation, ψ(R, Z) = c, with elongation and triangularity as variables")
    g = f.graph(margins=(1.6, 0.6, 1.9, 1.3), aspect=0.72)
    f.axes(g, "Major radius (m)", "Height (m)", (0.42, 1.68), (-0.82, 0.82))
    shades = ["#fef08a", "#fdba74", "#fb7185", "#e879f9", "#a78bfa", "#60a5fa", "#22d3ee"]
    for k, c in enumerate((0.03, 0.12, 0.27, 0.48, 0.72, 1.0, 1.3)):
        edge = k == 5
        f.add(g, "implicit", "surface%d" % k, function="psi(x, y) - %g" % c, Line__color="white" if edge else shades[k], Line__width="2pt" if edge else "1.2pt",
              Line__style="solid" if k <= 5 else "dashed")
    f.add(g, "xy", "probes", xData="probe/r", yData="probe/z", marker="square", markerSize="2.6pt", PlotLine__hide=True, MarkerFill__color=AMBER, MarkerLine__color="white",
          MarkerLine__width="0.5pt")
    f.text(g, "core", "core", 1.0, 0.0, True, 9, shades[0], alignHorz="centre", alignVert="centre")
    f.text(g, "coils", "magnetic\\\\probes", 1.6, 0.3, True, 8.5, AMBER, alignHorz="left")
    return f


@figure
def filter_bode(Figure):
    f = Figure("filter_bode", 14, 11)
    w = np.logspace(1, 5, 41)
    r = rng(3)
    f0 = 1000.0
    q = [0.5, 0.707, 2, 8]
    h = 1 / (1 - (w / f0) ** 2 + 1j * w / f0 / 2)
    f.csv({"frequency": w, "gain": 20 * np.log10(abs(h)) + r.normal(0, 0.35, w.size), "phase": np.degrees(np.angle(h)) + r.normal(0, 2, w.size)}, "-measured")
    f.doc.SetVariable("f0", f0)
    f.doc.SetFunction("gain_db", "-10*log10((1 - (x/f0)**2)**2 + (x/f0/Q)**2)", params={"Q": 0.707})
    f.doc.SetFunction("phase_deg", "-degrees(arctan2(x/f0/Q, 1 - (x/f0)**2))", params={"Q": 0.707})
    f.title("A second-order low-pass filter", r"Gain and phase for four quality factors; the points are a simulated measurement at \italic{Q} = 2")
    grid = f.add(f.page, "grid", "grid1", rows=2, columns=1, scaleRows=[1.3, 1], leftMargin="1.6cm", rightMargin="0.6cm", topMargin="1.9cm", bottomMargin="1.4cm", internalMargin="0.35cm")
    f.axis(grid, "x", "Frequency (Hz)", 10, 1e5, log=True, grid=True)
    top, low = f.graph("gain", grid, (0, 0, 0, 0)), f.graph("phase", grid, (0, 0, 0, 0))
    f.axis(top, "y", "Gain (dB)", -62, 24, grid=True)
    f.axis(low, "y", "Phase (°)", -188, 8, grid=True, MajorTicks__manualTicks=[-180, -90, 0], MinorTicks__hide=True)
    for k, value in enumerate(q):
        color = ["#7dd3fc", "#38bdf8", INDIGO, "#c026d3"][k]
        for graph, func in ((top, "gain_db"), (low, "phase_deg")):
            f.add(graph, "function", "q%d" % k, function="%s(x, Q=%g)" % (func, value), Line__color=color, Line__width="1.7pt", steps=500,
                  key=r"\italic{Q} = %g" % value)
    f.add(top, "xy", "measured", xData="frequency", yData="gain", PlotLine__hide=True, markerSize="2.1pt", MarkerFill__color="white", MarkerLine__color=INDIGO, MarkerLine__width="0.9pt")
    f.add(low, "xy", "measured", xData="frequency", yData="phase", PlotLine__hide=True, markerSize="2.1pt", MarkerFill__color="white", MarkerLine__color=INDIGO, MarkerLine__width="0.9pt")
    f.key(top, horzPosn="left", vertPosn="bottom", Text__size="9pt")
    f.add(top, "function", "slope", function="-40*log10(x/f0)", min=2500, max=30000, Line__color=MUTED, Line__style="dashed", Line__width="0.8pt")
    f.text(top, "slope_name", "−40 dB per decade", 13500, -36, True, 8.5, MUTED)
    return f


@figure
def antenna_pattern(Figure):
    f = Figure("antenna_pattern", 13, 12, dark=True)
    a = np.linspace(0, 360, 1441)
    def pattern(n, steer):
        u = np.pi * (np.sin(np.radians(a)) - np.sin(np.radians(steer))) + 1e-9
        g = abs(np.sin(n * u / 2) / (n * np.sin(u / 2)))
        back = np.where(np.cos(np.radians(a)) > 0, 1, 0.14)
        return np.maximum(20 * np.log10(g * back + 1e-6) + 40, 0)
    f.csv({"angle": a, "steered": pattern(8, 25), "ahead": pattern(8, 0)}, digits=5)
    f.title("Steering a beam without moving the antenna", "Gain (dB) of eight elements half a wavelength apart: in phase, and with a phase step for 25°")
    g = f.add(f.page, "polar", "polar1", leftMargin="2.2cm", rightMargin="2.2cm", topMargin="2.4cm", bottomMargin="1cm", Background__hide=True, units="degrees", direction="clockwise", position0="top",
              minradius=0, maxradius=40, Border__color="#475569", SpokeLine__color="#26304d", RadiiLine__color="#26304d", SpokeLine__style="solid", RadiiLine__style="solid",
              SpokeLine__number=12)
    for name, color, style in (("ahead", "#94a3b8", "dashed"), ("steered", "#22d3ee", "solid")):
        f.add(g, "nonorthpoint", name, data1=name, data2="angle", marker="none", PlotLine__color=color, PlotLine__style=style, PlotLine__width="1.8pt" if name == "steered" else "1pt",
              Fill1__hide=name != "steered", Fill1__color="#22d3ee", Fill1__transparency=70, Fill1__filltype="center")
    f.text(f.page, "steered", "steered to 25°", 0.03, 0.09, size=9, color="#22d3ee", Text__bold=True)
    f.text(f.page, "ahead", "all in phase", 0.03, 0.05, size=9, color="#94a3b8", Text__bold=True)
    return f
