// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.6) AXISTITLE() in the text of an axis
// or colour bar: the quantity and unit of the data on it.
#pragma once

#include <QString>
#include <QStringList>

#include <vector>

namespace feusz {
class Document;
class Widget;
} // namespace feusz

namespace feusz::render {

// The datasets that plots which are not hidden have on `axis`, an axis, 3D axis
// or colour bar, by their paths, in the order of the plots and without
// repeating any. Expressions of a plot are none.
QStringList dataOnAxis(const Document& doc, const Widget& axis);

// "Time (s)", "Voltage A, Voltage B (mV)", "Current (mA), Voltage (mV)": all
// quantities on `axis` with their units in the style of the document
// (its setting "unitStyle"). A thing with a unit but no quantity goes by its
// name; one with neither does if nothing on the axis has either. Empty if there
// are no data.
QString axisTitle(const Document& doc, const Widget& axis);

// `quantity` and `unit` in the style of `doc`
QString withUnit(const Document& doc, const QString& quantity, const QString& unit);

// Whether `w` can have such a title
bool canHaveAxisTitle(const Widget& w);

// Whether `expr`, of a label, is AXISTITLE(), which needs no Python
bool isAxisTitleCall(const QString& expr);

} // namespace feusz::render
