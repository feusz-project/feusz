// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.2) Columns whose values belong to the
// same rows: a sample's name, its temperature and its signal. Rows are
// inserted, deleted and sorted in all of them, shown or not.
//
// Columns say so by a row axis (DataAttributes::rows), a name in their folder
// or the path of one of another folder. Those read from one file, with the
// same number of rows, share them without saying so. Equal lengths alone mean
// nothing.
#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

namespace feusz {

class Dataset;
class Document;
class Operation;

// The path of the row axis column `name` says it has ("run1/points"), or that
// others of its rows name it by; empty if there is none
QString rowAxis(const Document& doc, const QString& name);
// The columns with the same rows as column `name`, itself among them, in the
// order of the tree
QStringList rowColumns(const Document& doc, const QString& name);
// Those of all of `names`, each once: these first
QStringList rowColumns(const Document& doc, const QStringList& names);
// A name for a row axis of `folder` that nothing there has
QString freeRowAxis(const Document& doc, const QString& folder);

// The rows of `names` and of all columns with the same rows changed in one
// step. Those calculated from others follow by themselves. Throws feusz::Error
// if one of them cannot be changed: it is linked to a file, or, to sort them,
// they differ in length.
// (`count` rows without values: columns that nothing shares rows with get
// zeros, as in Veusz)
std::unique_ptr<Operation> insertRowsOperation(const Document& doc, const QStringList& names,
                                               qsizetype row, qsizetype count);
std::unique_ptr<Operation> deleteRowsOperation(const Document& doc, const QStringList& names,
                                               qsizetype row, qsizetype count);
// Sorted by column `part` (0 values, 1 to 3 errors) of `key`, one of them
std::unique_ptr<Operation> sortRowsOperation(const Document& doc, const QStringList& names,
                                             const QString& key, int part, bool descending);
// Column `name` with values `ds`; if there are rows more than before, its other
// columns get as many without values
std::unique_ptr<Operation> columnEditOperation(const Document& doc, const QString& name,
                                               std::shared_ptr<const Dataset> ds,
                                               const QString& descr);

} // namespace feusz
