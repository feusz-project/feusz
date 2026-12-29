// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/datatree.h"

#include "core/analysis.h"
#include "core/datapath.h"
#include "core/derived.h"
#include "core/document.h"
#include "core/error.h"
#include "core/operations.h"
#include "core/pyrepr.h"

#include <QSet>

#include <algorithm>
#include <functional>
#include <map>

namespace feusz {

namespace {

constexpr QChar kSep = datapath::kSeparator;

// The kind of the thing with key `path`, or nullopt
std::optional<DataNode::Kind> thingKind(const Document& doc, const QString& path) {
    if (const Part* p = doc.part(path))
        return std::holds_alternative<Variable>(*p)   ? DataNode::Kind::Value
               : std::holds_alternative<Function>(*p) ? DataNode::Kind::Function
                                                      : DataNode::Kind::Operation;
    if (doc.datasetsByName().count(path))
        return DataNode::Kind::Dataset;
    return std::nullopt;
}

QString titled(const char* text, const QString& path) {
    return QString::fromLatin1(text).arg(path);
}

} // namespace

std::vector<DataNode> dataChildren(const Document& doc, const QString& folder) {
    std::vector<DataNode> out;
    QSet<QString> seen; // (folders with a "/")
    const qsizetype at = folder.isEmpty() ? 0 : folder.size() + 1;
    for (const QString& name : doc.dataTree().order) {
        if (name.size() <= at || !datapath::isWithin(name, folder))
            continue;
        const qsizetype end = name.indexOf(kSep, at);
        const QString path = end < 0 ? name : name.left(end);
        if (end >= 0) {
            // (the results of an operation are in it)
            if (seen.contains(path + kSep) || doc.analysis(path))
                continue;
            seen.insert(path + kSep);
            out.push_back({path, DataNode::Kind::Folder});
        } else if (const auto kind = thingKind(doc, path); kind && !seen.contains(path)) {
            seen.insert(path);
            out.push_back({path, *kind});
        }
    }
    return out;
}

QVariantMap dataEntry(const Document& doc, const QString& path) {
    const auto text = [](const char* s) { return QString::fromLatin1(s); };
    QVariantMap out;
    const auto part = doc.parts().find(path);
    if (const auto ds = doc.datasets().find(path); ds != doc.datasets().end()) {
        const Dataset* d = ds->second.dataset.get();
        const int dims = d->dimensions();
        out[text("kind")] = dims == 2 ? text("grid") : dims == 1 ? text("column") : text("array");
        if (dims == 2) {
            QVariantMap at;
            const auto evaluated = doc.evaluated(path);
            if (const auto* g = dynamic_cast<const Dataset2D*>(evaluated.get())) {
                const auto list = [](const Column& c) {
                    QVariantList l;
                    for (double v : c)
                        l << v;
                    return l;
                };
                const auto add = [&](const Dataset2D::Axis& axis, const QString& name) {
                    if (axis.range)
                        at[name + text("range")] =
                            QVariantList{axis.range->first, axis.range->second};
                    if (axis.edge)
                        at[name + text("edge")] = list(*axis.edge);
                    if (axis.cent)
                        at[name + text("cent")] = list(*axis.cent);
                };
                add(g->xAxis(), text("x"));
                add(g->yAxis(), text("y"));
            }
            out[text("coordinates")] = at;
        }
    } else if (part == doc.parts().end()) {
        if (!isDataFolder(doc, path))
            return {};
        out[text("kind")] = text("folder");
    } else if (const auto* v = std::get_if<Variable>(&part->second)) {
        out[text("kind")] = text("value");
        out[text("type")] = variableKindName(v->kind);
        out[text("format")] = v->format;
        out[text("error")] = v->error;
        double number = 0;
        const bool made = !v->from.isEmpty();
        if (!made && v->kind == Variable::Kind::Number && !plainNumber(v->value, &number))
            out[text("expression")] = v->value;
    } else if (const auto* f = std::get_if<Function>(&part->second)) {
        out[text("kind")] = text("function");
        out[text("expr")] = f->exprs.size() == 1 ? QVariant(f->exprs.front()) : QVariant(f->exprs);
        out[text("over")] = f->over;
        QVariantMap params, domain;
        for (const auto& [name, value] : f->params)
            params[name] = value;
        for (const auto& [name, range] : f->domain)
            domain[name] = QStringList{range.min, range.max};
        out[text("params")] = params;
        out[text("domain")] = domain;
        out[text("implicit")] = f->implicit;
        out[text("format")] = f->format;
    } else {
        const auto& a = std::get<Analysis>(part->second);
        out[text("kind")] = a.isRule() ? text("rule") : text("operation");
        out[text("type")] = a.kind;
        if (a.isRule()) {
            out[text("each")] = a.each.join(text(", "));
            out[text("into")] = a.into;
        }
        out[text("rule")] = a.rule;
    }
    const DataAttributes a = doc.dataAttributes(path);
    out[text("quantity")] = a.quantity;
    out[text("unit")] = a.unit;
    out[text("rows")] = a.rows;
    return out;
}

std::vector<DataNode> dataDescendants(const Document& doc, const QString& folder) {
    // (in one pass: what is in each folder first)
    std::map<QString, std::vector<DataNode>> in;
    QSet<QString> seen; // (folders with a "/")
    for (const QString& name : doc.dataTree().order) {
        if (!datapath::isWithin(name, folder) || name == folder + kSep)
            continue;
        QString parent = folder;
        for (qsizetype end = name.indexOf(kSep, folder.isEmpty() ? 0 : folder.size() + 1); end >= 0;
             end = name.indexOf(kSep, end + 1)) {
            const QString path = name.left(end);
            if (!seen.contains(path + kSep)) {
                seen.insert(path + kSep);
                if (!doc.analysis(path))
                    in[parent].push_back({path, DataNode::Kind::Folder});
            }
            parent = path;
        }
        if (name.endsWith(kSep))
            continue;
        if (const auto kind = thingKind(doc, name); kind && !seen.contains(name)) {
            seen.insert(name);
            in[parent].push_back({name, *kind});
        }
    }
    std::vector<DataNode> out;
    const std::function<void(const QString&)> add = [&](const QString& f) {
        const auto it = in.find(f);
        if (it == in.end())
            return;
        for (const DataNode& n : it->second) {
            out.push_back(n);
            if (n.isFolder())
                add(n.path);
        }
    };
    add(folder);
    return out;
}

bool isDataFolder(const Document& doc, const QString& path) {
    if (path.isEmpty())
        return true;
    const auto& order = doc.dataTree().order;
    return std::any_of(order.begin(), order.end(),
                       [&](const QString& n) { return datapath::isWithin(n, path); });
}

bool dataPathTaken(const Document& doc, const QString& path) {
    return doc.nameTaken(path) || isDataFolder(doc, path);
}

QString uniqueDataPath(const Document& doc, const QString& path) {
    QString out = path;
    for (int i = 2; dataPathTaken(doc, out); ++i)
        out = path + QString::number(i);
    return out;
}

QString definitionScope(const Document& doc, const QString& path) {
    if (doc.namesAtTop())
        return {};
    const auto ds = doc.part(path) ? nullptr : doc.dataset(path);
    return definitionScope(ds.get(), path);
}

QString definitionScope(const Dataset* ds, const QString& path) {
    if (ds && !dynamic_cast<const DatasetExpression*>(ds) &&
        !dynamic_cast<const Dataset2DExpression*>(ds) &&
        !dynamic_cast<const Dataset2DXYZExpression*>(ds) &&
        !dynamic_cast<const Dataset2DXYFunc*>(ds))
        return {};
    return datapath::folderOf(datapath::canonical(path));
}

std::unique_ptr<Operation>
dataAttributesOperation(const Document& doc, const std::map<QString, DataAttributes>& given) {
    std::map<QString, DataAttributes> now;
    QStringList told;
    for (const auto& [name, a] : given) {
        const QString key = datapath::canonical(name);
        const auto kind = thingKind(doc, key);
        if (!kind || *kind == DataNode::Kind::Function || *kind == DataNode::Kind::Operation)
            throw Error(titled("There is no column, grid or value '%1'", name));
        if (*kind == DataNode::Kind::Value && !(a.quantity.isEmpty() && a.rows.isEmpty()))
            throw Error(titled("'%1' is one value, which has a unit but no quantity or rows", name));
        if (!a.rows.isEmpty()) {
            if (doc.dataset(key)->dimensions() != 1)
                throw Error(titled("'%1' is not a column, and has no rows to share", name));
            const auto axis = datapath::resolve(a.rows, datapath::folderOf(key));
            if (!axis || a.rows.contains(QLatin1Char('`')))
                throw Error(QStringLiteral("'%1' cannot name the rows of '%2'").arg(a.rows, name));
        }
        now[key] = a;
        QStringList args{pyReprString(key)};
        const auto add = [&](const char* arg, const QString& v) {
            args << QLatin1String(arg) + QLatin1Char('=') + pyReprString(v);
        };
        const DataAttributes was = doc.dataAttributes(key);
        if (a.quantity != was.quantity)
            add("quantity", a.quantity);
        if (a.unit != was.unit)
            add("unit", a.unit);
        if (a.rows != was.rows)
            add("rows", a.rows);
        if (args.size() > 1)
            told << QStringLiteral("SetDataAttributes(%1)").arg(args.join(QStringLiteral(", ")));
    }
    return std::make_unique<OperationDataTreeSet>(
        QStringLiteral("change unit"),
        [now](const Document&, DataTreeState& tree) {
            for (const auto& [key, a] : now)
                if (a.isEmpty())
                    tree.attributes.remove(key);
                else
                    tree.attributes[key] = a;
        },
        told);
}

std::unique_ptr<Operation> addFolderOperation(const Document& doc, const QString& path) {
    if (const QString why = datapath::nameProblem(path); !why.isEmpty())
        throw Error(QStringLiteral("'%1' is not a valid folder: %2").arg(path, why));
    const QString key = datapath::canonical(path);
    if (dataPathTaken(doc, key))
        throw Error(titled("The name '%1' is used already", key));
    for (QString f = datapath::folderOf(key); !f.isEmpty(); f = datapath::folderOf(f))
        if (doc.analysis(f))
            throw Error(titled("'%1' is an operation: only its results are in it", f));
    return std::make_unique<OperationDataTreeSet>(
        QStringLiteral("new folder"),
        [key](const Document&, DataTreeState& tree) { tree.order << key + kSep; },
        QStringList{QStringLiteral("AddFolder(%1)").arg(pyReprString(key))});
}

std::unique_ptr<Operation> orderDataOperation(const Document& doc, const QString& path,
                                              const QString& before) {
    const QString key = datapath::canonical(path), next = datapath::canonical(before);
    if (key.isEmpty() || !dataPathTaken(doc, key))
        throw Error(titled("There is no '%1' in the data", path));
    if (!before.trimmed().isEmpty() &&
        (!dataPathTaken(doc, next) || datapath::folderOf(next) != datapath::folderOf(key)))
        throw Error(QStringLiteral("'%1' is not in the folder of '%2'").arg(before, path));
    return std::make_unique<OperationDataTreeSet>(
        QStringLiteral("change order"),
        [key, next](const Document&, DataTreeState& tree) {
            if (key == next)
                return;
            const auto in = [](const QString& n, const QString& thing) {
                return n == thing || datapath::isWithin(n, thing);
            };
            QStringList moved, rest;
            for (const QString& n : std::as_const(tree.order))
                (in(n, key) ? moved : rest) << n;
            qsizetype at = rest.size();
            for (qsizetype i = 0; i < rest.size() && !next.isEmpty(); ++i)
                if (in(rest[i], next)) {
                    at = i;
                    break;
                }
            tree.order = rest.mid(0, at) + moved + rest.mid(at);
        },
        QStringList{QStringLiteral("OrderData(%1, before=%2)")
                        .arg(pyReprString(key), pyReprString(next))});
}

std::unique_ptr<Operation> removeDataOperation(const Document& doc, const QStringList& paths) {
    std::set<QString> gone, folders;
    QStringList keys;
    for (const QString& path : paths) {
        const QString key = datapath::canonical(path);
        const bool thing = doc.nameTaken(key), folder = !key.isEmpty() && isDataFolder(doc, key);
        if (key.isEmpty() || (!thing && !folder))
            throw Error(titled("There is no '%1' in the data", path));
        if (const Analysis* a = doc.analysis(key);
            a && !a->rule.isEmpty() &&
            std::none_of(paths.begin(), paths.end(), [&](const QString& p) {
                return datapath::isWithin(a->rule, datapath::canonical(p)) ||
                       datapath::canonical(p) == a->rule ||
                       (datapath::canonical(p) != key && datapath::isWithin(key, datapath::canonical(p)));
            }))
            throw Error(QStringLiteral("'%1' is made by rule '%2', and goes with it")
                            .arg(key, a->rule));
        keys << key;
        if (thing)
            gone.insert(key);
        // (a dataset may have the name of a folder in a document of Veusz)
        if (folder && (!thing || doc.analysis(key))) {
            folders.insert(key);
            for (const DataNode& n : dataDescendants(doc, key))
                if (n.kind != DataNode::Kind::Folder)
                    gone.insert(n.path);
        }
    }
    OperationDatasetsSet::Datasets datasets;
    OperationPartsSet::New parts;
    for (const QString& name : gone) {
        if (const QString op = madeBy(doc, name); !op.isEmpty()) {
            if (!gone.count(op))
                throw Error(QStringLiteral("'%1' is made by operation '%2', and goes with it")
                                .arg(name, op));
            continue;
        }
        if (doc.part(name))
            parts[name] = std::nullopt;
        else
            datasets[name] = nullptr;
    }
    const QString descr = keys.size() == 1 && folders.empty()
                              ? QStringLiteral("delete '%1'").arg(keys.first())
                              : folders.empty() ? QStringLiteral("delete data")
                                                : QStringLiteral("delete folder");
    auto op = std::make_unique<OperationMultiple>(descr);
    op->tellAs({QStringLiteral("RemoveData(%1)")
                    .arg(keys.size() == 1 ? pyReprString(keys.first()) : pyRepr(keys))});
    if (!parts.empty())
        op->add(std::make_unique<OperationPartsSet>(std::move(parts), descr));
    if (!datasets.empty())
        op->add(std::make_unique<OperationDatasetsSet>(std::move(datasets), descr));
    if (!folders.empty())
        op->add(std::make_unique<OperationDataTreeSet>(
            descr, [folders](const Document&, DataTreeState& tree) {
                tree.order.removeIf([&](const QString& n) {
                    return n.endsWith(kSep) &&
                           std::any_of(folders.begin(), folders.end(), [&](const QString& f) {
                               return datapath::isWithin(n, f);
                           });
                });
            }));
    return op;
}

} // namespace feusz
