// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fszwriter.h"

#include "core/analysis.h"
#include "core/datapath.h"
#include "core/datasetedit.h"
#include "core/dates.h"
#include "core/derived.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/fszformat.h"
#include "core/linkedfile.h"
#include "core/pyrepr.h"
#include "core/setting.h"
#include "core/widget.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <functional>

namespace feusz {

namespace {

constexpr int kLineLength = 100;

QString quoted(const QString& s) { return pyReprString(s); }

// The shortest text of the same number
QString numberText(double v) {
    if (std::isfinite(v) && std::fabs(v) < 1e15 && v == std::trunc(v) && !(v == 0 && std::signbit(v)))
        return QString::number(qlonglong(v));
    return pyReprFloat(v);
}

// An expression: as it is written if it is a plain number, which Python and
// the reader take as one
QString expressionText(const QString& e) {
    static const QRegularExpression number(
        QRegularExpression::anchoredPattern(QStringLiteral(R"(-?(0|[1-9]\d*)(\.\d*)?([eE][-+]?\d+)?)")));
    return number.match(e).hasMatch() ? e : QStringLiteral("Expression(%1)").arg(quoted(e));
}

// A call or a dict, one line if it fits, else one for each part
class Text {
public:
    explicit Text(int indent) : m_indent(indent) {}
    int inner() const { return m_indent + 1; }
    void add(const QString& part) { m_parts << part; }
    void add(const char* name, const QString& value) {
        m_parts << QLatin1String(name) + QLatin1Char('=') + value;
    }
    bool isEmpty() const { return m_parts.isEmpty(); }
    // always over lines: what a dict of things is
    QString over(const QString& open, const QString& close) const {
        if (m_parts.isEmpty())
            return open + close;
        const QString pad(4 * (m_indent + 1), QLatin1Char(' '));
        qsizetype size = open.size() + close.size() + 8;
        for (const QString& p : m_parts)
            size += pad.size() + p.size() + 2;
        QString out;
        out.reserve(size);
        out += open;
        out += QLatin1Char('\n');
        for (const QString& p : m_parts) {
            out += pad;
            out += p;
            out += QLatin1String(",\n");
        }
        out += QString(4 * m_indent, QLatin1Char(' '));
        out += close;
        return out;
    }
    // on one line if it is short
    QString fit(const QString& open, const QString& close) const {
        const QString line = open + m_parts.join(QLatin1String(", ")) + close;
        return line.size() + 4 * m_indent <= kLineLength - 16 && !line.contains(QLatin1Char('\n'))
                   ? line
                   : over(open, close);
    }
    QString call(const QString& name) const {
        return name + QLatin1Char('(') + m_parts.join(QLatin1String(", ")) + QLatin1Char(')');
    }

private:
    int m_indent;
    QStringList m_parts;
};

// "[1, 2, 3]" with its lines broken
QString listText(qsizetype size, int indent, const std::function<void(qsizetype, QString&)>& item) {
    QString out = QStringLiteral("[");
    const QString pad = QLatin1Char('\n') + QString(4 * indent, QLatin1Char(' '));
    qsizetype line = 4 * indent; // (where the last line would end, about)
    for (qsizetype i = 0; i < size; ++i) {
        const qsizetype before = out.size();
        item(i, out);
        if (i + 1 < size)
            out += QLatin1Char(',');
        const qsizetype length = out.size() - before;
        if (i && line + length + 1 > kLineLength) {
            out.insert(before, pad);
            line = pad.size() - 1 + length;
        } else {
            if (i)
                out.insert(before, QLatin1Char(' '));
            line += length + (i ? 1 : 0);
        }
    }
    return out + QLatin1Char(']');
}

QString numbersText(const Column& c, int indent) {
    return listText(qsizetype(c.size()), indent,
                    [&](qsizetype i, QString& out) { out += numberText(c[size_t(i)]); });
}

QString textsText(const QStringList& texts, int indent) {
    return listText(texts.size(), indent,
                    [&](qsizetype i, QString& out) { out += quoted(texts[i]); });
}

// Any value; `indent`: that of the line it is on
QString valueText(const QVariant& v, int indent) {
    const bool dict = v.typeId() == QMetaType::QVariantMap;
    if (!dict && v.typeId() != QMetaType::QVariantList && v.typeId() != QMetaType::QStringList)
        return pyRepr(v);
    Text t(indent);
    if (dict) {
        for (const auto& [key, value] : v.toMap().asKeyValueRange())
            t.add(quoted(key) + QStringLiteral(": ") + valueText(value, t.inner()));
        return t.fit(QStringLiteral("{"), QStringLiteral("}"));
    }
    const QVariantList items = v.toList();
    return listText(items.size(), t.inner(),
                    [&](qsizetype i, QString& out) { out += pyRepr(items[i]); });
}

class Writer {
public:
    Writer(const Document& doc, const QString& saveDir, LinkedData linked,
           std::vector<StoredArray>* arrays)
        : m_doc(doc), m_saveDir(saveDir), m_linked(linked == LinkedData::Linked), m_arrays(arrays) {
        makeTree();
        if (m_linked)
            placeSources();
    }

    QString text() {
        QString out = QStringLiteral(
            "# A Feusz document. This is the syntax of Python, but it is read, not run.\n\n");
        out += QStringLiteral("document = ") + documentText() + QLatin1Char('\n');
        if (!m_top.children.empty() || m_sources.contains(QString()))
            out += QStringLiteral("\ndata = ") + folderText(m_top, QString(), 0) + QLatin1Char('\n');
        out += QStringLiteral("\nfigure = ") + widgetText(*m_doc.root(), 0) + QLatin1Char('\n');
        return out;
    }

    static QString styleText(const Document& doc) {
        Text settings(1);
        for (const auto& node : doc.root()->settings().children())
            if (node->isGroup() && node->name() == QLatin1String("StyleSheet"))
                if (const QString in = settingsText(
                        *static_cast<const SettingsGroup*>(node.get()), settings.inner());
                    !in.isEmpty())
                    settings.add(quoted(node->name()) + QStringLiteral(": ") + in);
        Text figure(0);
        figure.add(quoted(doc.root()->typeName()));
        if (!settings.isEmpty())
            figure.add(settings.fit(QStringLiteral("{"), QStringLiteral("}")));
        return QStringLiteral("# Default styles for Feusz. This is the syntax of Python, but it is "
                              "read, not run.\n\ndocument = {'format': %1}\n\nfigure = %2\n")
            .arg(fsz::kFormat)
            .arg(figure.fit(QStringLiteral("Widget("), QStringLiteral(")")));
    }

private:
    // --- the data as a tree
    struct Node {
        QString name, path;
        bool thing = false;  // (a folder may have the name of a thing, in documents of Veusz)
        bool folder = false; // also if it is empty
        std::vector<std::unique_ptr<Node>> children;
        QHash<QString, Node*> byName;
    };

    Node* nodeOf(const QString& path) {
        Node* at = &m_top;
        for (const QString& part : path.split(datapath::kSeparator)) {
            at->folder = true;
            Node*& next = at->byName[part];
            if (!next) {
                at->children.push_back(std::make_unique<Node>());
                next = at->children.back().get();
                next->name = part;
                next->path = datapath::joined(at->path, part);
            }
            at = next;
        }
        return at;
    }

    void makeTree() {
        m_top.folder = true;
        for (const QString& name : m_doc.dataTree().order) {
            if (name.endsWith(datapath::kSeparator)) {
                nodeOf(name.chopped(1))->folder = true;
            } else if (m_doc.datasets().count(name) || m_doc.parts().count(name)) {
                // (what an operation makes, with the operation)
                const QString op = madeBy(m_doc, name);
                if (op.isEmpty())
                    nodeOf(name)->thing = true;
                else
                    m_outputs[op] << name.mid(op.size() + 1);
            }
        }
    }

    // --- the files
    struct Source {
        const LinkedFile* link;
        QString folder;
        qsizetype index; // among those of the folder
    };

    std::shared_ptr<const LinkedFile> linkOf(const QString& name) const {
        if (const auto it = m_doc.datasets().find(name); it != m_doc.datasets().end())
            return it->second.link;
        const Variable* v = m_doc.variable(name);
        return v ? v->link : nullptr;
    }

    // Each file is a source of the folder that has all that was read from it
    void placeSources() {
        std::vector<const LinkedFile*> order;
        QHash<const LinkedFile*, QString> folders;
        for (const QString& name : m_doc.dataTree().order) {
            const auto link = linkOf(name);
            if (!link)
                continue;
            const QString folder = datapath::folderOf(name);
            if (!folders.contains(link.get())) {
                order.push_back(link.get());
                folders[link.get()] = folder;
            } else {
                QString& common = folders[link.get()];
                while (!datapath::isWithin(folder, common) && folder != common)
                    common = datapath::folderOf(common);
            }
            m_read[link.get()].insert(name);
        }
        for (const LinkedFile* link : order) {
            auto& here = m_sources[folders[link]];
            m_places[link] = {link, folders[link], qsizetype(here.size())};
            here.push_back(link);
        }
    }

    // "origin", what `name` is called in its file; empty if it is of none
    QString originText(const QString& name) const {
        const auto link = m_linked ? linkOf(name) : nullptr;
        if (!link)
            return {};
        QString read = name;
        for (const auto& [from, to] :
             link->params().value(QStringLiteral("renames")).toMap().asKeyValueRange())
            if (datapath::canonical(to.toString()) == name)
                read = from;
        const QString text = quoted(fsz::originOf(*link, read));
        const Source& place = m_places[link.get()];
        // (of the nearest folder around it with a source, and its first)
        QString nearest = datapath::folderOf(name);
        while (!nearest.isEmpty() && !m_sources.contains(nearest))
            nearest = datapath::folderOf(nearest);
        if (place.folder != nearest)
            return QStringLiteral("(%1, %2, %3)")
                .arg(quoted(QLatin1Char('/') + place.folder))
                .arg(place.index)
                .arg(text);
        return place.index ? QStringLiteral("(%1, %2)").arg(place.index).arg(text) : text;
    }

    QString sourceText(const LinkedFile& link, int indent) const {
        const QString kind = fsz::sourceKind(link.command());
        QString file = link.filename();
        if (!m_saveDir.isEmpty())
            file = relativeFilePath(file, m_saveDir);
        Text t(indent);
        t.add(quoted(kind));
        t.add(quoted(file.replace(QLatin1Char('\\'), QLatin1Char('/'))));
        QVariantMap options = link.options();
        // (the names of what is not in the document now: a reload may give it)
        QVariantMap renames;
        const QSet<QString> read = m_read.value(&link);
        for (const auto& [from, to] :
             link.params().value(QStringLiteral("renames")).toMap().asKeyValueRange())
            if (!read.contains(datapath::canonical(to.toString())))
                renames[from] = to;
        if (!renames.isEmpty())
            options[QStringLiteral("renames")] = renames;
        if (!options.isEmpty())
            t.add(valueText(options, t.inner()));
        if (link.isByPlugin())
            t.add("reader", valueText(link.reader(), t.inner()));
        if (link.contents().size >= 0)
            t.add("size", QString::number(link.contents().size));
        if (!link.contents().sha256.isEmpty())
            t.add("sha256", quoted(link.contents().sha256));
        return t.fit(QStringLiteral("File("), QStringLiteral(")"));
    }

    // --- things
    QString folderText(const Node& node, const QString& path, int indent) {
        const std::vector<const LinkedFile*> sources = m_sources.value(path);
        const int inner = sources.empty() ? indent : indent + 1;
        Text items(inner);
        for (const auto& child : node.children) {
            if (child->thing)
                items.add(quoted(child->name) + QStringLiteral(": ") +
                          thingText(*child, items.inner()));
            // (an operation has what else is in its folder with it)
            if (child->folder && !m_doc.analysis(child->path))
                items.add(quoted(child->thing ? child->name + QLatin1Char('/') : child->name) +
                          QStringLiteral(": ") + folderText(*child, child->path, items.inner()));
        }
        const QString dict = items.over(QStringLiteral("{"), QStringLiteral("}"));
        if (sources.empty())
            return dict;
        Text folder(indent);
        if (sources.size() == 1) {
            folder.add("source", sourceText(*sources[0], indent + 1));
        } else {
            Text list(indent + 1);
            for (const LinkedFile* s : sources)
                list.add(sourceText(*s, indent + 2));
            folder.add("sources", list.over(QStringLiteral("["), QStringLiteral("]")));
        }
        folder.add("items", dict);
        return folder.over(QStringLiteral("Folder("), QStringLiteral(")"));
    }

    void addAttributes(Text& t, const QString& name) const {
        const DataAttributes a = m_doc.dataAttributes(name);
        for (const auto& [key, value] : {std::pair{"quantity", a.quantity},
                                         std::pair{"unit", a.unit}, std::pair{"rows", a.rows}})
            if (!value.isEmpty())
                t.add(key, quoted(value));
        const auto link = linkOf(name);
        if (link && m_linked) {
            // (where the document has its own)
            if (a.fileQuantity != a.quantity)
                t.add("file_quantity", quoted(a.fileQuantity));
            if (a.fileUnit != a.unit)
                t.add("file_unit", quoted(a.fileUnit));
        } else if (const QString from = link ? link->origin() : a.copiedFrom; !from.isEmpty()) {
            t.add("copied_from", quoted(from));
        }
    }

    // What says how to read a linked column, grid or array: not its values
    static QString linkedText(Text& t, const Dataset& ds) {
        if (ds.dimensions() == 2)
            return QStringLiteral("Grid");
        if (ds.dimensions() != 1)
            return QStringLiteral("Array");
        if (ds.dataType() == QLatin1String("text"))
            t.add("type", quoted(QStringLiteral("text")));
        else if (dynamic_cast<const DatasetDateTime*>(&ds))
            t.add("type", quoted(QStringLiteral("date")));
        return QStringLiteral("Column");
    }

    QString thingText(const Node& node, int indent) {
        const QString& name = node.path;
        if (const Part* part = m_doc.part(name)) {
            if (std::holds_alternative<Analysis>(*part))
                return operationText(node, indent);
            return std::holds_alternative<Function>(*part)
                       ? functionText(std::get<Function>(*part), indent)
                       : variableText(name, std::get<Variable>(*part), indent);
        }
        const DatasetEntry& entry = m_doc.datasets().at(name);
        Text t(indent);
        const QString type = m_linked && entry.link ? linkedText(t, *entry.dataset)
                                                    : datasetText(t, name, entry.dataset);
        addAttributes(t, name);
        if (!entry.tags.isEmpty())
            t.add("tags", pyRepr(entry.tags));
        if (const QString origin = originText(name); !origin.isEmpty())
            t.add("origin", origin);
        return t.fit(type + QLatin1Char('('), QStringLiteral(")"));
    }

    QString variableText(const QString& name, const Variable& v, int indent) const {
        const QString origin = originText(name);
        const DataAttributes a = m_doc.dataAttributes(name);
        if (v.kind == Variable::Kind::Text && !v.link && a.isEmpty() &&
            v.error.isEmpty() && v.format.isEmpty())
            return quoted(v.value);
        Text t(indent);
        const bool linked = m_linked && v.link;
        if (!linked)
            t.add(v.kind == Variable::Kind::Number ? expressionText(v.value) : quoted(v.value));
        if (v.kind == Variable::Kind::Date || (linked && v.kind == Variable::Kind::Text))
            t.add("type", quoted(variableKindName(v.kind)));
        if (!linked && !v.error.isEmpty())
            t.add("error", expressionText(v.error));
        addAttributes(t, name);
        if (!v.format.isEmpty())
            t.add("format", quoted(v.format));
        if (!origin.isEmpty())
            t.add("origin", origin);
        return t.fit(QStringLiteral("Value("), QStringLiteral(")"));
    }

    static QString functionText(const Function& f, int indent) {
        const auto value = [](const QString& e) {
            const QString text = expressionText(e);
            return text == e ? e : quoted(e);
        };
        const auto texts = [](const QStringList& all) {
            QStringList out;
            for (const QString& e : all)
                out << quoted(e);
            return QStringLiteral("[%1]").arg(out.join(QStringLiteral(", ")));
        };
        Text t(indent);
        t.add(f.exprs.size() == 1 ? quoted(f.exprs[0]) : texts(f.exprs));
        if (f.over != Function().over)
            t.add("over", texts(f.over));
        if (!f.params.empty()) {
            QStringList params;
            for (const auto& [name, e] : f.params)
                params << quoted(name) + QStringLiteral(": ") + value(e);
            t.add("params", QStringLiteral("{%1}").arg(params.join(QStringLiteral(", "))));
        }
        if (!f.domain.empty()) {
            QStringList domain;
            for (const auto& [name, r] : f.domain) {
                // (a list keeps numbers, not how they are written)
                const auto end = [&](const QString& e) {
                    return e.isEmpty()                         ? QStringLiteral("None")
                           : numberText(e.toDouble()) == e ? e
                                                               : quoted(e);
                };
                domain << QStringLiteral("%1: [%2, %3]").arg(quoted(name), end(r.min), end(r.max));
            }
            t.add("domain", QStringLiteral("{%1}").arg(domain.join(QStringLiteral(", "))));
        }
        if (f.implicit)
            t.add("implicit", QStringLiteral("True"));
        if (!f.format.isEmpty())
            t.add("format", quoted(f.format));
        return t.fit(QStringLiteral("Function("), QStringLiteral(")"));
    }

    // An operation with the results that are kept with it
    QString operationText(const Node& node, int indent) {
        const QString& name = node.path;
        const Analysis a = analysisToSave(m_doc, name);
        const auto kind = analysisKind(a.kind);
        const int inner = a.isRule() ? indent : indent + 1;
        Text op(inner);
        // (what a rule made is told by the rule)
        const auto texts = [&](const char* key, const QMap<QString, QString>& all) {
            QVariantMap given;
            for (const auto& [output, text] : all.asKeyValueRange())
                if (!text.isEmpty())
                    given[output] = text;
            if (!given.isEmpty())
                op.add(key, valueText(given, op.inner()));
        };
        if (a.rule.isEmpty()) {
            op.add(quoted(a.kind));
            op.add(valueText(a.settings, op.inner()));
            if (a.isRule()) {
                op.add("each", a.each.size() == 1 ? quoted(a.each.first()) : pyRepr(a.each));
                op.add("into", quoted(a.into));
            }
            op.add("update", quoted(a.manual ? QStringLiteral("manual") : QStringLiteral("auto")));
            texts("formats", a.formats);
        } else {
            op.add(quoted(datapath::kSeparator + a.rule));
        }
        if (a.isRule()) {
            texts("units", a.units);
            return op.fit(QStringLiteral("Rule("), QStringLiteral(")"));
        }
        // the units and quantities given to its results
        QMap<QString, QString> units, quantities;
        for (const QString& output : m_outputs.value(name)) {
            const DataAttributes own =
                m_doc.dataTree().attributes.value(datapath::joined(name, output));
            units[output] = own.unit;
            quantities[output] = own.quantity;
        }
        texts("units", units);
        texts("quantities", quantities);
        if (a.results) {
            op.add("inputs", valueText(a.inputs, op.inner()));
            if (!a.results->extra.isEmpty())
                op.add("extra", valueText(a.results->extra, op.inner()));
        }
        Text folder(indent);
        folder.add("source", op.fit(a.rule.isEmpty() ? QStringLiteral("Operation(")
                                                  : QStringLiteral("From("),
                                 QStringLiteral(")")));
        if (a.results) {
            Text items(inner);
            for (const QString& output : resultNames(name, *a.results)) {
                QString text;
                if (const auto v = a.results->variables.find(output); v != a.results->variables.end())
                    text = resultText(v->second, m_doc.variable(datapath::joined(name, output)),
                                      a.results->made.value(output));
                else
                    text = valuesText(datapath::joined(name, output),
                                      a.results->datasets.at(output), items.inner());
                items.add(quoted(output) + QStringLiteral(": ") + text);
            }
            folder.add("items", items.over(QStringLiteral("{"), QStringLiteral("}")));
        }
        if (!node.children.empty())
            folder.add("others", folderText(node, name, inner));
        return folder.over(QStringLiteral("Folder("), QStringLiteral(")"));
    }

    // (in the order they have in the document)
    QStringList resultNames(const QString& op, const AnalysisResult& r) const {
        QStringList all;
        for (const auto& [name, v] : r.variables)
            all << name;
        for (const auto& [name, ds] : r.datasets)
            if (ds)
                all << name;
        QStringList out;
        for (const QString& name : m_outputs.value(op))
            if (all.removeAll(name))
                out << name;
        return out + all;
    }

    static QString resultText(const VariableValue& v, const Variable* now, const QString& made) {
        const bool date = now ? now->kind == Variable::Kind::Date
                              : made == variableKindName(Variable::Kind::Date);
        Text t(0);
        if (date && std::isfinite(v.number)) {
            t.add(quoted(dateFloatToString(v.number)));
        } else if (date || !v.text.isEmpty() || (now && now->kind == Variable::Kind::Text)) {
            t.add(quoted(v.text));
        } else {
            t.add(numberText(v.number));
            if (!std::isnan(v.error))
                t.add("error", numberText(v.error));
        }
        if (date)
            t.add("type", quoted(variableKindName(Variable::Kind::Date)));
        return t.call(QStringLiteral("Value"));
    }

    QString valuesText(const QString& name, const std::shared_ptr<const Dataset>& ds, int indent) {
        Text t(indent);
        const QString type = datasetText(t, name, ds);
        return t.fit(type + QLatin1Char('('), QStringLiteral(")"));
    }

    // `t` given the arguments of what `ds` is written as, which is returned
    QString datasetText(Text& t, const QString& name, std::shared_ptr<const Dataset> ds) {
        if (!m_linked && linkOf(name))
            if (const auto copy = datasetCopy(m_doc, name))
                ds = copy;
        if (const auto* derived = dynamic_cast<const DerivedDataset*>(ds.get()))
            return derivedText(t, name, *derived);
        if (const auto* range = dynamic_cast<const DatasetRange*>(ds.get())) {
            const auto ends = [&](const QVariant& r) {
                QVariantList items;
                pySequence(r, &items);
                items << range->numSteps();
                return QStringLiteral("Range(%1)").arg(pyRepr(items).mid(1).chopped(1));
            };
            t.add(ends(range->ranges().data));
            for (const auto& [arg, r] : {std::pair{"error", &range->ranges().serr},
                                         std::pair{"error_plus", &range->ranges().perr},
                                         std::pair{"error_minus", &range->ranges().nerr}})
                if (r->isValid() && !r->isNull())
                    t.add(arg, ends(*r));
            return QStringLiteral("Column");
        }
        if (const auto* text = dynamic_cast<const DatasetText*>(ds.get())) {
            t.add(array(t, name, "values", ds, text->data()));
            if (text->data().isEmpty() || m_arrays)
                t.add("type", quoted(QStringLiteral("text")));
            return QStringLiteral("Column");
        }
        if (const auto* date = dynamic_cast<const DatasetDateTime*>(ds.get())) {
            t.add(m_arrays ? array(t, name, "values", ds, date->data()) : datesText(t, date->data()));
            t.add("type", quoted(QStringLiteral("date")));
            return QStringLiteral("Column");
        }
        if (const auto* nd = dynamic_cast<const DatasetND*>(ds.get())) {
            QStringList shape;
            for (qsizetype n : nd->shape())
                shape << QString::number(n);
            t.add(QStringLiteral("[%1]").arg(shape.join(QStringLiteral(", "))));
            t.add(array(t, name, "values", ds, nd->data(), nd->shape()));
            return QStringLiteral("Array");
        }
        if (const auto* two = dynamic_cast<const Dataset2D*>(ds.get())) {
            if (m_arrays) {
                StoredArray a{storePath(name, "values"), ds};
                a.rows = &two->rows();
                describe(a, name);
                t.add(stored(std::move(a)));
            } else {
                Text rows(t.inner());
                for (const Column& row : two->rows())
                    rows.add(numbersText(row, rows.inner() + 1));
                t.add(rows.over(QStringLiteral("["), QStringLiteral("]")));
            }
            for (const auto& [axis, a] : {std::pair{'x', &two->xAxis()}, std::pair{'y', &two->yAxis()}}) {
                const QString key(QLatin1Char{axis});
                if (a->range)
                    t.add(key + QStringLiteral("=[%1, %2]").arg(numberText(a->range->first),
                                                               numberText(a->range->second)));
                if (a->edge)
                    t.add(key + QStringLiteral("_edges=") +
                          array(t, name, (key + QStringLiteral("_edges")).toLatin1().constData(), ds,
                                *a->edge));
                if (a->cent)
                    t.add(key + QStringLiteral("_centres=") +
                          array(t, name, (key + QStringLiteral("_centres")).toLatin1().constData(),
                                ds, *a->cent));
            }
            return QStringLiteral("Grid");
        }
        if (const auto* one = dynamic_cast<const Dataset1D*>(ds.get())) {
            t.add(array(t, name, "values", ds, one->data()));
            for (const auto& [arg, e] : {std::pair{"error", &one->serr()},
                                         std::pair{"error_plus", &one->perr()},
                                         std::pair{"error_minus", &one->nerr()}})
                if (*e)
                    t.add(arg, array(t, name, arg, ds, **e));
            return QStringLiteral("Column");
        }
        throw Error(QStringLiteral("Cannot save dataset '%1'").arg(name));
    }

    static QString datesText(const Text& t, const Column& dates) {
        // (a number where a date does not tell the value: one out of range)
        const auto text = [](double v) {
            const QString iso = dateFloatToString(v);
            return std::isfinite(v) && std::fabs(dateStringToDate(iso) - v) < 1e-6 ? quoted(iso)
                                                                                 : numberText(v);
        };
        return listText(qsizetype(dates.size()), t.inner() + 1,
                        [&](qsizetype i, QString& out) { out += text(dates[size_t(i)]); });
    }

    // --- datasets that are calculated
    QString derivedText(Text& t, const QString& name, const DerivedDataset& ds) {
        const auto expression = [](const QString& e) {
            return QStringLiteral("Expression(%1)").arg(quoted(e));
        };
        if (const auto* e = dynamic_cast<const DatasetExpression*>(&ds)) {
            t.add(expression(e->parts().data));
            for (const auto& [arg, text] : {std::pair{"error", e->parts().serr},
                                            std::pair{"error_plus", e->parts().perr},
                                            std::pair{"error_minus", e->parts().nerr}})
                if (!text.isEmpty())
                    t.add(arg, expression(text));
            if (e->parametric().isValid() && !e->parametric().isNull())
                t.add("over", pyRepr(e->parametric()));
            return QStringLiteral("Column");
        }
        if (const auto* e = dynamic_cast<const Dataset2DExpression*>(&ds)) {
            t.add(expression(e->expr()));
            return QStringLiteral("Grid");
        }
        const auto producer = [&](const char* kind, const QVariantMap& settings,
                                  const void* shared, const QString& output) {
            // (what several come from, with the first)
            const auto first = shared ? m_producers.constFind(shared) : m_producers.constEnd();
            if (first != m_producers.constEnd()) {
                t.add(quoted(QLatin1Char('/') + *first));
            } else {
                t.add(quoted(QLatin1String(kind)));
                t.add(valueText(settings, t.inner()));
                if (shared)
                    m_producers[shared] = name;
            }
            if (!output.isEmpty())
                t.add("output", output);
            return QStringLiteral("Made");
        };
        if (const auto* e = dynamic_cast<const Dataset2DXYZExpression*>(&ds))
            return producer("grid of points",
                            {{QStringLiteral("x"), e->exprX()},
                             {QStringLiteral("y"), e->exprY()},
                             {QStringLiteral("z"), e->exprZ()}},
                            nullptr, {});
        if (const auto* e = dynamic_cast<const Dataset2DXYFunc*>(&ds))
            return producer("grid of function",
                            {{QStringLiteral("x"), e->xstep()},
                             {QStringLiteral("y"), e->ystep()},
                             {QStringLiteral("z"), e->expr()}},
                            nullptr, {});
        const auto histogram = [&](const std::shared_ptr<const HistogramParams>& p,
                                   const char* output) {
            return producer("histogram",
                            {{QStringLiteral("expr"), p->expr},
                             {QStringLiteral("binparams"), p->binparams},
                             {QStringLiteral("binmanual"), p->binmanual},
                             {QStringLiteral("method"), p->method},
                             {QStringLiteral("cumulative"), p->cumulative},
                             {QStringLiteral("errors"), p->errors}},
                            p.get(), quoted(QLatin1String(output)));
        };
        if (const auto* e = dynamic_cast<const DatasetHistoBins*>(&ds))
            return histogram(e->params(), "bins");
        if (const auto* e = dynamic_cast<const DatasetHistoValues*>(&ds))
            return histogram(e->params(), "values");
        if (const auto* e = dynamic_cast<const DatasetFiltered*>(&ds)) {
            const FilterParams& p = *e->params();
            const QString made =
                producer("filter",
                         {{QStringLiteral("expr"), p.expr},
                          {QStringLiteral("datasets"), p.datasets},
                          {QStringLiteral("prefix"), p.prefix},
                          {QStringLiteral("suffix"), p.suffix},
                          {QStringLiteral("invert"), p.invert},
                          {QStringLiteral("replaceblanks"), p.replaceblanks}},
                         &p, quoted(e->input()));
            if (e->dataType() != QLatin1String("numeric"))
                t.add("type", quoted(e->dataType()));
            return made;
        }
        if (const auto* e = dynamic_cast<const DatasetPluginOutput*>(&ds)) {
            const PluginCall& call = e->call();
            return producer("plugin",
                            {{QStringLiteral("plugin"), call.plugin},
                             {QStringLiteral("fields"), call.fields},
                             {QStringLiteral("names"), call.names},
                             {QStringLiteral("kinds"), call.kinds}},
                            &call, quoted(call.names[e->index()]));
        }
        throw Error(QStringLiteral("Cannot save dataset '%1'").arg(name));
    }

    // --- arrays, in the text or apart
    // (a name of its own for each array: a folder may have that of a thing)
    QString storePath(const QString& name, const char* what) {
        const QString path =
            QStringLiteral("/data/%1/%2").arg(name, QLatin1String(what));
        const auto taken = [&](const QString& p) {
            const QString in = p.mid(6);
            return m_doc.datasets().count(in) || m_doc.parts().count(in) || m_stored.contains(p);
        };
        QString out = path;
        for (int i = 2; taken(out); ++i)
            out = path + QStringLiteral("_%1").arg(i);
        m_stored.insert(out);
        return out;
    }
    QString stored(StoredArray a) {
        const QString text = QStringLiteral("Stored(%1)").arg(quoted(a.path));
        m_arrays->push_back(std::move(a));
        return text;
    }
    void describe(StoredArray& a, const QString& name) const {
        const DataAttributes d = m_doc.dataAttributes(name);
        a.quantity = d.quantity;
        a.unit = d.unit;
    }
    QString array(const Text& t, const QString& name, const char* what,
                  const std::shared_ptr<const Dataset>& owner, const Column& values,
                  const std::vector<qsizetype>& shape = {}) {
        if (!m_arrays)
            return numbersText(values, t.inner() + 1);
        StoredArray a{storePath(name, what), owner};
        a.numbers = &values;
        a.shape = shape;
        describe(a, name);
        return stored(std::move(a));
    }
    QString array(const Text& t, const QString& name, const char* what,
                  const std::shared_ptr<const Dataset>& owner, const QStringList& texts) {
        if (!m_arrays)
            return textsText(texts, t.inner() + 1);
        StoredArray a{storePath(name, what), owner};
        a.texts = &texts;
        describe(a, name);
        return stored(std::move(a));
    }

    // --- the figure
    static QString settingsText(const SettingsGroup& group, int indent) {
        Text t(indent);
        for (const auto& node : group.children()) {
            const QString key = quoted(node->name()) + QStringLiteral(": ");
            if (node->isGroup()) {
                if (const QString in = settingsText(*static_cast<const SettingsGroup*>(node.get()),
                                                    t.inner());
                    !in.isEmpty())
                    t.add(key + in);
                continue;
            }
            const auto& s = *static_cast<const Setting*>(node.get());
            if (s.spec().isBackwardCompat() || s.spec().readonly || s.isDefault())
                continue;
            const SettingState& state = s.state();
            if (state.reference)
                t.add(key + QStringLiteral("Reference(%1)").arg(quoted(*state.reference)));
            else if (state.expression)
                t.add(key + QStringLiteral("Expression(%1)").arg(quoted(*state.expression)));
            else if (state.value)
                t.add(key + valueText(*state.value, t.inner()));
        }
        return t.isEmpty() ? QString() : t.fit(QStringLiteral("{"), QStringLiteral("}"));
    }

    static QString widgetText(const Widget& w, int indent) {
        Text t(indent);
        t.add(quoted(w.typeName()));
        if (const QString settings = settingsText(w.settings(), indent + 1); !settings.isEmpty())
            t.add(settings);
        Text items(indent + 1);
        for (const auto& child : w.children())
            items.add(quoted(child->name()) + QStringLiteral(": ") +
                      widgetText(*child, items.inner()));
        if (!items.isEmpty())
            t.add("items", items.over(QStringLiteral("{"), QStringLiteral("}")));
        return t.fit(QStringLiteral("Widget("), QStringLiteral(")"));
    }

    // --- the rest
    QString documentText() const {
        Text t(0);
        const auto add = [&](const char* key, const QString& value) {
            t.add(quoted(QLatin1String(key)) + QStringLiteral(": ") + value);
        };
        add("format", QString::number(fsz::kFormat));
        if (m_doc.compatLevel() != m_doc.spec().maxCompatLevel())
            add("compat", QString::number(m_doc.compatLevel()));
        for (const auto& [kind, key] : fsz::customKeys()) {
            const CustomList& list = m_doc.customs(kind);
            if (list.empty())
                continue;
            QSet<QString> names;
            for (const auto& [name, value] : list)
                names.insert(name);
            // (Veusz allows a name twice)
            const bool pairs = names.size() != qsizetype(list.size());
            Text items(1);
            for (const auto& [name, value] : list)
                items.add(pairs ? QStringLiteral("(%1, %2)").arg(quoted(name), pyRepr(value))
                                : quoted(name) + QStringLiteral(": ") +
                                      valueText(value, items.inner()));
            add(key, pairs ? items.over(QStringLiteral("["), QStringLiteral("]"))
                           : items.over(QStringLiteral("{"), QStringLiteral("}")));
        }
        if (!m_doc.preservedStatements().isEmpty()) {
            Text items(1);
            for (const QString& s : m_doc.preservedStatements())
                items.add(quoted(s));
            add("statements", items.over(QStringLiteral("["), QStringLiteral("]")));
        }
        return t.over(QStringLiteral("{"), QStringLiteral("}"));
    }

    const Document& m_doc;
    const QString m_saveDir;
    const bool m_linked;
    std::vector<StoredArray>* const m_arrays;
    Node m_top;
    QHash<QString, QStringList> m_outputs; // of operations, in order
    QHash<QString, std::vector<const LinkedFile*>> m_sources; // by folder
    QHash<const LinkedFile*, Source> m_places;
    QHash<const LinkedFile*, QSet<QString>> m_read; // what is there of each
    QHash<const void*, QString> m_producers; // the first thing written of each
    QSet<QString> m_stored;
};

} // namespace

QString documentSaveText(const Document& doc, const QString& saveDir, LinkedData linked,
                         std::vector<StoredArray>* arrays) {
    return Writer(doc, saveDir, linked, arrays).text();
}

QString documentStyleText(const Document& doc) { return Writer::styleText(doc); }

} // namespace feusz
