// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.7) Documents as text: .fsz.
//
// Three assignments of nested dicts, "document", "data" and "figure", in
// Python's syntax, which core/fszreader.h reads and nothing runs. The same
// document always gives the same text. In .fszh5 the arrays are apart.
#pragma once

#include "core/dataset.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace feusz {

class Document;

// Whether what was read from files stays linked to them, without its values: a
// file is the only place of its data. Or the values are put in the document,
// which then needs no file, and only the record of where they are from.
enum class LinkedData { Linked, Embedded };

// An array that is not in the text, but where this says: Stored('/data/a/values').
// One of the pointers is set, to what `owner` has.
struct StoredArray {
    QString path;
    std::shared_ptr<const Dataset> owner;
    const Column* numbers = nullptr;
    const std::vector<Column>* rows = nullptr;
    const QStringList* texts = nullptr;
    std::vector<qsizetype> shape = {}; // of `numbers`, if they are not one column
    QString quantity = {}, unit = {};  // for other programs that read the file
};

// `doc` as text. Files are named relative to `saveDir`, if given. With `arrays`
// these are put there instead of the text.
QString documentSaveText(const Document& doc, const QString& saveDir = {},
                         LinkedData linked = LinkedData::Linked,
                         std::vector<StoredArray>* arrays = nullptr);

// Only the default styles of `doc`: a document that has nothing else
QString documentStyleText(const Document& doc);

} // namespace feusz
