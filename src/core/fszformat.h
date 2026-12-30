// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.7) What the writer and the reader of
// .fsz have in common.
#pragma once

#include "core/customs.h"

#include <QString>

#include <utility>
#include <vector>

namespace feusz {

class LinkedFile;

namespace fsz {

// The number of the format, the first thing in a document. Rules for it are in
// dev_log/data_structure.md §5.7: it goes up whenever files are written that an
// older version would refuse or take for something else.
inline constexpr int kFormat = 1;

// How File() names what reads a file: "csv" for "ImportFileCSV". Another
// command by its own name. And back.
QString sourceKind(const QString& command);
QString sourceCommand(const QString& kind);

// "origin" of what `link` reads as `name`: without the prefix and the suffix
// of the import; else "/" and all of it. And back.
QString originOf(const LinkedFile& link, const QString& name);
QString nameOfOrigin(const QString& prefix, const QString& suffix, const QString& origin);

// The keys of "document" for the definitions, colours and so on
const std::vector<std::pair<CustomKind, const char*>>& customKeys();

} // namespace fsz
} // namespace feusz
