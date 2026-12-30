// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md) The data of a document as one tree:
// folders with columns, grids, values, functions, operations and folders.
//
// What the things are is in Document::datasets() and Document::parts(), by
// their paths ("run1/time"); no path is in both. Here is what they have in
// common: their order, the folders that are empty, and their quantities and
// units. All of it is changed in undoable steps, as the things are.
#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>

#include "core/parts.h"

#include <map>
#include <memory>
#include <set>
#include <vector>

namespace feusz {

class Dataset;
class Document;
class Operation;
class Setting;

// What describes a column, grid or value (which has a unit only)
struct DataAttributes {
    // what is measured and its unit, with Veusz' markup: for display only
    QString quantity, unit;
    // the row axis it shares with other columns: a name in its folder, or a
    // path to that of another ("../points"). Empty: its own, or that of the
    // table it was read from.
    QString rows = {};
    // What the file it is linked to gave when it was read last. `quantity` and
    // `unit` follow the file while they are the same as these.
    QString fileQuantity = {}, fileUnit = {};
    // Of values that were copied into the document: the file they are from
    // (LinkedFile::origin()), for the record
    QString copiedFrom = {};

    bool isEmpty() const {
        return quantity.isEmpty() && unit.isEmpty() && rows.isEmpty() && fileQuantity.isEmpty() &&
               fileUnit.isEmpty() && copiedFrom.isEmpty();
    }
    bool operator==(const DataAttributes&) const = default;
};

struct DataTreeState {
    // The paths of all things in the order they were made or put; those of
    // folders that are kept though nothing is in them end with "/"
    QStringList order;
    QMap<QString, DataAttributes> attributes; // by path; none is empty

    bool operator==(const DataTreeState&) const = default;
};

// One thing in a folder
struct DataNode {
    enum class Kind { Folder, Dataset, Value, Function, Operation };
    QString path;
    Kind kind = Kind::Folder;
    // (an operation is a folder too: of its results)
    bool isFolder() const { return kind == Kind::Folder || kind == Kind::Operation; }
};

// What is in `folder` ("" the top), in order; those of `kind` "operation"
// come once, not also as a folder
std::vector<DataNode> dataChildren(const Document& doc, const QString& folder);
// (doc.data of Python) What there is to know of the thing or folder `path`,
// but for its values: "kind" ("folder", "operation", "value", "column", "grid",
// "array" or "function"), "quantity", "unit", "rows", and what defines a value
// or function. Empty: nothing has the path.
QVariantMap dataEntry(const Document& doc, const QString& path);
// Everything in `folder` and the folders in it, a folder before what is in it
std::vector<DataNode> dataDescendants(const Document& doc, const QString& folder);
// Whether there is a folder `path` (canonical), empty or not; the top is one
bool isDataFolder(const Document& doc, const QString& path);
// Whether anything has the path: a thing or a folder
bool dataPathTaken(const Document& doc, const QString& path);
// `path`, or it with a number, that nothing has
QString uniqueDataPath(const Document& doc, const QString& path);

// Give things these attributes (by path; all three of each). Throws
// feusz::Error if there is no such thing, or it cannot have them.
std::unique_ptr<Operation> dataAttributesOperation(const Document& doc,
                                                   const std::map<QString, DataAttributes>& now);
// A new empty folder. Throws feusz::Error for a name that is taken or not valid.
std::unique_ptr<Operation> addFolderOperation(const Document& doc, const QString& path);
// Thing or folder `path` put before `before`, in the same folder (empty: last)
std::unique_ptr<Operation> orderDataOperation(const Document& doc, const QString& path,
                                              const QString& before);

// Things and folders, with all in them, given other paths in one step: a
// rename or a move. What refers to them follows, and what they refer to stays
// the same, also outside their folders. `references` false: only the names
// change. Throws feusz::Error if one is not there, a path is taken or not
// valid, or a folder would be in itself. `descr`: of the step. ("run1/" is
// the folder, where a dataset has the name of a folder too)
std::unique_ptr<Operation> moveDataOperation(const Document& doc,
                                             const std::vector<std::pair<QString, QString>>& moves,
                                             const QString& descr = {}, bool references = true);
// The moves that put things and folders `paths` in `folder` ("" the top),
// but those in it already
std::vector<std::pair<QString, QString>> movesInto(const Document& doc, const QStringList& paths,
                                                   const QString& folder);
// `from` with all in it copied as `to`. What it refers to in itself, the copy
// refers to in the copy; the rest stays the same.
std::unique_ptr<Operation> copyDataOperation(const Document& doc, const QString& from,
                                             const QString& to);
// Things and folders with all in them deleted
std::unique_ptr<Operation> removeDataOperation(const Document& doc, const QStringList& paths);

// `expr`, read in folder `from`, as folder `to` has to write it to name the
// same things: those that `renamed` maps by their new names. `own`: words
// with a meaning of their own in it.
QString expressionMoved(const Document& doc, const QString& expr, const QString& from,
                        const QString& to, const std::map<QString, QString>& renamed = {},
                        const QStringList& own = {});
// ... of a text that is a dataset's name or an expression
QString dataMoved(const Document& doc, const QString& text, const QString& from, const QString& to);
// `expr` as typed in folder `scope`: a name that is not there but in a folder
// around it is written as a path from the top, so that it stays that thing
// (data_structure.md §5.3). `partsOnly`: not those of datasets.
QString expressionQualified(const Document& doc, const QString& expr, const QString& scope,
                            const QStringList& own = {}, bool partsOnly = false);

// The same for a text that is a dataset's name or an expression, for a label
// and for all texts of a part
QString dataQualified(const Document& doc, const QString& text, const QString& scope);
QString labelQualified(const Document& doc, const QString& text, const QString& scope);
void qualifyPart(const Document& doc, Part& part, const QString& scope);
// Value `v` for setting `s`, whose names are read in the data scope of its widget
QVariant qualifiedSetting(const Document& doc, const Setting& s, const QVariant& v);
// Thing `name` as an expression in folder `scope` names it: "fit1.a", or
// "`/calibration/k`"
QString expressionReference(const QString& name, const QString& scope);
// The end of Document::namesAtTop(): all names of `doc`, which are from the top
// level, written as the folders of what uses them need
void writeNamesInFolders(Document& doc);

// The folder in which the names in thing `path` are read: its own; for what
// Veusz' commands make of several datasets (histograms, filters, plugins) the top
QString definitionScope(const Document& doc, const QString& path);
QString definitionScope(const Dataset* ds, const QString& path); // (nullptr: a part)

} // namespace feusz
