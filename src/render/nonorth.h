// SPDX-License-Identifier: GPL-3.0-or-later
// Graphs with non-orthogonal axes (Veusz widgets/nonorthgraph.py: polar.py
// Polar and ternary.py Ternary) and the plotters drawn on them
// (nonorthpoint.py NonOrthPoint, nonorthfunction.py NonOrthFunction).
#pragma once

#include "render/displaylist.h"

#include <QRectF>
#include <QStringList>

#include <vector>

namespace feusz {
class Widget;
}

namespace feusz::render {

class Context;
struct PickSet;

// A polar or ternary graph
bool isNonOrthGraph(const Widget& w);

// A plotter of such graphs
bool isNonOrthPlotter(const Widget& w);

// Veusz NonOrthGraph.draw(): the graph `graph` in `bounds` (its parent's
// bounds less its margins): background, axes and children. Returns what
// Feusz could not draw. The points of its plotters for the data picker are
// added to `picks` (Veusz NonOrthPoint and NonOrthFunction pickPoint())
QStringList drawNonOrthGraph(Context& ctx, DisplayList& out, const Widget& graph,
                             const QRectF& bounds, std::vector<PickSet>* picks = nullptr);

// (Feusz, Veusz #582) The symbol of plotter `w` in the key of such a graph, in
// the box (x, y, width, height)
void drawNonOrthKeySymbol(const Context& ctx, DisplayList& out, const Widget& w, double x,
                          double y, double width, double height);

} // namespace feusz::render
