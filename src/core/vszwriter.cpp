// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/vszwriter.h"

#include "core/analysis.h"
#include "core/datasetedit.h"
#include "core/document.h"
#include "core/error.h"
#include "core/linkedfile.h"
#include "core/pyrepr.h"
#include "core/readhdf5.h"
#include "core/setting.h"
#include "core/vszreader.h"
#include "core/widget.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QSaveFile>

#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace feusz {

namespace {

// Veusz Setting.saveText() (veusz/setting/setting.py).
QString settingSaveTextImpl(const Setting& s, const QString& rootname, bool saveAll);

// Lines that only Feusz may read, as comments for Veusz
QString commentedForVeusz(const QString& text) {
    const QLatin1StringView prefix(kFeuszCommentPrefix);
    QString out;
    out.reserve(text.size() + 16);
    for (const QStringView line : QStringView(text).split(QLatin1Char('\n'))) {
        if (line.isEmpty())
            continue;
        if (!line.startsWith(prefix))
            out += prefix;
        out += line;
        out += QLatin1Char('\n');
    }
    return out;
}

// A value with its colours "auto:<palette>" as "auto" (in lists too)
QVariant withoutElementPalettes(const QVariant& v, bool& changed) {
    if (v.typeId() == QMetaType::QString) {
        if (v.toString().startsWith(QLatin1String("auto:"), Qt::CaseInsensitive)) {
            changed = true;
            return QStringLiteral("auto");
        }
        return v;
    }
    QVariantList items;
    if (!pySequence(v, &items))
        return v;
    bool any = false;
    for (QVariant& i : items)
        i = withoutElementPalettes(i, any);
    if (!any)
        return v;
    changed = true;
    if (v.canConvert<PyTuple>() && v.userType() == qMetaTypeId<PyTuple>())
        return QVariant::fromValue(PyTuple{items});
    return items;
}

// What Veusz reads instead of the value of `s`, if that has something only
// Feusz knows; invalid: the default. nullopt: Veusz knows the value.
std::optional<QVariant> valueForVeusz(const Setting& s) {
    if (s.state().expression)
        return s.value(); // (as it is now)
    if (s.state().reference || !s.state().value)
        return std::nullopt;
    const SettingSpec& sp = s.spec();
    const QVariant& value = *s.state().value;
    if (sp.feuszChoices.contains(value.toString())) {
        // the choice nearest to it
        QString near = value.toString();
        if (near == QLatin1String("stacked-relative"))
            near = QStringLiteral("stacked");
        else if (near.startsWith(QLatin1String("outside-")))
            near = near.mid(8);
        const bool known = !sp.feuszChoices.contains(near) && sp.choices.contains(near);
        return known ? QVariant(near) : QVariant();
    }
    // ((Feusz, colour design §1) an element's own palette, "auto:<name>",
    // alone or in a bar's fills or lines)
    if (sp.cls == QLatin1String("Color") || sp.cls == QLatin1String("FillSet") ||
        sp.cls == QLatin1String("LineSet")) {
        bool changed = false;
        const QVariant out = withoutElementPalettes(value, changed);
        if (changed)
            return out;
    }
    return std::nullopt;
}

QString settingSaveText(const Setting& s, const QString& rootname, bool saveAll,
                        Dialect dialect) {
    QString text = settingSaveTextImpl(s, rootname, saveAll);
    if (dialect == Dialect::Veusz && s.spec().feuszOnly && !text.isEmpty())
        text = commentedForVeusz(text);
    // (a value for Veusz, then its own for Feusz)
    else if (dialect == Dialect::Veusz && !text.isEmpty())
        if (const std::optional<QVariant> forVeusz = valueForVeusz(s)) {
            text = commentedForVeusz(text);
            if (forVeusz->isValid())
                text.prepend(QStringLiteral("Set('%1', %2)\n")
                                 .arg(rootname + s.spec().name, pyRepr(*forVeusz)));
        }
    return text;
}

QString settingSaveTextImpl(const Setting& s, const QString& rootname, bool saveAll) {
    const SettingSpec& sp = s.spec();
    // SettingBackwardCompat.saveText() returns '' and readonly settings
    // are never written.
    if (sp.isBackwardCompat() || sp.readonly)
        return {};
    // (Feusz' own settings at their defaults never: Veusz could not read
    // them)
    if ((!saveAll || sp.feuszOnly) && s.isDefault())
        return {};

    const QString path = rootname + sp.name;
    const SettingState& st = s.state();
    if (st.reference)
        return QStringLiteral("SetToReference('%1', %2)\n").arg(path, pyReprString(*st.reference));
    if (st.expression)
        return QStringLiteral("SetToExpression('%1', %2)\n").arg(path, pyReprString(*st.expression));
    if (st.value)
        return QStringLiteral("Set('%1', %2)\n").arg(path, pyRepr(*st.value));

    // saveAll of a setting in its default state: write the default link
    const DefaultSpec def = s.effectiveDefault();
    if (s.stylesheetSetting()) {
        if (def.ref.startsWith(QLatin1String(".."))) {
            QVariantList paths{s.stylesheetPath(), def.ref};
            return QStringLiteral("SetToReference('%1', %2)\n").arg(path, pyRepr(paths));
        }
        return QStringLiteral("SetToReference('%1', %2)\n")
            .arg(path, pyReprString(s.stylesheetPath()));
    }
    if (!def.ref.isEmpty())
        return QStringLiteral("SetToReference('%1', %2)\n").arg(path, pyReprString(def.ref));
    // (Veusz holds the default normalised: a Float default of 10 is 10.0)
    QVariant value = def.value;
    if (sp.cls == QLatin1String("Float") || sp.cls == QLatin1String("FloatSlider")) {
        try {
            value = s.normalize(value);
        } catch (const Error&) {
        }
    }
    return QStringLiteral("Set('%1', %2)\n").arg(path, pyRepr(value));
}

} // namespace

QString settingsSaveText(const SettingsGroup& group, const QString& rootname, bool saveAll,
                         Dialect dialect) {
    QString text;
    for (const auto& node : group.children()) {
        if (node->isGroup())
            text += settingsSaveText(*static_cast<const SettingsGroup*>(node.get()),
                                     rootname + node->name() + QLatin1Char('/'), saveAll,
                                     dialect);
        else
            text += settingSaveText(*static_cast<const Setting*>(node.get()), rootname, saveAll,
                                    dialect);
    }
    return text;
}

QString widgetSaveText(const Widget& widget, bool saveAll) {
    QString text = settingsSaveText(widget.settings(), {}, saveAll);
    for (const auto& c : widget.children()) {
        const QString name = pyReprString(c->name());
        text += QStringLiteral("Add('%1', name=%2, autoadd=False)\n").arg(c->typeName(), name);
        const QString ctext = widgetSaveText(*c, saveAll);
        if (!ctext.isEmpty())
            text += QStringLiteral("To(%1)\n%2To('..')\n").arg(name, ctext);
    }
    return text;
}

static QString documentHeader(const Document& doc) {
    QString text;
    // Veusz Document._writeFileHeader(); the version comment is informative.
    text += QStringLiteral("# Feusz saved document (version %1, Veusz %2 compatible)\n")
                .arg(QCoreApplication::applicationVersion().isEmpty()
                         ? QStringLiteral("dev")
                         : QCoreApplication::applicationVersion(),
                     doc.spec().veuszVersion());
    text += QStringLiteral("# Saved at %1\n\n")
                .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    text += QStringLiteral("SetCompatLevel(%1)\n").arg(doc.compatLevel());
    return text;
}

QString partsSaveText(const Document& doc) {
    QString text;
    for (const auto& [name, part] : doc.parts())
        // (operations: operationsSaveText())
        if (!std::holds_alternative<Analysis>(part) && madeBy(doc, name).isEmpty())
            text += partSaveText(name, part);
    return text;
}

namespace {

// The values of dataset `name`, made by an operation, that are saved with
// its results; else nullptr
std::shared_ptr<const Dataset> outputValues(const Document& doc,
                                            const DatasetAnalysisOutput& ds) {
    if (!doc.analysis(ds.analysis()))
        return nullptr;
    if (const Analysis a = analysisToSave(doc, ds.analysis()); a.results)
        if (const auto it = a.results->datasets.find(ds.output()); it != a.results->datasets.end())
            return it->second;
    return nullptr;
}

// The operations, after the datasets and the functions they use
QString operationsSaveText(const Document& doc) {
    QString text;
    for (const auto& [name, part] : doc.parts())
        if (std::holds_alternative<Analysis>(part))
            text += partSaveText(name, analysisToSave(doc, name));
    return text;
}

} // namespace

QString documentSaveText(const Document& doc, const QString& saveDir, LinkedData linked) {
    return documentHeader(doc) + dataSaveText(doc, saveDir, linked) + widgetSaveText(*doc.root());
}

// Tags form HDF5 path components. For a tag that cannot be a component,
// keep the affected datasets and TagDatasets call together in the script.
static bool scriptTag(const QString& tag) {
    return tag.isEmpty() || tag == QLatin1String(".") || tag.contains(QLatin1Char('/')) ||
           tag.contains(QChar::Null);
}

// The imports whose values are saved, with the names of these
static QString keptImports(const Document& doc, const QString& saveDir) {
    std::map<const LinkedFile*, std::pair<QStringList, QStringList>> names;
    std::vector<const LinkedFile*> inOrder;
    const auto of = [&](const std::shared_ptr<const LinkedFile>& link) {
        const auto [it, fresh] = names.try_emplace(link.get());
        if (fresh)
            inOrder.push_back(link.get());
        return it;
    };
    for (const auto& [name, entry] : doc.datasets())
        if (entry.link && entry.link->keepsValues())
            of(entry.link)->second.first << name;
    for (const auto& [name, part] : doc.parts())
        if (const auto* v = std::get_if<Variable>(&part); v && v->link)
            of(v->link)->second.second << name;
    QString text;
    for (const LinkedFile* link : inOrder)
        text += link->saveText(saveDir, names[link].first, names[link].second);
    return text;
}

static QString dataScript(const Document& doc, const QString& saveDir, LinkedData linked,
                          Vszh5Document* h5) {
    // Veusz Document.saveToFile(): linked files, then datasets sorted by
    // name, dataset tags, then custom definitions.
    QString text = partsSaveText(doc);
    std::set<const LinkedFile*> savedLinks;
    const bool embedded = linked == LinkedData::Embedded;
    for (const auto& [name, entry] : doc.datasets())
        if (entry.link && !embedded && !entry.link->keepsValues() &&
            savedLinks.insert(entry.link.get()).second)
            text += entry.link->saveText(saveDir);
    for (const auto& [name, entry] : doc.datasets())
        if (entry.link && embedded) {
            if (const auto values = datasetCopy(doc, name))
                text += values->saveText(name);
        } else if (!entry.link || entry.link->keepsValues()) {
            const auto* derived = dynamic_cast<const DerivedDataset*>(entry.dataset.get());
            if (const auto* made = dynamic_cast<const DatasetAnalysisOutput*>(derived)) {
                if (const auto values = outputValues(doc, *made))
                    text += values->saveText(name);
            } else if (derived) {
                text += derived->saveTextIn(doc, name);
            }
            else if (h5 && !dynamic_cast<const DatasetRange*>(entry.dataset.get()) &&
                     name != QLatin1String(".") &&
                     std::none_of(entry.tags.begin(), entry.tags.end(), scriptTag))
                h5->datasets[name] = entry.dataset;
            else
                text += entry.dataset->saveText(name);
        }

    // (Feusz) imports by the user's plugins, after the values they gave
    if (!embedded)
        text += keptImports(doc, saveDir);

    // Statements Feusz does not model are kept verbatim in their
    // original order; custom definitions go last as in Veusz.
    auto isCustom = [](const QString& s) {
        return s.startsWith(QLatin1String("AddCustom")) ||
               s.startsWith(QLatin1String("RemoveCustom"));
    };
    auto emitStatement = [&text](const QString& stmt) {
        text += stmt;
        if (!stmt.endsWith(QLatin1Char('\n')))
            text += QLatin1Char('\n');
    };
    for (const QString& stmt : doc.preservedStatements())
        if (!isCustom(stmt))
            emitStatement(stmt);

    // Veusz saveDatasetTags()
    std::map<QString, QVariantList> bytag;
    for (const auto& [name, entry] : doc.datasets())
        for (const QString& t : entry.tags)
            if (h5 && !scriptTag(t))
                h5->tags[t] << name;
            else
                bytag[t] << name;
    for (const auto& [tag, names] : bytag)
        text += QStringLiteral("TagDatasets(%1, %2)\n").arg(pyReprString(tag), pyRepr(names));

    for (const QString& stmt : doc.preservedStatements())
        if (isCustom(stmt))
            emitStatement(stmt);

    text += customsSaveText(doc);
    text += operationsSaveText(doc);

    // (Feusz, data_structure.md) what the tree has besides the things
    const DataTreeState& tree = doc.dataTree();
    for (const auto& [name, a] : tree.attributes.asKeyValueRange())
        if (madeBy(doc, name).isEmpty()) {
            text += QStringLiteral("SetDataAttributes(%1").arg(pyReprString(name));
            for (const auto& [arg, value] : {std::pair{"quantity", a.quantity},
                                             std::pair{"unit", a.unit}, std::pair{"rows", a.rows}})
                if (!value.isEmpty())
                    text += QStringLiteral(", %1=%2").arg(QLatin1String(arg), pyReprString(value));
            text += QLatin1String(")\n");
        }
    for (const QString& name : tree.order)
        if (name.endsWith(QLatin1Char('/')))
            text += QStringLiteral("AddFolder(%1)\n").arg(pyReprString(name.chopped(1)));
    return text;
}

QString dataSaveText(const Document& doc, const QString& saveDir, LinkedData linked) {
    return dataScript(doc, saveDir, linked, nullptr);
}

bool isVeuszFileName(const QString& filename) {
    const QString ext = QFileInfo(filename).suffix().toLower();
    return ext == QLatin1String("vsz") || ext == QLatin1String("vszh5");
}

void saveDocumentFile(const Document& doc, const QString& filename, SaveFormat format) {
    const QFileInfo info(filename);
    const QString ext = info.suffix().toLower();
    if (isVeuszFileName(filename))
        throw Error(QStringLiteral("Cannot save '%1': Feusz opens .%2 files but does not save them. "
                                   "Save as .fsz or .fszh5")
                        .arg(filename, ext));
    QSaveFile file(filename);
    auto failed = [&] {
        return Error(QStringLiteral("Cannot save '%1': %2").arg(filename, file.errorString()));
    };
    if (!file.open(QIODevice::WriteOnly))
        throw failed();
    if (format == SaveFormat::Hdf5 ||
        (format == SaveFormat::ByName && ext == QLatin1String("fszh5"))) {
        Vszh5Document h5;
        h5.veuszVersion = doc.spec().veuszVersion();
        h5.script = documentHeader(doc);
        h5.script += dataScript(doc, info.absolutePath(), LinkedData::Linked, &h5);
        h5.script += widgetSaveText(*doc.root());
        writeVszh5Document(h5, file);
    } else {
        const QByteArray bytes = documentSaveText(doc, info.absolutePath()).toUtf8();
        if (file.write(bytes) != bytes.size())
            throw failed();
    }
    if (!file.commit())
        throw failed();
}

QString customsSaveText(const Document& doc) {
    // Veusz Evaluate.saveCustomDefinitions()
    using Kind = Document::CustomKind;
    const std::pair<Kind, const char*> kinds[] = {{Kind::Import, "import"},
                                                  {Kind::Definition, "definition"},
                                                  {Kind::Color, "color"},
                                                  {Kind::Colormap, "colormap"},
                                                  {Kind::Palette, "palette"}};
    QString text;
    for (const auto& [kind, ctype] : kinds)
        for (const auto& [name, value] : doc.customs(kind))
            text += QStringLiteral("AddCustom(%1, %2, %3)\n")
                        .arg(pyReprString(QString::fromLatin1(ctype)), pyReprString(name),
                             pyRepr(value));
    return text;
}

QString styleSheetSaveText(const Document& doc, Dialect dialect) {
    // Veusz exportStyleSheet(): stylesheet.saveText(True, rootname='')
    for (const auto& node : doc.root()->settings().children())
        if (node->isGroup() && node->name() == QLatin1String("StyleSheet"))
            return settingsSaveText(*static_cast<const SettingsGroup*>(node.get()),
                                    QStringLiteral("StyleSheet/"), true, dialect);
    return {};
}

QString styleSheetFileText(const Document& doc) {
    // Veusz Document.exportStyleSheet()
    return QStringLiteral("# Feusz exported stylesheet (version %1)\n# Saved at %2\n\n")
               .arg(QCoreApplication::applicationVersion().isEmpty()
                        ? QStringLiteral("dev")
                        : QCoreApplication::applicationVersion(),
                    QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)) +
           styleSheetSaveText(doc, Dialect::Veusz);
}

} // namespace feusz
