// SPDX-License-Identifier: GPL-3.0-or-later
// Covariance ellipses (Veusz widgets/covariance.py Covariance): the ellipse
// of one standard deviation of each point's covariance matrix, or a single
// one of the data themselves.
#pragma once

#include "render/displaylist.h"

#include <QRectF>
#include <QString>

#include <array>

namespace feusz {
class Document;
class Widget;
} // namespace feusz

namespace feusz::render {

class Axis;
class Context;

// Veusz Covariance.getRange(): widens `range` with the ellipses on the axis
// of `dep` ("sx" or "sy"). False if Feusz cannot know them.
bool covarianceRange(const Document& doc, const Widget& plotter, const QString& dep, bool logAxis,
                     std::array<double, 2>& range);

// Draws the ellipses against the axes in the bounds `posn`. Returns why
// Feusz cannot draw them (nothing is drawn then), or an empty string.
QString drawCovariance(const Context& ctx, DisplayList& out, const Widget& plotter, Axis& xaxis,
                       Axis& yaxis, const QRectF& posn);

} // namespace feusz::render
