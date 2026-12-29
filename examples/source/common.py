# SPDX-License-Identifier: GPL-3.0-or-later
"""What the scripts beside this one share: the look of the figures, and writing
the data files, documents and pictures into the folder above."""

import csv
import pathlib

import numpy as np

import feusz

OUT = pathlib.Path(__file__).resolve().parents[1]

INK, MUTED, GRID = "#1f2937", "#6b7280", "#e5e7eb"
INDIGO, TEAL, AMBER, ROSE = "#4f46e5", "#0d9488", "#f59e0b", "#e11d48"
SKY, VIOLET, LIME, ORANGE = "#0ea5e9", "#7c3aed", "#65a30d", "#ea580c"
NIGHT, PALE = "#0b1020", "#cbd5e1"

FIGURES = []


def figure(function):
    """Marks a function that makes the figure of its name."""
    FIGURES.append(function)
    return function


class Figure:
    """A document of one page with the style of the gallery."""

    def __init__(self, name, width=14, height=10, dark=False, size=9):
        self.name = name.replace("_", "-")
        self.doc = d = feusz.Document()
        self.ink = PALE if dark else INK
        self.muted = "#94a3b8" if dark else MUTED
        self.grid = "#26304d" if dark else GRID
        self.back = NIGHT if dark else "white"
        d.Set("/width", "%gcm" % width)
        d.Set("/height", "%gcm" % height)
        for path, value in {
            "Font/font": "Arial", "Font/size": "%gpt" % size, "Font/color": self.ink,
            "Line/color": self.ink, "Line/width": "0.6pt",
        }.items():
            d.Set("/StyleSheet/" + path, value)
        self.page = self.add("/", "page", "page1", Background__color=self.back)

    def add(self, parent, kind, name, **settings):
        path = (parent.rstrip("/") + "/" + name)
        # (in a graph what comes first is drawn on top: here the latest is)
        inside = self.doc.WidgetType(parent) in ("graph", "polar", "ternary", "scene3d")
        index = 0 if inside and not kind.startswith("axis") else -1
        self.doc.Add(kind, name=name, autoadd=False, widget=parent, index=index, **settings)
        return path

    def graph(self, name="graph1", parent=None, margins=(1.5, 0.4, 1.1, 1.3), **settings):
        """`margins`: left, right, top, bottom in cm."""
        left, right, top, bottom = ("%gcm" % m for m in margins)
        settings.setdefault("Border__hide", True)
        settings.setdefault("Background__hide", True)
        return self.add(parent or self.page, "graph", name, leftMargin=left, rightMargin=right,
                        topMargin=top, bottomMargin=bottom, **settings)

    def axis(self, graph, name, label="", low="Auto", high="Auto", kind="axis", grid=False,
             **settings):
        vertical = name.startswith("y")
        settings = {"label": label, "min": low, "max": high,
                    "direction": "vertical" if vertical else "horizontal",
                    "autoMirror": False, "outerticks": True, "MajorTicks__length": "3.5pt",
                    "MinorTicks__length": "2pt", "GridLines__hide": not grid,
                    "GridLines__color": self.grid, "GridLines__style": "solid",
                    "GridLines__width": "0.5pt", "TickLabels__color": self.ink, **settings}
        return self.add(graph, kind, name, **settings)

    def axes(self, graph, xlabel, ylabel, x=("Auto", "Auto"), y=("Auto", "Auto"), xs=None, ys=None):
        self.axis(graph, "x", xlabel, *x, **(xs or {}))
        self.axis(graph, "y", ylabel, *y, **(ys or {}))

    def text(self, parent, name, text, x, y, axes=False, size=None, color=None, **settings):
        settings.setdefault("margin", "0pt")
        if size:
            settings["Text__size"] = "%gpt" % size
        settings["Text__color"] = color or self.ink
        return self.add(parent, "label", name, label=text, xPos=[x], yPos=[y],
                        positioning="axes" if axes else "relative", **settings)

    def title(self, text, below="", x=0.03, y=0.965):
        self.text(self.page, "title", text, x, y, size=11, alignVert="top", Text__bold=True)
        if below:
            height = float(self.doc.Get("/height")[:-2])
            self.text(self.page, "subtitle", below, x, y - 0.5 / height, size=8.5,
                      color=self.muted, alignVert="top")

    def key(self, graph, **settings):
        return self.add(graph, "key", "key1", **{"Border__hide": True, "Background__hide": True,
                                                 "horzPosn": "right", "vertPosn": "top", **settings})

    def colorbar(self, graph, of, label, **settings):
        return self.add(graph, "colorbar", "colorbar1", widgetName=of, label=label, **{
            "direction": "vertical", "horzPosn": "manual", "vertPosn": "centre",
            "horzManual": 1.03, "width": "0.3cm", "fullLength": True, "autoMirror": False,
            "MajorTicks__length": "3pt", "MajorTicks__color": "white", "MinorTicks__hide": True,
            "Border__hide": True, "Line__hide": True, "otherPosition": 1, **settings})

    def colormap(self, name, colors):
        """A color map of the document, evenly from the first color to the last."""
        self.doc.AddCustom("colormap", name, [
            tuple(int(c[i:i + 2], 16) for i in (1, 3, 5)) + (255,) for c in colors])

    def csv(self, columns, suffix="", digits=5, **options):
        """Writes a data file and imports it with a link. In the names, "+-"
        and others follow a dataset for its errors, as Feusz reads them."""
        path = OUT / (self.name + suffix + ".csv")
        columns = {k: list(v) for k, v in columns.items()}

        def show(v):
            if isinstance(v, str):
                return v
            return "" if v != v else "%.*g" % (digits, v)

        with open(path, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f, lineterminator="\n")
            w.writerow([k.split("|")[0] for k in columns])
            for i in range(max(map(len, columns.values()))):
                w.writerow([show(v[i]) if i < len(v) else "" for v in columns.values()])
        self.doc.ImportFileCSV(str(path), linked=True, **options)

    def grid2d(self, name, values, x, y, suffix="", digits=4):
        """Writes a table of values and imports it. The rows of `values` are
        from the lowest y; in the file, as in a picture, from the highest."""
        path = OUT / (self.name + suffix + ".dat")
        np.savetxt(path, values[::-1], fmt="%%.%dg" % digits)
        self.doc.ImportFile2D(str(path), [name], xrange=list(map(float, x)),
                              yrange=list(map(float, y)), linked=True)

    def save(self):
        self.doc.Save(str(OUT / (self.name + ".fsz")))
        self.doc.Export(str(OUT / (self.name + ".png")), dpi=200, backcolor=self.back)
        return self.name


def rng(seed):
    return np.random.default_rng(seed)
