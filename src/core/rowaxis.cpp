// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/rowaxis.h"

#include "core/datapath.h"
#include "core/dataset.h"
#include "core/datasetedit.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/error.h"
#include "core/linkedfile.h"
#include "core/operations.h"

#include <limits>

namespace feusz {

namespace {

// The axis `name` names itself
QString namedAxis(const Document& doc, const QString& name) {
    const QString rows = doc.dataTree().attributes.value(name).rows;
    return rows.isEmpty() ? QString()
                          : datapath::resolve(rows, datapath::folderOf(name)).value_or(QString());
}

bool isColumn(const Document& doc, const QString& name) {
    const auto ds = doc.dataset(name);
    return ds && ds->dimensions() == 1;
}

const LinkedFile* linkOf(const Document& doc, const QString& name) {
    const auto it = doc.datasets().find(name);
    return it == doc.datasets().end() ? nullptr : it->second.link.get();
}

// `ds` with `count` rows more that have no values
std::shared_ptr<const Dataset> withEmptyRows(const Dataset& ds, qsizetype row, qsizetype count) {
    const qsizetype first = std::min(row, ds.size());
    auto out = datasetedit::withRowsInserted(ds, first, count);
    if (dynamic_cast<const DatasetText*>(&ds))
        return out;
    const double none = std::numeric_limits<double>::quiet_NaN();
    std::vector<datasetedit::CellEdit> edits;
    for (qsizetype i = 0; i < count; ++i)
        edits.push_back({0, first + i, none});
    return datasetedit::withValues(*out, edits);
}

// The columns to change for `names`; `why` tells what is refused
QStringList changeable(const Document& doc, const QStringList& names, const QString& why) {
    QStringList out;
    for (const QString& name : rowColumns(doc, names)) {
        const auto ds = doc.dataset(name);
        if (!ds || !datasetEditable(*ds))
            continue; // (calculated)
        if (linkOf(doc, name))
            throw Error(QStringLiteral("%1: '%2' has the same rows and is linked to a file. "
                                       "Unlink it first").arg(why, name));
        out << name;
    }
    if (out.isEmpty())
        throw Error(QStringLiteral("%1: there is no column that can be edited").arg(why));
    return out;
}

QString descriptionFor(const QString& what, const QStringList& names, const QStringList& all) {
    return all.size() > names.size()
               ? QStringLiteral("%1 of %2 columns").arg(what).arg(all.size())
               : what;
}

} // namespace

QString rowAxis(const Document& doc, const QString& name) {
    if (const QString own = namedAxis(doc, name); !own.isEmpty())
        return own;
    // (rows='time' of others, where time itself does not say it)
    for (const auto& [other, a] : doc.dataTree().attributes.asKeyValueRange())
        if (!a.rows.isEmpty() && namedAxis(doc, other) == name)
            return name;
    return {};
}

QStringList rowColumns(const Document& doc, const QString& name) {
    if (!isColumn(doc, name))
        return {name};
    const QString axis = rowAxis(doc, name);
    const LinkedFile* link = linkOf(doc, name);
    if (axis.isEmpty() && !link)
        return {name};
    const qsizetype size = link ? doc.dataset(name)->size() : 0;
    QStringList out;
    for (const QString& other : doc.dataTree().order) {
        if (other == name) {
            out << other;
            continue;
        }
        const QString its = axis.isEmpty() ? QString() : namedAxis(doc, other);
        const bool same =
            !axis.isEmpty() ? its == axis || (its.isEmpty() && other == axis)
                            : linkOf(doc, other) == link && rowAxis(doc, other).isEmpty() &&
                                  isColumn(doc, other) && doc.dataset(other)->size() == size;
        if (same && isColumn(doc, other))
            out << other;
    }
    return out;
}

QStringList rowColumns(const Document& doc, const QStringList& names) {
    QStringList out = names;
    for (const QString& name : names)
        for (const QString& other : rowColumns(doc, name))
            if (!out.contains(other))
                out << other;
    return out;
}

QString freeRowAxis(const Document& doc, const QString& folder) {
    for (int i = 1;; ++i) {
        const QString axis = i == 1 ? QStringLiteral("points") : QStringLiteral("points%1").arg(i);
        const QString path = datapath::joined(folder, axis);
        bool used = dataPathTaken(doc, path);
        for (const auto& [other, a] : doc.dataTree().attributes.asKeyValueRange())
            used = used || (!a.rows.isEmpty() && namedAxis(doc, other) == path);
        if (!used)
            return axis;
    }
}

std::unique_ptr<Operation> insertRowsOperation(const Document& doc, const QStringList& names,
                                               qsizetype row, qsizetype count) {
    const QStringList all = changeable(doc, names, QStringLiteral("Rows are not inserted"));
    auto op = std::make_unique<OperationMultiple>(
        descriptionFor(QStringLiteral("insert rows"), names, all));
    for (const QString& name : all) {
        const auto ds = doc.dataset(name);
        if (ds->size() < row)
            continue;
        op->add(std::make_unique<OperationDatasetEdit>(
            name,
            rowColumns(doc, name).size() > 1 ? withEmptyRows(*ds, row, count)
                                             : datasetedit::withRowsInserted(*ds, row, count),
            op->description()));
    }
    return op;
}

std::unique_ptr<Operation> deleteRowsOperation(const Document& doc, const QStringList& names,
                                               qsizetype row, qsizetype count) {
    const QStringList all = changeable(doc, names, QStringLiteral("Rows are not deleted"));
    auto op = std::make_unique<OperationMultiple>(
        descriptionFor(QStringLiteral("delete rows"), names, all));
    for (const QString& name : all)
        if (const auto ds = doc.dataset(name); ds->size() > row)
            op->add(std::make_unique<OperationDatasetEdit>(
                name, datasetedit::withRowsDeleted(*ds, row, count), op->description()));
    return op;
}

std::unique_ptr<Operation> sortRowsOperation(const Document& doc, const QStringList& names,
                                             const QString& key, int part, bool descending) {
    const QStringList all = changeable(doc, names, QStringLiteral("Not sorted"));
    const auto by = doc.evaluated(key);
    if (!by || by->dimensions() != 1)
        throw Error(QStringLiteral("Not sorted: '%1' is not a column").arg(key));
    for (const QString& name : all)
        if (doc.dataset(name)->size() != by->size())
            throw Error(QStringLiteral("Not sorted: '%1' differs in length").arg(name));
    const auto order = datasetedit::sortOrder(*by, part, descending);
    auto op = std::make_unique<OperationMultiple>(
        descriptionFor(QStringLiteral("sort rows"), names, all));
    for (const QString& name : all)
        op->add(std::make_unique<OperationDatasetEdit>(
            name, datasetedit::withRowsOrdered(*doc.dataset(name), order), op->description()));
    return op;
}

std::unique_ptr<Operation> columnEditOperation(const Document& doc, const QString& name,
                                               std::shared_ptr<const Dataset> ds,
                                               const QString& descr) {
    const auto was = doc.dataset(name);
    const qsizetype size = ds ? ds->size() : 0;
    const bool longer = was && was->dimensions() == 1 && size > was->size();
    auto one = std::make_unique<OperationDatasetEdit>(name, std::move(ds), descr);
    if (!longer)
        return one;
    auto op = std::make_unique<OperationMultiple>(descr);
    op->add(std::move(one));
    for (const QString& other : rowColumns(doc, name))
        if (const auto also = doc.dataset(other); other != name && datasetEditable(*also) &&
                                                  !linkOf(doc, other) && also->size() < size)
            op->add(std::make_unique<OperationDatasetEdit>(
                other, withEmptyRows(*also, also->size(), size - also->size()), descr));
    return op;
}

} // namespace feusz
