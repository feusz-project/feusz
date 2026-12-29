// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.10) The quantities and units that
// files tell of what is imported from them.
#pragma once

#include "core/datatree.h"

#include <QString>

#include <map>
#include <optional>

namespace feusz {

// By the names of the datasets
using ImportedAttributes = std::map<QString, DataAttributes>;

// Text of a file as a label shows it: its characters as they are ("air_temp"
// has no subscript), unless it has markup ("s^{-1}", "\mu") already
QString plainAsLabel(const QString& text);

// A unit of a file as a label: exponents raised ("m s-1", "W/m**2"), one
// pair of brackets around it left out. Empty for what says that there is
// none ("1", "-", "dimensionless").
QString unitAsLabel(const QString& text);

// The quantity and unit that a file gives, as they are in the document
DataAttributes attributesOfFile(const QString& quantity, const QString& unit);

// Whether two units are the same but for how they are written ("s-1" and
// "s^{-1}")
bool sameUnit(const QString& a, const QString& b);

// The name and unit of a header such as "Time (s)", "Time [s]" or
// "Time / s"; none if it has no unit
struct HeaderUnit {
    QString name, unit;
};
std::optional<HeaderUnit> splitHeader(const QString& header);

} // namespace feusz
