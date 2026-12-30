// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.7) Reading documents as text, as
// core/fszwriter.h writes them. Nothing in them is run, and no other file is
// read: the values of what was imported are in the document.
#pragma once

#include "core/arrayimport.h"
#include "core/vszreader.h"

#include <functional>

namespace feusz {

// The array Stored() names; throws feusz::Error if there is none
using StoredArrays = std::function<ImportArray(const QString& path)>;

// Whether `text` is such a document, not commands (.vsz): it begins with
// "document = "
bool isDocumentText(const QString& text);

// Replace the contents of `doc`. Without success it is left as it was if the
// text itself has a fault, else empty; the result has the line. `directory`: that
// of the document, where the files it names are.
LoadResult loadDocumentText(Document& doc, const QString& text, const QString& directory = {},
                            bool trusted = false, const StoredArrays& arrays = {},
                            bool readFiles = true);

// Whether `text` is a document without data and widgets, or none at all
bool holdsOnlyStyles(const QString& text);

// The default styles of the document `text` in place of those of `doc`, as one
// undo step `descr`; nothing else of it. Gives warnings about settings left out.
// Throws feusz::Error (the document is then unchanged).
QStringList loadDocumentStyles(Document& doc, const QString& text, const QString& descr);

} // namespace feusz
