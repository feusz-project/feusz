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
QString settingSaveText(const Setting& s, const QString& rootname) {
    const SettingSpec& sp = s.spec();
    // SettingBackwardCompat.saveText() returns '' and readonly settings
    // are never written.
    if (sp.isBackwardCompat() || sp.readonly)
        return {};
    if (s.isDefault())
        return {};

    const QString path = rootname + sp.name;
    const SettingState& st = s.state();
    if (st.reference)
        return QStringLiteral("SetToReference('%1', %2)\n").arg(path, pyReprString(*st.reference));
    if (st.expression)
        return QStringLiteral("SetToExpression('%1', %2)\n").arg(path, pyReprString(*st.expression));
    if (st.value)
        return QStringLiteral("Set('%1', %2)\n").arg(path, pyRepr(*st.value));
    return {};
}

// Veusz Settings.saveText(): commands restoring non-default settings of
// `group`, with setting paths prefixed by `rootname`.
QString settingsSaveText(const SettingsGroup& group, const QString& rootname = {}) {
    QString text;
    for (const auto& node : group.children())
        text += node->isGroup()
                    ? settingsSaveText(*static_cast<const SettingsGroup*>(node.get()),
                                       rootname + node->name() + QLatin1Char('/'))
                    : settingSaveText(*static_cast<const Setting*>(node.get()), rootname);
    return text;
}

} // namespace

QString widgetSaveText(const Widget& widget) {
    QString text = settingsSaveText(widget.settings());
    for (const auto& c : widget.children()) {
        const QString name = pyReprString(c->name());
        text += QStringLiteral("Add('%1', name=%2, autoadd=False)\n").arg(c->typeName(), name);
        const QString ctext = widgetSaveText(*c);
        if (!ctext.isEmpty())
            text += QStringLiteral("To(%1)\n%2To('..')\n").arg(name, ctext);
    }
    return text;
}

static QString documentHeader(const Document& doc) {
    QString text;
    // Veusz Document._writeFileHeader(); the version comment is informative.
    text += QStringLiteral("# Feusz commands (version %1, Veusz %2 compatible)\n")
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

QString documentCommandText(const Document& doc, const QString& saveDir, LinkedData linked) {
    return documentHeader(doc) + dataSaveText(doc, saveDir, linked) + widgetSaveText(*doc.root());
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

QString dataSaveText(const Document& doc, const QString& saveDir, LinkedData linked) {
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
            } else {
                text += entry.dataset->saveText(name);
            }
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

bool isVeuszFileName(const QString& filename) {
    const QString ext = QFileInfo(filename).suffix().toLower();
    return ext == QLatin1String("vsz") || ext == QLatin1String("vszh5") || ext == QLatin1String("vst");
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
        std::vector<StoredArray> arrays;
        const QString text =
            documentSaveText(doc, info.absolutePath(), LinkedData::Linked, &arrays);
        writeFszh5(text, arrays, file);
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

void saveStyleFile(const Document& doc, const QString& filename) {
    if (QFileInfo(filename).suffix().toLower() != QLatin1String("fsz"))
        throw Error(QStringLiteral("Styles are saved as .fsz files"));
    if (QFileInfo::exists(filename) && !holdsOnlyStyles(readTextFile(filename)))
        throw Error(QStringLiteral("There is a document with data or pages of this name, which "
                                   "would be lost. Choose another name"));
    QSaveFile file(filename);
    const QByteArray bytes = documentStyleText(doc).toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        throw Error(file.errorString());
}

} // namespace feusz
