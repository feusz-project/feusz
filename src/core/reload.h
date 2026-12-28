// SPDX-License-Identifier: GPL-3.0-or-later
// Reloading the datasets linked to files (Veusz
// Document.reloadLinkedDatasets() and LinkedFileBase.reloadLinks()).
#pragma once

#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace feusz {

class Document;
class LinkedFile;

// Veusz Document.getLinkedFiles(): the files datasets (and variables) are linked to, each
// once, only those named in `filenames` if given
std::vector<std::shared_ptr<const LinkedFile>>
linkedFiles(const Document& doc, const QSet<QString>* filenames = nullptr);

struct ReloadResult {
    QStringList read;          // datasets (and variables) read, sorted
    QMap<QString, int> errors; // conversions failed, by dataset
    QStringList problems;      // files that could not be read again
    QStringList warnings;      // of files that were (by plugins)
};

// Each linked file imported again with its parameters into an empty
// document; the datasets linked to it are replaced by those read (with
// their tags kept), except where an unlinked dataset has the name. A
// file that fails leaves its datasets, which count one error each. One
// undoable step ("reload linked datasets"), if anything changed. (Feusz)
// Variables read by a user's plugin are among them.
ReloadResult reloadLinkedDatasets(Document& doc, const QSet<QString>* filenames = nullptr);

// (Feusz) The linked files that were not read when the document was opened,
// whose saved values it has (LinkedFile::problem()), each told in a sentence
QStringList linksNotRead(const Document& doc);

} // namespace feusz
