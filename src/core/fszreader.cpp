// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fszreader.h"

#include "core/analysis.h"
#include "core/rules.h"
#include "core/commandinterface.h"
#include "core/datapath.h"
#include "core/dates.h"
#include "core/derived.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/fszformat.h"
#include "core/linkedfile.h"
#include "core/operations.h"
#include "core/pyliteral.h"
#include "core/pyrepr.h"
#include "core/reload.h"
#include "core/setting.h"
#include "core/widget.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <deque>

namespace feusz {

namespace fsz {

namespace {
const std::vector<std::pair<const char*, const char*>>& kinds() {
    static const std::vector<std::pair<const char*, const char*>> all{
        {"text", "ImportFile"},     {"csv", "ImportFileCSV"},   {"excel", "ImportFileXLSX"},
        {"text2d", "ImportFile2D"}, {"textnd", "ImportFileND"}, {"hdf5", "ImportFileHDF5"},
        {"fits", "ImportFileFITS"}, {"plugin", "ImportFilePlugin"}};
    return all;
}
} // namespace

QString sourceKind(const QString& command) {
    for (const auto& [kind, name] : kinds())
        if (command == QLatin1String(name))
            return QLatin1String(kind);
    return command;
}

QString sourceCommand(const QString& kind) {
    for (const auto& [name, command] : kinds())
        if (kind == QLatin1String(name))
            return QLatin1String(command);
    return kind;
}

QString originOf(const LinkedFile& link, const QString& name) {
    const QString prefix = link.params().value(QStringLiteral("prefix")).toString();
    const QString suffix = link.params().value(QStringLiteral("suffix")).toString();
    if (name.size() > prefix.size() + suffix.size() && name.startsWith(prefix) &&
        name.endsWith(suffix)) {
        const QString own = name.mid(prefix.size()).chopped(suffix.size());
        if (!own.startsWith(datapath::kSeparator) && nameOfOrigin(prefix, suffix, own) == name)
            return own;
    }
    return datapath::kSeparator + name;
}

QString nameOfOrigin(const QString& prefix, const QString& suffix, const QString& origin) {
    return datapath::canonical(origin.startsWith(datapath::kSeparator) ? origin
                                                                       : prefix + origin + suffix);
}

const std::vector<std::pair<CustomKind, const char*>>& customKeys() {
    static const std::vector<std::pair<CustomKind, const char*>> keys{
        {CustomKind::Import, "imports"},
        {CustomKind::Definition, "definitions"},
        {CustomKind::Color, "colors"},
        {CustomKind::Colormap, "colormaps"},
        {CustomKind::Palette, "palettes"}};
    return keys;
}

} // namespace fsz

namespace {

[[noreturn]] void fail(const PyNode& at, const QString& why) {
    throw ScriptSyntaxError(why, at.line);
}

// The arguments of a call, in turn
class Args {
public:
    // `names`: of those that can be given without a name, then "|" and the others
    Args(const PyNode& call, const char* names) : m_call(call) {
        const QStringList all = QString::fromLatin1(names).split(QLatin1Char('|'));
        m_order = all[0].split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const QStringList others =
            all.value(1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (call.items.size() > size_t(m_order.size()))
            fail(call, QStringLiteral("%1() has too many values").arg(call.name));
        for (const auto& [name, value] : call.members) {
            const qsizetype i = m_order.indexOf(name);
            if (i < 0 && !others.contains(name))
                fail(value, QStringLiteral("%1() has no '%2'").arg(call.name, name));
            if (i >= 0 && size_t(i) < call.items.size())
                fail(value, QStringLiteral("%1(): '%2' is given twice").arg(call.name, name));
        }
    }
    const PyNode* get(const char* name) const {
        if (const qsizetype i = m_order.indexOf(QLatin1String(name));
            i >= 0 && size_t(i) < m_call.items.size())
            return &m_call.items[size_t(i)];
        const PyNode* n = m_call.member(name);
        return n && n->isNone() ? nullptr : n;
    }
    const PyNode& need(const char* name) const {
        const PyNode* n = get(name);
        if (!n)
            fail(m_call, QStringLiteral("%1() has no '%2'").arg(m_call.name, QLatin1String(name)));
        return *n;
    }
    QString text(const char* name, const QString& otherwise = {}) const {
        const PyNode* n = get(name);
        if (!n)
            return otherwise;
        if (n->kind != PyNode::Kind::Literal || n->literal.typeId() != QMetaType::QString)
            fail(*n, QStringLiteral("'%1' must be a text").arg(QLatin1String(name)));
        return n->literal.toString();
    }
    QVariantMap dict(const char* name) const {
        const PyNode* n = get(name);
        if (!n)
            return {};
        if (n->kind != PyNode::Kind::Dict || !n->isValue())
            fail(*n, QStringLiteral("'%1' must be a dict").arg(QLatin1String(name)));
        return n->value().toMap();
    }

private:
    const PyNode& m_call;
    QStringList m_order;
};

bool isText(const PyNode& n) {
    return n.kind == PyNode::Kind::Literal && n.literal.typeId() == QMetaType::QString;
}

std::optional<double> plainNumber(const QVariant& v) {
    if (v.typeId() == QMetaType::Double || v.typeId() == QMetaType::LongLong)
        return v.toDouble();
    return std::nullopt;
}

bool isNumber(const PyNode& n) {
    return n.kind == PyNode::Kind::Literal && plainNumber(n.literal).has_value();
}

double number(const PyNode& n) {
    if (!isNumber(n))
        fail(n, QStringLiteral("a number is expected"));
    return *plainNumber(n.literal);
}

QStringList texts(const PyNode& n) {
    QStringList out;
    QVariantList items;
    if (n.kind == PyNode::Kind::Literal && pySequence(n.literal, &items)) {
        for (const QVariant& i : std::as_const(items)) {
            if (i.typeId() != QMetaType::QString)
                fail(n, QStringLiteral("a list of texts is expected"));
            out << i.toString();
        }
        return out;
    }
    fail(n, QStringLiteral("a list of texts is expected"));
}

// Expression('a*2')
std::optional<QString> expressionOf(const PyNode& n) {
    if (!n.isCall("Expression"))
        return std::nullopt;
    const Args args(n, "text");
    args.need("text");
    return args.text("text");
}

// ... or a number, as it is written
QString numberOrExpression(const PyNode& n) {
    if (const auto e = expressionOf(n))
        return *e;
    if (isNumber(n))
        return n.name;
    fail(n, QStringLiteral("a number or an Expression() is expected"));
}

// Another format than this version reads is told for what it is
void checkFormat(double format, const QString& written, int line) {
    if (format == fsz::kFormat)
        return;
    throw ScriptSyntaxError(
        (format > fsz::kFormat
             ? QStringLiteral("the document was saved by a newer version of Feusz (format %1; this "
                              "version reads format %2). Update Feusz to open it")
             : QStringLiteral("the document was saved by an older version of Feusz (format %1; this "
                              "version reads format %2), and cannot be converted"))
            .arg(written)
            .arg(fsz::kFormat),
        line);
}

// ... before the rest is read, whose syntax may be new too. (If the format is not
// the first thing in the document, it is found when all is read)
void checkFormatFirst(const QString& text) {
    static const QRegularExpression first(QStringLiteral(
        "\\A\\x{feff}?(?:\\s|#[^\\n]*\\n)*+document\\s*=\\s*\\{(?:\\s|#[^\\n]*\\n)*+"
        "(['\"])format\\1\\s*:\\s*(\\d+)\\s*[,}]"));
    if (const auto m = first.match(text); m.hasMatch())
        checkFormat(m.captured(2).toDouble(), m.captured(2),
                    int(QStringView(text).left(m.capturedStart(2)).count(QLatin1Char('\n'))) + 1);
}

class Reader {
public:
    Reader(QString directory, const StoredArrays& arrays)
        : m_directory(std::move(directory)), m_arrays(arrays) {}

    // Checks all of the text that does not depend on the document
    void read(const QString& text) {
        checkFormatFirst(text);
        m_text = parsePyAssignments(text);
        for (const auto& [name, node] : m_text) {
            if (name == QLatin1String("document"))
                readDocument(node);
            else if (name == QLatin1String("data"))
                readFolder(node, QString());
            else if (name == QLatin1String("figure"))
                m_figure = &node;
            else
                fail(node, QStringLiteral("'%1' is not a part of a document: \"document\", \"data\" "
                                          "and \"figure\" are")
                               .arg(name));
        }
        if (m_figure && !m_figure->isCall("Widget"))
            fail(*m_figure, QStringLiteral("the figure must be a Widget()"));
        makeProducers();
        makeLinks();
    }

    void apply(Document& doc, bool trusted, bool readFiles, LoadResult& r) {
        doc.setNamesAtTop(false);
        clearDocument(doc);
        doc.setCompatLevel(m_compat);
        doc.setTrusted(trusted);
        CommandInterface ci(doc);
        ci.setNamesAsWritten(true);
        for (const Custom& c : m_customs) {
            m_line = c.line;
            ci.AddCustom(QString::fromLatin1(c.type), c.name, c.value,
                         QStringLiteral("appendalways"));
        }
        m_line = 0;
        doc.setPreservedStatements(m_statements);
        if ((r.preservedCount = int(m_statements.size())))
            r.warnings << QStringLiteral("%1 data command(s) were kept but not applied: this kind "
                                         "of dataset is not supported yet")
                              .arg(m_statements.size());
        if (!m_datasets.empty())
            doc.applyOperation(std::make_unique<OperationDatasetEntriesSet>(
                std::move(m_datasets), QStringLiteral("load datasets")));
        applyRules();
        for (auto& [name, part] : m_parts)
            if (auto* a = std::get_if<Analysis>(&*part)) {
                m_line = m_lines.value(name);
                completeOperation(name, *a, r);
            }
        m_line = 0;
        if (!m_parts.empty())
            doc.applyOperation(std::make_unique<OperationPartsSet>(std::move(m_parts)));
        // (what operations made besides is after what is written)
        QSet<QString> there(m_tree.order.begin(), m_tree.order.end());
        QStringList order;
        for (const QString& name : std::as_const(m_tree.order))
            if (name.endsWith(datapath::kSeparator) || doc.nameTaken(name))
                order << name;
        for (const QString& name : doc.dataTree().order)
            if (!there.contains(name) && doc.nameTaken(name)) {
                there.insert(name);
                order << name;
            }
        m_tree.order = order;
        doc.replaceDataTree(std::move(m_tree));
        if (m_hasValues)
            r.warnings << QStringLiteral("The document has values of data that are linked to files. "
                                         "They are not used: the files are read");
        if (readFiles && !m_links.empty())
            readLinked(doc, r);
        if (m_figure)
            applyWidget(doc, ci, *m_figure, r, true);
        r.warnings << ci.takeWarnings();
    }

    // What is linked is read from its files, and nothing else they have
    static void readLinked(Document& doc, LoadResult& r) {
        ReloadPlan plan = planReload(doc, nullptr, true);
        plan.apply(doc);
        for (const QString& file : std::as_const(plan.result.changedFiles))
            r.sources << QStringLiteral("'%1' has changed since the document was saved").arg(file);
        // (what is not there by file; the other warnings do not say it again)
        r.warnings << missingData(doc) << plan.result.warnings;
        for (const QString& what : std::as_const(plan.result.changed))
            r.warnings << QStringLiteral("Of another kind now: %1").arg(what);
        for (const auto& [name, count] : plan.result.errors.asKeyValueRange())
            if (const auto it = doc.datasets().find(name);
                count && it != doc.datasets().end() && it->second.missing.isEmpty())
                r.warnings << QStringLiteral("%1 conversions failed for dataset \"%2\"")
                                  .arg(count)
                                  .arg(name);
    }

    // The default styles only; what is in the data is not looked at
    void readStyles(const QString& text) {
        checkFormatFirst(text);
        m_text = parsePyAssignments(text);
        for (const auto& [name, node] : m_text) {
            if (name == QLatin1String("document"))
                readDocument(node);
            else if (name == QLatin1String("figure"))
                m_figure = &node;
        }
        if (!m_figure || !m_figure->isCall("Widget"))
            throw Error(QStringLiteral("the document has no figure, whose styles could be used"));
    }

    void applyStyles(Document& doc, LoadResult& r) {
        const SettingsGroup* styles = doc.root()->settings().group(QStringLiteral("StyleSheet"));
        QStringList changed;
        const std::function<void(const SettingsGroup&)> look = [&](const SettingsGroup& group) {
            for (const auto& node : group.children())
                if (node->isGroup())
                    look(*static_cast<const SettingsGroup*>(node.get()));
                else if (const auto& s = *static_cast<const Setting*>(node.get()); !s.isDefault())
                    changed << s.path();
        };
        look(*styles);
        for (const QString& path : std::as_const(changed))
            doc.applyOperation(OperationSettingSet::reset(path));
        const Args args(*m_figure, "type settings|items");
        const PyNode* settings = args.get("settings");
        CommandInterface ci(doc);
        if (settings && settings->kind != PyNode::Kind::Dict)
            fail(*settings, QStringLiteral("a dict of settings is expected"));
        if (const PyNode* given = settings ? settings->member("StyleSheet") : nullptr)
            applySettings(ci, *styles, *given, QStringLiteral("StyleSheet/"), r);
        r.warnings << ci.takeWarnings();
    }

    // where what fails is, if known
    int line() const { return m_line; }

private:
    // --- document
    void readDocument(const PyNode& node) {
        if (node.kind != PyNode::Kind::Dict)
            fail(node, QStringLiteral("\"document\" must be a dict"));
        const PyNode* format = node.member("format");
        if (!format || !isNumber(*format))
            fail(node, QStringLiteral("the document does not tell its format"));
        checkFormat(number(*format), format->name, format->line);
        for (const auto& [key, value] : node.members) {
            if (key == QLatin1String("format"))
                continue;
            if (key == QLatin1String("compat")) {
                m_compat = int(number(value));
                continue;
            }
            if (key == QLatin1String("statements")) {
                m_statements = texts(value);
                continue;
            }
            const auto& keys = fsz::customKeys();
            const auto it = std::find_if(keys.begin(), keys.end(), [&](const auto& k) {
                return key == QLatin1String(k.second);
            });
            if (it == keys.end())
                fail(value, QStringLiteral("\"document\" has no '%1'").arg(key));
            readCustoms(value, it->first);
        }
    }

    void readCustoms(const PyNode& node, CustomKind kind) {
        static const std::map<CustomKind, const char*> types{{CustomKind::Import, "import"},
                                                             {CustomKind::Definition, "definition"},
                                                             {CustomKind::Color, "color"},
                                                             {CustomKind::Colormap, "colormap"},
                                                             {CustomKind::Palette, "palette"}};
        if (!node.isValue())
            fail(node, QStringLiteral("only plain values can be here"));
        if (node.kind == PyNode::Kind::Dict) {
            for (const auto& [name, value] : node.members)
                m_customs.push_back({types.at(kind), name, value.value(), value.line});
            return;
        }
        QVariantList pairs, pair;
        if (!pySequence(node.value(), &pairs))
            fail(node, QStringLiteral("a dict is expected"));
        for (const QVariant& p : std::as_const(pairs)) {
            if (!pySequence(p, &pair) || pair.size() != 2)
                fail(node, QStringLiteral("a dict, or a list of names with values, is expected"));
            m_customs.push_back({types.at(kind), pair[0].toString(), pair[1], node.line});
        }
    }

    // --- folders and files
    struct Source {
        QString command;
        QVariantMap params, renames;
        std::optional<QVariantMap> reader;
        LinkedFile::FileContents contents;
        QString folder;
        QStringList names; // what was read from it
    };
    struct Origin {
        Source* source = nullptr;
        QString name; // as the import gave it
    };

    void readFolder(const PyNode& node, const QString& path) {
        if (node.kind == PyNode::Kind::Dict) {
            readItems(node, path);
            return;
        }
        if (!node.isCall("Folder"))
            fail(node, QStringLiteral("a dict or a Folder() is expected"));
        const Args args(node, "|source sources items others");
        const PyNode* source = args.get("source");
        const PyNode* items = args.get("items");
        if (source && (source->isCall("Operation") || source->isCall("From"))) {
            if (path.isEmpty())
                fail(node, QStringLiteral("an operation needs a name"));
            readOperation(*source, items, path);
            if (const PyNode* others = args.get("others"))
                readFolder(*others, path);
            return;
        }
        if (args.get("others"))
            fail(node, QStringLiteral("Folder(): only an operation has 'others'"));
        std::vector<Source*> here;
        if (source)
            here.push_back(readFile(*source, path));
        if (const PyNode* sources = args.get("sources")) {
            if (sources->kind != PyNode::Kind::List)
                fail(*sources, QStringLiteral("'sources' must be a list of File()"));
            for (const PyNode& s : sources->items)
                here.push_back(readFile(s, path));
        }
        if (here.empty()) {
            if (items)
                readItems(*items, path);
            return;
        }
        m_sourcesOf[path] = here;
        m_nearest.push_back(path);
        if (items)
            readItems(*items, path);
        m_nearest.pop_back();
    }

    void readItems(const PyNode& node, const QString& path) {
        if (node.kind != PyNode::Kind::Dict)
            fail(node, QStringLiteral("a dict is expected"));
        if (node.members.empty() && !path.isEmpty())
            m_tree.order << path + datapath::kSeparator;
        for (const auto& [key, item] : node.members) {
            const bool folder = item.kind == PyNode::Kind::Dict || item.isCall("Folder");
            QString name = key;
            if (folder && name.endsWith(datapath::kSeparator))
                name.chop(1);
            if (name.isEmpty() || name.contains(datapath::kSeparator) ||
                datapath::canonical(name) != name)
                fail(item, QStringLiteral("'%1' cannot be a name").arg(key));
            const QString at = datapath::joined(path, name);
            if (folder)
                readFolder(item, at);
            else
                readThing(item, at);
        }
    }

    Source* readFile(const PyNode& node, const QString& folder) {
        if (!node.isCall("File"))
            fail(node, QStringLiteral("a File() is expected"));
        const Args args(node, "kind name options|reader size sha256");
        Source s;
        args.need("kind");
        s.command = fsz::sourceCommand(args.text("kind"));
        s.params = args.dict("options");
        s.renames = s.params.take(QStringLiteral("renames")).toMap();
        args.need("name");
        QString name = args.text("name");
        if (!m_directory.isEmpty() && QFileInfo(name).isRelative())
            name = QDir::cleanPath(QDir(m_directory).filePath(name));
        s.params[QStringLiteral("filename")] = name;
        s.params[QStringLiteral("linked")] = true;
        if (args.get("reader"))
            s.reader = args.dict("reader");
        if (const PyNode* size = args.get("size"))
            s.contents.size = qint64(number(*size));
        s.contents.sha256 = args.text("sha256");
        s.folder = folder;
        if (!s.reader)
            try {
                LinkedFile::of(s.command, s.params);
            } catch (const Error& e) {
                fail(node, e.message());
            }
        m_files.push_back(std::move(s));
        return &m_files.back();
    }

    // 'Time', (1, 'Time') or ('/run1', 1, 'Time')
    void readOrigin(const Args& args, const QString& path) {
        const PyNode* node = args.get("origin");
        if (!node)
            return;
        QVariantList items{node->value()};
        if (!isText(*node) && !(node->isValue() && pySequence(node->value(), &items)))
            items.clear();
        const auto wrong = [&]() {
            fail(*node, QStringLiteral("'origin' names nothing that a file of a folder around it gave"));
        };
        if (items.isEmpty() || items.size() > 3 || items.last().typeId() != QMetaType::QString)
            wrong();
        QString folder = m_nearest.isEmpty() ? QString() : m_nearest.last();
        if (items.size() == 3)
            folder = datapath::canonical(items[0].toString());
        const qsizetype index =
            items.size() > 1 ? items[items.size() - 2].toLongLong() : 0;
        const auto it = m_sourcesOf.constFind(folder);
        if (it == m_sourcesOf.constEnd() || index < 0 || size_t(index) >= it->size())
            wrong();
        Source* s = (*it)[size_t(index)];
        const QString read = fsz::nameOfOrigin(s->params.value(QStringLiteral("prefix")).toString(),
                                               s->params.value(QStringLiteral("suffix")).toString(),
                                               items.last().toString());
        if (read.isEmpty())
            wrong();
        if (read != path)
            s->renames[read] = path;
        s->names << path;
    }

    void makeLinks() {
        for (const Source& s : m_files) {
            QVariantMap params = s.params;
            std::shared_ptr<const LinkedFile> link;
            if (!s.renames.isEmpty())
                params[QStringLiteral("renames")] = s.renames;
            if (s.reader) {
                const QString plugin = params.take(QStringLiteral("plugin")).toString();
                const QString file = params.take(QStringLiteral("filename")).toString();
                link = LinkedFile::ofPlugin(plugin, file, params, *s.reader);
            } else {
                link = LinkedFile::of(s.command, params);
            }
            link = link->withContents(s.contents);
            m_links.push_back(link);
            for (const QString& name : s.names) {
                const QString why = QStringLiteral("'%1' was not read").arg(link->filename());
                if (const auto it = m_datasets.find(name); it != m_datasets.end()) {
                    it->second->link = link;
                    it->second->missing = why;
                } else if (const auto p = m_parts.find(name); p != m_parts.end()) {
                    if (auto* v = std::get_if<Variable>(&*p->second)) {
                        v->link = link;
                        v->missing = why;
                    }
                }
            }
        }
    }

    // --- things
    void addName(const PyNode& node, const QString& path) {
        if (m_lines.contains(path))
            fail(node, QStringLiteral("'%1' is there twice").arg(path));
        m_lines[path] = node.line;
        m_tree.order << path;
    }

    void readAttributes(const Args& args, const QString& path) {
        DataAttributes a;
        a.quantity = args.text("quantity");
        a.unit = args.text("unit");
        a.rows = args.text("rows");
        a.copiedFrom = args.text("copied_from");
        if (args.get("origin")) {
            a.fileQuantity = args.text("file_quantity", a.quantity);
            a.fileUnit = args.text("file_unit", a.unit);
        }
        if (!a.isEmpty())
            m_tree.attributes[path] = a;
    }

    void addDataset(const Args& args, const QString& path, std::shared_ptr<const Dataset> ds) {
        DatasetEntry e;
        e.dataset = std::move(ds);
        if (const PyNode* tags = args.get("tags")) {
            e.tags = texts(*tags);
            e.tags.sort();
            e.tags.removeDuplicates();
        }
        m_datasets[path] = std::move(e);
        readAttributes(args, path);
        readOrigin(args, path);
    }

    void readThing(const PyNode& node, const QString& path) {
        addName(node, path);
        if (isText(node)) {
            Variable v;
            v.kind = Variable::Kind::Text;
            v.value = node.literal.toString();
            m_parts[path] = v;
            return;
        }
        if (isNumber(node)) {
            Variable v;
            v.value = node.name;
            m_parts[path] = v;
            return;
        }
        if (node.kind != PyNode::Kind::Call)
            fail(node, QStringLiteral("'%1' must be a Column(), Grid(), Array(), Value(), Function(), "
                                      "a folder, a number or a text")
                           .arg(path));
        if (node.name == QLatin1String("Value")) {
            const Args args(node, "value|error type unit quantity rows format origin file_quantity "
                                  "file_unit copied_from");
            m_parts[path] = args.get("origin") ? linkedValue(args) : readValue(args);
            readAttributes(args, path);
            readOrigin(args, path);
        } else if (node.name == QLatin1String("Function")) {
            m_parts[path] = readFunction(node);
        } else if (node.name == QLatin1String("Rule")) {
            readRule(node, path);
        } else if (node.name == QLatin1String("Made")) {
            readMade(node, path);
        } else {
            const PyNode* origin = node.member("origin");
            if (origin && !origin->isNone()) {
                const auto [args, ds] = linkedDataset(node);
                addDataset(args, path, ds);
            } else {
                const auto [args, ds] = readDataset(node);
                addDataset(args, path, ds);
            }
        }
    }

    // (its value is in the file)
    Variable linkedValue(const Args& args) {
        m_hasValues = m_hasValues || args.get("value");
        Variable v;
        try {
            v.kind = variableKind(args.text("type", variableKindName(v.kind)));
        } catch (const Error& e) {
            fail(*args.get("type"), e.message());
        }
        v.format = args.text("format");
        return v;
    }

    static Variable readValue(const Args& args) {
        Variable v;
        const PyNode& value = args.need("value");
        const QString type = args.text("type");
        if (type == QLatin1String("date")) {
            v.kind = Variable::Kind::Date;
            v.value = args.text("value");
        } else if (isText(value)) {
            v.kind = Variable::Kind::Text;
            v.value = value.literal.toString();
        } else {
            v.value = numberOrExpression(value);
        }
        if (!type.isEmpty() && type != variableKindName(v.kind))
            fail(value, QStringLiteral("the value is not a %1").arg(type));
        if (const PyNode* e = args.get("error"))
            v.error = numberOrExpression(*e);
        v.format = args.text("format");
        return v;
    }

    static Function readFunction(const PyNode& node) {
        const Args args(node, "expr|over params domain implicit format");
        const auto part = [](const PyNode& n) {
            return isText(n) ? n.literal.toString() : numberOrExpression(n);
        };
        Function f;
        const PyNode& expr = args.need("expr");
        f.exprs = isText(expr) ? QStringList{expr.literal.toString()} : texts(expr);
        if (const PyNode* over = args.get("over"))
            f.over = texts(*over);
        for (const char* what : {"params", "domain"}) {
            const PyNode* given = args.get(what);
            if (!given)
                continue;
            if (given->kind != PyNode::Kind::Dict)
                fail(*given, QStringLiteral("'%1' must be a dict").arg(QLatin1String(what)));
            for (const auto& [name, value] : given->members) {
                if (what[0] == 'p') {
                    f.params[name] = part(value);
                    continue;
                }
                // (a list of plain values, or of some that are none)
                QVariantList ends;
                if (!value.isValue() || !pySequence(value.value(), &ends) || ends.size() != 2)
                    fail(value, QStringLiteral("the domain of '%1' must be [min, max]").arg(name));
                const auto end = [&](const QVariant& e) {
                    if (e.isNull())
                        return QString();
                    return e.typeId() == QMetaType::QString ? e.toString() : pyRepr(e);
                };
                f.domain[name] = {end(ends[0]), end(ends[1])};
            }
        }
        if (const PyNode* implicit = args.get("implicit"))
            f.implicit = implicit->literal.toBool();
        f.format = args.text("format");
        return f;
    }

    ImportArray stored(const PyNode& node) const {
        const Args args(node, "path");
        args.need("path");
        if (!m_arrays)
            fail(node, QStringLiteral("Stored() has a meaning in a .fszh5 file only"));
        try {
            return m_arrays(args.text("path"));
        } catch (const Error& e) {
            fail(node, e.message());
        }
    }

    // A list of numbers; `dates`: also of dates
    Column column(const PyNode& node, bool dates = false) const {
        if (node.isCall("Stored")) {
            ImportArray a = stored(node);
            if (a.texts || a.ndim() != 1)
                fail(node, QStringLiteral("a list of numbers is expected there"));
            return std::move(a.values);
        }
        if (node.kind == PyNode::Kind::Numbers)
            return node.numbers;
        QVariantList items;
        if (node.kind != PyNode::Kind::Literal || !pySequence(node.literal, &items))
            fail(node, QStringLiteral("a list of numbers is expected"));
        Column out;
        out.reserve(size_t(items.size()));
        for (const QVariant& i : std::as_const(items)) {
            if (const auto n = plainNumber(i)) {
                out.push_back(*n);
            } else if (dates && i.typeId() == QMetaType::QString) {
                const double date = dateStringToDate(i.toString());
                if (std::isnan(date))
                    fail(node, QStringLiteral("'%1' is not a date").arg(i.toString()));
                out.push_back(date);
            } else {
                fail(node, QStringLiteral("the list has something else than numbers"));
            }
        }
        return out;
    }

#define FEUSZ_DATA_ARGS " quantity unit rows tags origin file_quantity file_unit copied_from"
    static constexpr char kColumnArgs[] =
        "values|error error_plus error_minus type over" FEUSZ_DATA_ARGS;
    static constexpr char kGridArgs[] =
        "values|x y x_edges y_edges x_centres y_centres" FEUSZ_DATA_ARGS;
    static constexpr char kArrayArgs[] = "shape values|" FEUSZ_DATA_ARGS;
#undef FEUSZ_DATA_ARGS

    // ... of which the values are in a file: empty until it is read
    std::pair<Args, std::shared_ptr<const Dataset>> linkedDataset(const PyNode& node) {
        const bool column = node.name == QLatin1String("Column");
        if (!column && node.name != QLatin1String("Grid") && node.name != QLatin1String("Array"))
            fail(node, QStringLiteral("'%1' is nothing that data can be").arg(node.name));
        const Args args(node, column                                ? kColumnArgs
                              : node.name == QLatin1String("Grid") ? kGridArgs
                                                                   : kArrayArgs);
        m_hasValues = m_hasValues || args.get("values");
        QString kind = column ? args.text("type", QStringLiteral("1d"))
                       : node.name == QLatin1String("Grid") ? QStringLiteral("2d")
                                                            : QStringLiteral("nd");
        if (kind == QLatin1String("number"))
            kind = QStringLiteral("1d");
        try {
            return {args, emptyDatasetOfKind(kind)};
        } catch (const Error&) {
            fail(node, QStringLiteral("'%1' is not a type of column").arg(kind));
        }
    }

    // Column(), Grid() or Array() with its values
    std::pair<Args, std::shared_ptr<const Dataset>> readDataset(const PyNode& node) const {
        try {
            if (node.name == QLatin1String("Column"))
                return readColumn(node);
            if (node.name == QLatin1String("Grid"))
                return readGrid(node);
            if (node.name == QLatin1String("Array")) {
                const Args args(node, kArrayArgs);
                std::vector<qsizetype> shape;
                for (double n : column(args.need("shape"))) {
                    if (!(n >= 0 && n < 1e15 && n == std::trunc(n)))
                        fail(node, QStringLiteral("the shape must be whole numbers"));
                    shape.push_back(qsizetype(n));
                }
                const PyNode& values = args.need("values");
                Column all;
                if (values.isCall("Stored")) {
                    ImportArray a = stored(values);
                    if (a.texts || a.shape != shape)
                        fail(values, QStringLiteral("the stored array has another shape"));
                    all = std::move(a.values);
                } else {
                    all = column(values);
                }
                return {args, std::make_shared<DatasetND>(std::move(shape), std::move(all))};
            }
        } catch (const Error& e) {
            fail(node, e.message());
        }
        fail(node, QStringLiteral("'%1' is nothing that data can be").arg(node.name));
    }

    std::pair<Args, std::shared_ptr<const Dataset>> readColumn(const PyNode& node) const {
        const Args args(node,
                        kColumnArgs);
        const PyNode& values = args.need("values");
        const QString type = args.text("type");
        const std::pair<const char*, int> errors[] = {
            {"error", 0}, {"error_minus", 1}, {"error_plus", 2}};
        if (values.isCall("Expression")) {
            QString parts[3];
            for (const auto& [name, i] : errors)
                if (const PyNode* e = args.get(name))
                    parts[i] = numberOrExpression(*e);
            const PyNode* over = args.get("over");
            return {args, std::make_shared<DatasetExpression>(
                              DatasetExpression::Parts{*expressionOf(values), parts[0], parts[1],
                                                       parts[2]},
                              over ? over->value() : QVariant())};
        }
        if (values.isCall("Range")) {
            int steps = 0;
            const auto range = [&](const PyNode& n) {
                const Args r(n, "start stop steps");
                const double count = number(r.need("steps"));
                if (!n.isCall("Range") || !(count >= 1 && count < 1e9) || count != std::trunc(count) ||
                    (steps && steps != int(count)))
                    fail(n, QStringLiteral("a Range() of a number of steps, the same for all, is "
                                           "expected"));
                steps = int(count);
                return QVariant::fromValue(
                    PyTuple{{r.need("start").value(), r.need("stop").value()}});
            };
            DatasetRange::Ranges all;
            all.data = range(values);
            QVariant* const parts[] = {&all.serr, &all.nerr, &all.perr};
            for (const auto& [name, i] : errors)
                if (const PyNode* e = args.get(name))
                    *parts[i] = range(*e);
            return {args, std::make_shared<DatasetRange>(steps, all)};
        }
        const auto wantsNumbers = [&] {
            for (const auto& [name, i] : errors)
                if (const PyNode* e = args.get(name))
                    fail(*e, QStringLiteral("only numbers have errors"));
        };
        if (type == QLatin1String("date")) {
            wantsNumbers();
            return {args, std::make_shared<DatasetDateTime>(column(values, true))};
        }
        QVariantList items;
        const bool text = type == QLatin1String("text") ||
                          (type.isEmpty() && values.kind == PyNode::Kind::Literal &&
                           pySequence(values.literal, &items) && !items.isEmpty() &&
                           items[0].typeId() == QMetaType::QString);
        if (text) {
            wantsNumbers();
            if (!values.isCall("Stored"))
                return {args, std::make_shared<DatasetText>(texts(values))};
            const ImportArray a = stored(values);
            if (!a.texts || a.ndim() != 1)
                fail(values, QStringLiteral("a list of texts is expected there"));
            return {args, std::make_shared<DatasetText>(*a.texts)};
        }
        if (!type.isEmpty() && type != QLatin1String("number"))
            fail(node, QStringLiteral("'%1' is not a type of column").arg(type));
        Column data = column(values);
        std::optional<Column> parts[3];
        for (const auto& [name, i] : errors)
            if (const PyNode* e = args.get(name)) {
                parts[i] = column(*e);
                if (parts[i]->size() != data.size())
                    fail(*e, QStringLiteral("there are %1 errors for %2 values")
                                 .arg(parts[i]->size())
                                 .arg(data.size()));
            }
        return {args, std::make_shared<Dataset1D>(std::move(data), std::move(parts[0]),
                                                  std::move(parts[1]), std::move(parts[2]))};
    }

    std::pair<Args, std::shared_ptr<const Dataset>> readGrid(const PyNode& node) const {
        const Args args(node, kGridArgs);
        const PyNode& values = args.need("values");
        if (const auto e = expressionOf(values))
            return {args, std::make_shared<Dataset2DExpression>(*e)};
        std::vector<Column> rows;
        if (values.isCall("Stored")) {
            const ImportArray a = stored(values);
            if (a.texts || a.ndim() != 2)
                fail(values, QStringLiteral("a grid of numbers is expected there"));
            for (qsizetype r = 0; r < a.shape[0]; ++r)
                rows.emplace_back(a.values.begin() + r * a.shape[1],
                                  a.values.begin() + (r + 1) * a.shape[1]);
        } else if (values.kind == PyNode::Kind::List) {
            for (const PyNode& row : values.items)
                rows.push_back(column(row));
        } else {
            QVariantList items;
            if (values.kind != PyNode::Kind::Literal || !pySequence(values.literal, &items))
                fail(values, QStringLiteral("a list of rows is expected"));
            for (const QVariant& i : std::as_const(items)) {
                PyNode row;
                row.line = values.line;
                row.literal = i;
                rows.push_back(column(row));
            }
        }
        const size_t sizes[] = {rows.empty() ? 0 : rows[0].size(), rows.size()};
        std::optional<Dataset2D::Range> ranges[2];
        std::optional<Column> edges[2], centres[2];
        for (int i : {0, 1}) {
            if (const PyNode* r = args.get(i ? "y" : "x")) {
                const Column ends = column(*r);
                if (ends.size() != 2)
                    fail(*r, QStringLiteral("[min, max] is expected"));
                ranges[i] = {ends[0], ends[1]};
            }
            const auto axis = [&](const char* name, size_t size) -> std::optional<Column> {
                const PyNode* n = args.get(name);
                if (!n)
                    return std::nullopt;
                Column c = column(*n);
                if (c.size() != size)
                    fail(*n, QStringLiteral("there are %1 where the grid needs %2")
                                 .arg(c.size())
                                 .arg(size));
                return c;
            };
            edges[i] = axis(i ? "y_edges" : "x_edges", sizes[i] + 1);
            centres[i] = axis(i ? "y_centres" : "x_centres", sizes[i]);
        }
        return {args, std::make_shared<Dataset2D>(std::move(rows), ranges[0], ranges[1], edges[0],
                                                  edges[1], centres[0], centres[1])};
    }

    // --- what several datasets are made by
    struct Producer {
        QString kind;
        QVariantMap settings;
        std::shared_ptr<const HistogramParams> histogram;
        std::shared_ptr<const FilterParams> filter;
        std::shared_ptr<PluginCall> plugin;
    };
    struct Product {
        const PyNode* node;
        QString path, producer; // (the path of the first)
    };

    void readMade(const PyNode& node, const QString& path) {
        const Args args(node, "kind settings|output type quantity unit rows tags origin");
        args.need("kind");
        const QString kind = args.text("kind");
        const bool other = kind.startsWith(datapath::kSeparator);
        if (!other)
            m_producers[path] = {kind, args.dict("settings"), {}, {}, {}};
        m_products.push_back({&node, path, other ? datapath::canonical(kind) : path});
    }

    void makeProducers() {
        for (const Product& p : m_products) {
            const PyNode& node = *p.node;
            const Args args(node, "kind settings|output type quantity unit rows tags origin");
            const auto it = m_producers.find(p.producer);
            if (it == m_producers.end())
                fail(node, QStringLiteral("'%1' is not made by anything").arg(p.producer));
            try {
                addDataset(args, p.path, product(it->second, args, node));
            } catch (const Error& e) {
                fail(node, e.message());
            }
        }
    }

    static std::shared_ptr<const Dataset> product(Producer& p, const Args& args,
                                                  const PyNode& node) {
        const QVariantMap& s = p.settings;
        const auto text = [&](const char* key) { return s.value(QLatin1String(key)).toString(); };
        const auto list = [&](const char* key) {
            QVariantList items;
            pySequence(s.value(QLatin1String(key)), &items);
            QStringList out;
            for (const QVariant& i : std::as_const(items))
                out << i.toString();
            return out;
        };
        const QString output = args.text("output");
        if (p.kind == QLatin1String("grid of points"))
            return std::make_shared<Dataset2DXYZExpression>(text("x"), text("y"), text("z"));
        if (p.kind == QLatin1String("grid of function"))
            return std::make_shared<Dataset2DXYFunc>(s.value(QStringLiteral("x")),
                                                     s.value(QStringLiteral("y")), text("z"));
        if (p.kind == QLatin1String("histogram")) {
            if (!p.histogram)
                p.histogram = std::make_shared<HistogramParams>(HistogramParams{
                    text("expr"), s.value(QStringLiteral("binparams")),
                    s.value(QStringLiteral("binmanual")), text("method"), text("cumulative"),
                    s.value(QStringLiteral("errors")).toBool()});
            if (output == QLatin1String("bins"))
                return std::make_shared<DatasetHistoBins>(p.histogram);
            if (output == QLatin1String("values"))
                return std::make_shared<DatasetHistoValues>(p.histogram);
            fail(node, QStringLiteral("a histogram gives \"bins\" and \"values\""));
        }
        if (p.kind == QLatin1String("filter")) {
            if (!p.filter)
                p.filter = std::make_shared<FilterParams>(
                    FilterParams{text("expr"), list("datasets"), text("prefix"), text("suffix"),
                                 s.value(QStringLiteral("invert")).toBool(),
                                 s.value(QStringLiteral("replaceblanks")).toBool()});
            return std::make_shared<DatasetFiltered>(
                p.filter, output, args.text("type", QStringLiteral("numeric")));
        }
        if (p.kind == QLatin1String("plugin")) {
            if (!p.plugin) {
                p.plugin = std::make_shared<PluginCall>();
                p.plugin->plugin = text("plugin");
                p.plugin->fields = s.value(QStringLiteral("fields")).toMap();
                p.plugin->names = list("names");
                p.plugin->kinds = list("kinds");
                if (p.plugin->names.size() != p.plugin->kinds.size())
                    fail(node, QStringLiteral("a plugin needs a kind for each of its names"));
                p.plugin->outputs.resize(size_t(p.plugin->names.size()));
            }
            const qsizetype i = p.plugin->names.indexOf(output);
            if (i < 0)
                fail(node, QStringLiteral("the plugin gives no '%1'").arg(output));
            emptyDatasetOfKind(p.plugin->kinds[i]); // (throws if it is none)
            auto ds = std::make_shared<DatasetPluginOutput>(p.plugin, int(i));
            p.plugin->outputs[size_t(i)] = ds;
            return ds;
        }
        fail(node, QStringLiteral("'%1' makes no data").arg(p.kind));
    }

    // --- operations
    static void readKind(const Args& args, Analysis& a) {
        const PyNode& kind = args.need("kind");
        a.kind = args.text("kind");
        a.settings = args.dict("settings");
        const QString update = args.text("update", QStringLiteral("auto"));
        if (update != QLatin1String("auto") && update != QLatin1String("manual"))
            fail(kind, QStringLiteral("update is 'auto' or 'manual'"));
        a.manual = update == QLatin1String("manual");
        for (const auto& [output, format] : args.dict("formats").asKeyValueRange())
            a.formats[output] = format.toString();
    }

    void readRule(const PyNode& node, const QString& path) {
        const Args args(node, "kind settings|each into update formats units");
        Analysis a;
        readKind(args, a);
        const PyNode& each = args.need("each");
        a.each = isText(each) ? QStringList{args.text("each")} : texts(each);
        args.need("into");
        a.into = args.text("into");
        for (const auto& [output, unit] : args.dict("units").asKeyValueRange())
            a.units[output] = unit.toString();
        if (const QString why = patternProblem(a.each); !why.isEmpty())
            fail(each, QStringLiteral("Rule(): %1").arg(why));
        if (a.into.isEmpty() || a.into.contains(datapath::kSeparator) ||
            datapath::canonical(a.into) != a.into)
            fail(node, QStringLiteral("Rule(): '%1' cannot be a name").arg(a.into));
        m_parts[path] = a;
    }

    // What rules made, as they say
    void applyRules() {
        for (auto& [name, part] : m_parts) {
            auto* a = std::get_if<Analysis>(&*part);
            if (!a || a->rule.isEmpty())
                continue;
            const auto it = m_parts.find(a->rule);
            const auto* rule = it == m_parts.end() ? nullptr : std::get_if<Analysis>(&*it->second);
            if (!rule || !rule->isRule()) {
                m_line = m_lines.value(name);
                throw Error(QStringLiteral("there is no rule '%1'").arg(a->rule));
            }
            a->kind = rule->kind;
            a->settings = rule->settings;
            a->manual = rule->manual;
            a->formats = rule->formats;
            a->units = rule->units;
        }
    }

    void readOperation(const PyNode& node, const PyNode* items, const QString& path) {
        addName(node, path);
        const bool made = node.isCall("From");
        const Args args(node, made ? "rule|inputs extra units quantities"
                                   : "kind settings|update formats inputs extra units quantities");
        Analysis a;
        if (made) {
            args.need("rule");
            // (its kind and settings when all are read: applyRules())
            const auto rule = datapath::resolve(args.text("rule"), datapath::folderOf(path));
            if (!rule || rule->isEmpty())
                fail(node, QStringLiteral("From() needs the path of a rule"));
            a.rule = *rule;
        } else {
            readKind(args, a);
        }
        a.inputs = args.dict("inputs");
        for (const auto& [output, unit] : args.dict("units").asKeyValueRange())
            m_tree.attributes[datapath::joined(path, output)].unit = unit.toString();
        for (const auto& [output, quantity] : args.dict("quantities").asKeyValueRange())
            m_tree.attributes[datapath::joined(path, output)].quantity = quantity.toString();
        if (items) {
            auto results = std::make_shared<AnalysisResult>();
            results->ok = true;
            results->extra = args.dict("extra");
            if (items->kind != PyNode::Kind::Dict)
                fail(*items, QStringLiteral("a dict is expected"));
            for (const auto& [name, item] : items->members) {
                readResult(item, name, *results);
                m_tree.order << datapath::joined(path, name);
            }
            a.results = results;
        }
        m_parts[path] = a;
    }

    void readResult(const PyNode& node, const QString& name, AnalysisResult& r) const {
        if (!node.isCall("Value")) {
            if (node.kind != PyNode::Kind::Call)
                fail(node, QStringLiteral("a result must be a Value(), Column(), Grid() or Array()"));
            const auto ds = readDataset(node).second;
            if (dynamic_cast<const DerivedDataset*>(ds.get()))
                fail(node, QStringLiteral("a result cannot be an Expression()"));
            r.datasets[name] = ds;
            r.made[name] = ds->dimensions() == 2    ? QStringLiteral("2d")
                           : ds->dimensions() != 1  ? QStringLiteral("nd")
                           : ds->dataType() == QLatin1String("numeric") ? QStringLiteral("1d")
                           : ds->dataType() == QLatin1String("text")    ? QStringLiteral("text")
                                                                        : QStringLiteral("date");
            return;
        }
        const Variable v = readValue(Args(node, "value|error type"));
        VariableValue out;
        out.ok = true;
        if (v.kind == Variable::Kind::Number) {
            const auto value = [&](const QString& e) {
                bool ok = false;
                const double d = pyNumber(e, &ok);
                if (!ok)
                    fail(node, QStringLiteral("a result must be a number, not an expression"));
                return d;
            };
            out.number = value(v.value);
            if (!v.error.isEmpty())
                out.error = value(v.error);
        } else {
            out.text = v.value;
            if (v.kind == Variable::Kind::Date)
                out.number = dateStringToDate(v.value);
        }
        r.variables[name] = out;
        r.made[name] = variableKindName(v.kind);
    }

    static double pyNumber(const QString& e, bool* ok) {
        *ok = true;
        if (e == QLatin1String("nan"))
            return std::numeric_limits<double>::quiet_NaN();
        if (e == QLatin1String("inf") || e == QLatin1String("-inf"))
            return e.startsWith(QLatin1Char('-')) ? -HUGE_VAL : HUGE_VAL;
        return e.toDouble(ok);
    }

    static void completeOperation(const QString& name, Analysis& a,
                                  LoadResult& r) {
        const auto kind = analysisKind(a.kind);
        if (kind)
            a.settings = completeSettings(*kind, a.settings);
        // (kept if it is not calculated here, or may not be; the kinds of what it
        // gives are for when its own kind is not there)
        if (a.results && kind && !kind->keeps) {
            if (a.manual) {
                auto own = std::make_shared<AnalysisResult>(*a.results);
                own->made.clear();
                a.results = own;
            } else {
                a.results.reset();
                a.inputs.clear();
            }
        }
        if (!kind && a.results && !isUserKind(a.kind))
            r.warnings << QStringLiteral("%1. Operation '%2' has the results saved with it")
                              .arg(analysisKindProblem(a.kind), name);
        if (const QString other = otherVersion(a); !other.isEmpty())
            r.warnings << QStringLiteral("Operation '%1': %2. RunOperation calculates them again")
                              .arg(name, other);
    }

    // --- the figure
    void applyWidget(Document& doc, CommandInterface& ci, const PyNode& node, LoadResult& r,
                     bool root) {
        const Args args(node, "type settings|items");
        m_line = node.line;
        args.need("type");
        const Widget* w = doc.resolveWidget(nullptr, ci.CurrentPath());
        if (root && args.text("type") != w->typeName())
            fail(node, QStringLiteral("the figure must be a Widget('%1')").arg(w->typeName()));
        if (const PyNode* settings = args.get("settings"))
            applySettings(ci, w->settings(), *settings, QString(), r);
        const PyNode* items = args.get("items");
        if (!items)
            return;
        if (items->kind != PyNode::Kind::Dict)
            fail(*items, QStringLiteral("a dict of widgets is expected"));
        for (const auto& [name, child] : items->members) {
            if (!child.isCall("Widget"))
                fail(child, QStringLiteral("a Widget() is expected"));
            m_line = child.line;
            const Args its(child, "type settings|items");
            its.need("type");
            const QString added = ci.Add(its.text("type"), {{QStringLiteral("name"), name},
                                                            {QStringLiteral("autoadd"), false}});
            ci.To(added);
            applyWidget(doc, ci, child, r, false);
            ci.To(QStringLiteral(".."));
        }
    }

    void applySettings(CommandInterface& ci, const SettingsGroup& group, const PyNode& node,
                       const QString& path, LoadResult& r) {
        if (node.kind != PyNode::Kind::Dict)
            fail(node, QStringLiteral("a dict of settings is expected"));
        for (const auto& [name, value] : node.members) {
            const QString at = path + name;
            if (const SettingsGroup* inner = group.group(name)) {
                applySettings(ci, *inner, value, at + QLatin1Char('/'), r);
                continue;
            }
            try {
                if (!group.setting(name))
                    throw Error(QStringLiteral("there is no setting of this name"));
                if (value.isCall("Reference")) {
                    const Args args(value, "path");
                    args.need("path");
                    ci.SetToReference(at, args.text("path"));
                } else if (const auto e = expressionOf(value)) {
                    ci.SetToExpression(at, *e);
                } else if (value.isValue()) {
                    ci.Set(at, value.value());
                } else {
                    fail(value, QStringLiteral("'%1' has no value that a setting can have").arg(name));
                }
            } catch (const Error& e) {
                // (the rest of the document is as good)
                r.warnings << QStringLiteral("Line %1: setting '%2' of '%3' was left out: %4")
                                  .arg(value.line)
                                  .arg(at, ci.CurrentPath(), e.message());
            }
        }
    }

    struct Custom {
        const char* type;
        QString name;
        QVariant value;
        int line;
    };

    const QString m_directory;
    const StoredArrays& m_arrays;
    std::vector<std::pair<QString, PyNode>> m_text;
    const PyNode* m_figure = nullptr;
    int m_line = 0;
    int m_compat = -1; // (the newest)
    bool m_hasValues = false; // (of what is linked)
    std::vector<Custom> m_customs;
    QStringList m_statements;
    OperationDatasetEntriesSet::Entries m_datasets;
    OperationPartsSet::New m_parts;
    DataTreeState m_tree;
    QHash<QString, int> m_lines; // of the things there are
    std::deque<Source> m_files;  // (they stay where they are)
    QHash<QString, std::vector<Source*>> m_sourcesOf; // by folder
    QStringList m_nearest; // the folders around that have sources
    std::vector<std::shared_ptr<const LinkedFile>> m_links;
    std::map<QString, Producer> m_producers;
    std::vector<Product> m_products;
};

} // namespace

bool isDocumentText(const QString& text) {
    for (const QStringView part : qTokenize(text, u'\n')) {
        QStringView line = part.trimmed();
        if (line.startsWith(QChar(0xfeff)))
            line = line.mid(1).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        return line.startsWith(QLatin1String("document")) &&
               line.mid(8).trimmed().startsWith(QLatin1Char('='));
    }
    return false;
}

LoadResult loadDocumentText(Document& doc, const QString& text, const QString& directory,
                            bool trusted, const StoredArrays& arrays, bool readFiles) {
    LoadResult r;
    Reader reader(directory, arrays);
    try {
        reader.read(text);
    } catch (const ScriptSyntaxError& e) {
        r.error = QStringLiteral("Line %1: %2").arg(e.line()).arg(e.message());
        r.errorLine = e.line();
        return r;
    }
    const auto failed = [&](const QString& why, int line) {
        r.error = line ? QStringLiteral("Line %1: %2").arg(line).arg(why) : why;
        r.errorLine = line;
        r.warnings.clear();
        clearDocument(doc);
        doc.setTrusted(false);
    };
    try {
        reader.apply(doc, trusted, readFiles, r);
        r.ok = true;
    } catch (const ScriptSyntaxError& e) {
        failed(e.message(), e.line());
    } catch (const Error& e) {
        failed(e.message(), reader.line());
    }
    doc.clearHistory();
    doc.setModified(false);
    return r;
}

bool holdsOnlyStyles(const QString& text) {
    if (!isDocumentText(text))
        return true;
    try {
        checkFormatFirst(text); // (what is in another is not known)
        for (const auto& [name, node] : parsePyAssignments(text))
            if (name == QLatin1String("data") ||
                (name == QLatin1String("figure") && node.isCall("Widget") &&
                 Args(node, "type settings|items").get("items")))
                return false;
    } catch (const ScriptSyntaxError&) {
        return false; // (perhaps to be repaired)
    } catch (const Error&) {
        return false;
    }
    return true;
}

QStringList loadDocumentStyles(Document& doc, const QString& text, const QString& descr) {
    const StoredArrays none;
    Reader reader({}, none);
    LoadResult r;
    doc.beginBatch(descr);
    try {
        reader.readStyles(text);
        reader.applyStyles(doc, r);
    } catch (const ScriptSyntaxError& e) {
        doc.abortBatch();
        throw Error(QStringLiteral("Line %1: %2").arg(e.line()).arg(e.message()));
    } catch (...) {
        doc.abortBatch();
        throw;
    }
    doc.endBatch();
    return r.warnings;
}

} // namespace feusz
