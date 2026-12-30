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
class Operation;

// Veusz Document.getLinkedFiles(): the files datasets (and variables) are linked to, each
// once, only those named in `filenames` if given
std::vector<std::shared_ptr<const LinkedFile>>
linkedFiles(const Document& doc, const QSet<QString>* filenames = nullptr);

struct ReloadResult {
    QStringList read;          // datasets (and variables) read, sorted
    QMap<QString, int> errors; // conversions failed, by dataset
    QStringList problems;      // files that could not be read again
    QStringList warnings;      // of files that were (by plugins)
    // (Feusz, data_structure.md §5.7) those the file gives no more (a column's
    // header is gone), which had values until now and have none then, and those
    // that are of another kind now ("T: text, was numeric")
    QStringList missing, changed;
    // files that are not as when they were read last
    QStringList changedFiles;

    // Whether what refers to the data may not mean the same any more
    bool needsConsent() const { return !missing.isEmpty() || !changed.isEmpty(); }
};

// What reloading would do. Nothing of the document is changed until apply().
class ReloadPlan {
public:
    ReloadPlan();
    ~ReloadPlan();
    ReloadPlan(ReloadPlan&&) noexcept;
    ReloadPlan& operator=(ReloadPlan&&) noexcept;

    ReloadResult result;
    // Throws feusz::Error if the document was changed since
    void apply(Document& doc);

private:
    friend ReloadPlan planReload(const Document&, const QSet<QString>*, bool);
    std::unique_ptr<Operation> m_op; // (nullptr: nothing to change)
    quint64 m_changeset = 0;
};
// `onlyKnown`: what the document has of the files, nothing else in them
// (when it is opened)
ReloadPlan planReload(const Document& doc, const QSet<QString>* filenames = nullptr,
                      bool onlyKnown = false);

// Each linked file imported again with its parameters into an empty
// document; the datasets linked to it are replaced by those read (with
// their tags kept), except where an unlinked dataset has the name. A
// file that fails leaves its datasets, which count one error each. (Feusz)
// What the file no longer has is missing then (DatasetEntry::missing): values of
// another state of the file are never mixed with those it has. One
// undoable step ("reload linked datasets"), if anything changed. (Feusz)
// Variables read by a user's plugin are among them.
ReloadResult reloadLinkedDatasets(Document& doc, const QSet<QString>* filenames = nullptr);

// (Feusz) What is linked to files that did not give it, a sentence for each file
QStringList missingData(const Document& doc);

} // namespace feusz
