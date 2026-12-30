// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/datasetrename.h"

#include "core/analysis.h"
#include "core/datapath.h"
#include "core/dataset.h"
#include "core/derived.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/linkedfile.h"
#include "core/operations.h"
#include "core/pyrepr.h"
#include "core/setting.h"
#include "core/spec.h"
#include "core/widget.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <functional>
#include <map>
#include <set>

namespace feusz {

namespace {

// Keep strings and comments intact. A dot between names can have spaces
// on either side. The odd elements of splitBits are these separators.
const QRegularExpression& splitRe() {
    static const QRegularExpression re(
        QStringLiteral(R"re(`[^`]*`|'(?:\\.|[^'\\])*'|"(?:\\.|[^"\\])*"|#[^\n]*|\s*\.\s*|[+\-*/()\[\],<>=!|%^~&\s:])re"));
    return re;
}

// (Feusz, dataset hierarchy H1) whether `text` spells canonical `name`
// ("/grp/x" spells "grp/x"); (H3) as read in data scope `scope` ("x"
// in "a" is "a/x")
bool sameName(const QString& text, const QString& name, const QString& scope = {}) {
    if (scope.isEmpty() && (text == name || datapath::canonical(text) == name))
        return true;
    const std::optional<QString> r = datapath::resolve(text, scope);
    return r && *r == name;
}

// (Feusz, dataset hierarchy H3) how `name` is written in data scope
// `scope`: relative to it if in it, else from the top level ("/x")
QString scopedName(const QString& name, const QString& scope) {
    return scope.isEmpty() ? name : datapath::reference(name, scope);
}

bool isString(const QVariant& v) {
    return v.typeId() == QMetaType::QString;
}

bool isPart(const QString& s) {
    return s == QLatin1String("data") || s == QLatin1String("serr") || s == QLatin1String("perr") ||
           s == QLatin1String("nerr");
}

// The bits of `expr` as Veusz re.split() gives them: words and, between
// them, the operators and quoted names (odd indices)
QStringList splitBits(const QString& expr) {
    QStringList bits;
    qsizetype at = 0;
    for (auto it = splitRe().globalMatch(expr); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        bits << expr.mid(at, m.capturedStart() - at) << m.captured();
        at = m.capturedEnd();
    }
    bits << expr.mid(at);
    return bits;
}

bool quoted(const QString& bit) {
    return bit.size() >= 2 && bit.startsWith(QLatin1Char('`')) && bit.endsWith(QLatin1Char('`'));
}

// Veusz substituteDatasets(): the dataset a word names, and its part
// ("" for none)
QString wordName(const QString& bit, QString* part) {
    QStringList bitbits = bit.split(QLatin1Char('_'));
    part->clear();
    if (bitbits.size() > 1 && isPart(bitbits.last()))
        *part = bitbits.takeLast();
    return bitbits.join(QLatin1Char('_'));
}

// Veusz evalDatasetExpression(): the whole text a dataset name, or else
// an expression of datasets
bool namesDataset(const Document& doc, const QString& text, const QString& name, bool whole,
                  const QString& scope = {}) {
    if (whole) {
        if (sameName(text, name, scope))
            return true;
        // A literal dataset called "run.x" takes precedence over an expression.
        const auto key = datapath::resolve(text, scope);
        if (key && doc.datasets().count(*key))
            return false;
    }
    return expressionNamesDataset(text, name, scope, &doc);
}

bool isDatasetSetting(const QString& cls) {
    return cls == QLatin1String("Dataset") || cls == QLatin1String("DatasetExtended") ||
           cls == QLatin1String("DatasetOrStr") || cls == QLatin1String("Datasets") ||
           cls == QLatin1String("BindingValues");
}

// Each setting that holds dataset names, with the setting whose value it
// uses (itself, or the style sheet's it follows)
void forEachDatasetSetting(const Document& doc,
                           const std::function<void(const Setting&, const Setting&)>& fn) {
    std::function<void(const SettingsGroup&)> group = [&](const SettingsGroup& g) {
        for (const auto& node : g.children()) {
            if (node->isGroup()) {
                group(*static_cast<const SettingsGroup*>(node.get()));
                continue;
            }
            const auto& s = *static_cast<const Setting*>(node.get());
            if (!isDatasetSetting(s.spec().cls) || s.spec().isBackwardCompat() ||
                s.state().reference)
                continue;
            const bool styleSheet = s.path().startsWith(QLatin1String("/StyleSheet/"));
            if (s.state().value) {
                fn(s, s);
            } else if (!styleSheet) {
                // a default: the style sheet's if it is set, else its own
                const Setting* ss = s.stylesheetSetting();
                fn(s, ss && ss->state().value ? *ss : s);
            }
        }
    };
    std::function<void(const Widget&)> widget = [&](const Widget& w) {
        group(w.settings());
        for (const auto& c : w.children())
            widget(*c);
    };
    if (doc.root())
        widget(*doc.root());
}

// Whether setting value `v` (of class `cls`) refers to dataset `name`
bool settingNames(const Document& doc, const QString& cls, const QVariant& v, const QString& name,
                  const QString& scope) {
    if (cls == QLatin1String("Datasets")) {
        QVariantList items;
        if (!pySequence(v, &items))
            return false;
        for (const QVariant& i : items)
            if (sameName(i.toString(), name, scope))
                return true;
        return false;
    }
    if (!isString(v))
        return false;
    // Veusz DatasetOrStr and Dataset getData(): the name only
    if (cls == QLatin1String("DatasetOrStr") || cls == QLatin1String("Dataset"))
        return sameName(v.toString(), name, scope);
    return namesDataset(doc, v.toString(), name, true, scope);
}

// (Feusz, dataset hierarchy H3) the data scope setting `s` is read in:
// its widget's
QString settingScope(const Setting& s) {
    return s.widget() ? effectiveDataScope(*s.widget()) : QString();
}

// Whether `name` is a part or an old definition: named in expressions, but
// no dataset
bool isDefinition(const Document& doc, const QString& name) {
    const auto& list = doc.customs(CustomKind::Definition);
    return std::any_of(list.begin(), list.end(),
                       [&](const auto& d) { return definitionName(d.first) == name; });
}
bool isPartName(const Document& doc, const QString& name) {
    return doc.part(name) || isDefinition(doc, name);
}

// The arguments of an old definition's name ("f(x, a=1)")
QStringList definitionArguments(const QString& name) {
    QStringList out;
    if (!name.contains(QLatin1Char('(')))
        return out;
    for (const QString& a : name.section(QLatin1Char('('), 1).section(QLatin1Char(')'), 0, 0)
                                .split(QLatin1Char(','), Qt::SkipEmptyParts))
        out << a.section(QLatin1Char('='), 0, 0).trimmed();
    return out;
}

// Whether old definition `d` uses `name` (a definition, the only names it
// can use)
bool definitionNames(const std::pair<QString, QVariant>& d, const QString& name) {
    return !definitionArguments(d.first).contains(name) &&
           expressionNamesDataset(d.second.toString(), name);
}

// The settings whose texts can name parts: labels ("%{{ a }}%"), the
// functions plotted and those that follow an expression (which can name
// datasets too); fn(setting, its text, whether it is a label)
void forEachPartSetting(const Document& doc,
                        const std::function<void(const Setting&, const QString&, bool)>& fn) {
    const std::function<void(const SettingsGroup&)> group = [&](const SettingsGroup& g) {
        g.forEachSetting([&](const Setting* s) {
            if (s->state().expression)
                return fn(*s, *s->state().expression, false);
            if (s->spec().isBackwardCompat() || !s->state().value || s->state().reference ||
                !isString(*s->state().value))
                return;
            const QString text = s->state().value->toString();
            if (isFunctionSetting(*s))
                fn(*s, text, false);
            else if (text.contains(QLatin1String("%{{")))
                fn(*s, text, true);
        });
    };
    const std::function<void(const Widget&)> widget = [&](const Widget& w) {
        group(w.settings());
        for (const auto& c : w.children())
            widget(*c);
    };
    if (doc.root())
        widget(*doc.root());
}

// Whether the text of a setting forEachPartSetting() gives names `name`
bool partSettingNames(const Document& doc, const Setting& s, const QString& text, bool label,
                      const QString& name) {
    const QString scope = settingScope(s);
    if (s.state().expression)
        return expressionNamesDataset(text, name, scope, &doc);
    if (!label)
        return !functionSettingNames(s).contains(
                   datapath::reference(name, scope).section(datapath::kSeparator, 0, 0)) &&
               expressionNamesDataset(text, name, scope, &doc);
    bool found = false;
    changedLabel(text, [&](const QString& expr) {
        found = found || expressionNamesDataset(expr, name, scope, &doc);
        return expr;
    });
    return found;
}

// (`own`: the words with another meaning in it)
bool textNames(const Document& doc, const QString& text, TextKind kind, const QStringList& own,
               const QString& name, const QString& scope) {
    if (own.contains(datapath::reference(name, scope).section(datapath::kSeparator, 0, 0)))
        return false;
    bool found = false;
    const auto one = [&](const QString& expr) {
        found = found || expressionNamesDataset(expr, name, scope, &doc);
        return expr;
    };
    if (kind == TextKind::Data)
        return namesDataset(doc, text, name, true, scope);
    if (kind == TextKind::Label)
        changedLabel(text, one);
    else
        one(text);
    return found;
}

QString datasetWhere(const QString& name) {
    return QStringLiteral("dataset ") + name;
}

// The places in a derived dataset that refer to `name`: (what, whole
// name allowed) for each expression; the filter's input list separately
struct DerivedTexts {
    std::vector<std::pair<QString, QString>> texts; // (what, expression)
    std::vector<bool> whole;
};

// (`forPart`: also those that cannot name datasets)
DerivedTexts derivedTexts(const Dataset& ds, bool forPart = false) {
    DerivedTexts out;
    auto add = [&](const char* what, const QString& text, bool whole) {
        if (!text.isEmpty()) {
            out.texts.emplace_back(QLatin1String(what), text);
            out.whole.push_back(whole);
        }
    };
    // Veusz DatasetExpression._evaluatePart(): substituteDatasets() only
    if (const auto* e = dynamic_cast<const DatasetExpression*>(&ds)) {
        add("expression", e->parts().data, false);
        add("symmetric error", e->parts().serr, false);
        add("negative error", e->parts().nerr, false);
        add("positive error", e->parts().perr, false);
    } else if (const auto* e2 = dynamic_cast<const Dataset2DExpression*>(&ds)) {
        // Veusz Dataset2DExpression.evalDataset(): evalDatasetExpression()
        add("expression", e2->expr(), true);
    } else if (const auto* xyz = dynamic_cast<const Dataset2DXYZExpression*>(&ds)) {
        // Veusz Dataset2DXYZExpression.evalDataset(): substituteDatasets()
        add("x expression", xyz->exprX(), false);
        add("y expression", xyz->exprY(), false);
        add("z expression", xyz->exprZ(), false);
    } else if (const auto* hb = dynamic_cast<const DatasetHistoBins*>(&ds)) {
        // Veusz DatasetHistoGenerator.getData(): evalDatasetExpression()
        add("histogram input", hb->params()->expr, true);
    } else if (const auto* hv = dynamic_cast<const DatasetHistoValues*>(&ds)) {
        add("histogram input", hv->params()->expr, true);
    } else if (const auto* f = dynamic_cast<const DatasetFiltered*>(&ds)) {
        // Veusz DatasetFilterGenerator.evaluateFilter()
        add("filter expression", f->params()->expr, true);
    } else if (const auto* xy = dynamic_cast<const Dataset2DXYFunc*>(&ds); xy && forPart) {
        add("function", xy->expr(), false);
    }
    return out;
}

bool variantNames(const QVariant& v, const QString& name) {
    QVariantList items;
    if (isString(v))
        return sameName(v.toString(), name);
    if (pySequence(v, &items)) {
        for (const QVariant& i : items)
            if (variantNames(i, name))
                return true;
    }
    if (v.typeId() == QMetaType::QVariantMap)
        for (const QVariant& i : v.toMap())
            if (variantNames(i, name))
                return true;
    return false;
}

// Whether plugin output `p` stands for a plugin that has `name` in its
// fields, but as one of its outputs
bool pluginNames(const DatasetPluginOutput* p, const QString& name) {
    if (!p || p->index() != 0 || !variantNames(p->call().fields, name))
        return false;
    for (const QString& output : p->call().names)
        if (sameName(output, name))
            return false;
    return true;
}

struct Match {
    qsizetype first, last;
    QString part;
};

// Whether word `i` is the name of an argument, "a" in "f(x, a=1)"
bool argumentName(const QStringList& bits, qsizetype i) {
    QStringList after;
    for (++i; i < bits.size() && after.size() < 2; ++i)
        if (!bits[i].trimmed().isEmpty())
            after << bits[i];
    return !after.isEmpty() && after.first() == QLatin1String("=") &&
           (after.size() < 2 || after.last() != QLatin1String("="));
}

// As driver.py::_folder_dataset: the first dataset ends a chain. Any
// subsequent attributes (e.g. .mean()) are not dataset names.
std::vector<Match> expressionMatches(const QStringList& bits, const QString& name,
                                     const QString& scope, const Document* doc) {
    std::vector<Match> found;
    for (qsizetype i = 0; i < bits.size(); ++i) {
        if (quoted(bits[i])) {
            if (sameName(bits[i].mid(1, bits[i].size() - 2), name, scope))
                found.push_back({i, i, {}});
            continue;
        }
        if (i % 2 || bits[i].isEmpty() || (i && quoted(bits[i - 1])) ||
            (i && bits[i - 1].trimmed() == QLatin1String(".")))
            continue;
        QString prefix = scope;
        for (qsizetype j = i; ; j += 2) {
            QString part;
            const QString candidate = datapath::joined(prefix, wordName(bits[j], &part));
            if (candidate == name) {
                if (argumentName(bits, j))
                    break;
                found.push_back({i, j, part});
                break;
            }
            if (j + 2 >= bits.size() || bits[j + 1].trimmed() != QLatin1String(".") ||
                (doc && doc->nameTaken(candidate) && !doc->analysis(candidate)) || !isIdentifier(bits[j]) ||
                !isIdentifier(bits[j + 2]))
                break;
            prefix = datapath::joined(prefix, bits[j]);
        }
    }
    return found;
}

bool canWriteDotted(const QString& to, const QString& scope, const Document* doc) {
    QString prefix = scope;
    const auto parts = to.split(QLatin1Char('/'));
    for (qsizetype i = 0; i < parts.size(); ++i) {
        if (!partNameProblem(parts[i]).isEmpty())
            return false;
        prefix = datapath::joined(prefix, parts[i]);
        if (i + 1 < parts.size() && doc && doc->nameTaken(prefix) && !doc->analysis(prefix))
            return false;
    }
    return true;
}

} // namespace

QStringList datasetExpressions(const Dataset& ds) {
    QStringList out;
    for (const auto& [what, text] : derivedTexts(ds, true).texts)
        out << text;
    return out;
}

bool isFunctionSetting(const Setting& setting) {
    static const QSet<QString> names{QStringLiteral("function"), QStringLiteral("fnx"),
                                     QStringLiteral("fny"), QStringLiteral("fnz"),
                                     QStringLiteral("fncolor")};
    return setting.spec().cls == QLatin1String("Str") && names.contains(setting.name());
}

QStringList functionSettingNames(const Setting& setting) {
    QStringList out{QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z"),
                    QStringLiteral("t")};
    const Widget* w = setting.widget();
    if (!w)
        return out;
    if (const Setting* v = w->settings().setting(QStringLiteral("variable")))
        out = QStringList{v->value().toString()};
    if (const Setting* v = w->settings().setting(QStringLiteral("values"));
        v && v->spec().cls == QLatin1String("FloatDict"))
        out += v->value().toMap().keys();
    return out;
}

bool expressionNamesDataset(const QString& expr, const QString& name, const QString& scope,
                            const Document* doc) {
    return !expressionMatches(splitBits(expr), name, scope, doc).empty();
}

QString renameDatasetInExpression(const QString& expr, const QString& fromName,
                                  const QString& toName, const QString& scope,
                                  const Document* doc) {
    QStringList bits = splitBits(expr);
    const QString to = scopedName(toName, scope);
    const bool writable = canWriteDotted(to, scope, doc);
    for (const auto& match : expressionMatches(bits, fromName, scope, doc)) {
        const bool dotted = writable && !quoted(bits[match.first]);
        bits[match.first] = dotted ? QString(to).replace(QLatin1Char('/'), QLatin1Char('.'))
                                   : QLatin1Char('`') + to + QLatin1Char('`');
        // (after a quoted name its part is there already)
        if (!match.part.isEmpty())
            bits[match.first] += QLatin1Char('_') + match.part;
        for (qsizetype k = match.first + 1; k <= match.last; ++k)
            bits[k].clear();
    }
    return bits.join(QString());
}

std::vector<DatasetReference> datasetReferences(const Document& doc, const QString& name) {
    std::vector<DatasetReference> out;
    forEachDatasetSetting(doc, [&](const Setting& s, const Setting& owner) {
        const QVariant v = owner.value();
        if (settingNames(doc, s.spec().cls, v, name, settingScope(s)))
            out.push_back({s.path(), s.name()});
    });
    for (const auto& [other, entry] : doc.datasets()) {
        const Dataset& ds = *entry.dataset;
        const DerivedTexts t = derivedTexts(ds, isPartName(doc, name));
        const QString scope = definitionScope(&ds, other);
        for (size_t i = 0; i < t.texts.size(); ++i)
            if (namesDataset(doc, t.texts[i].second, name, t.whole[i], scope))
                out.push_back({datasetWhere(other), t.texts[i].first});
        if (const auto* f = dynamic_cast<const DatasetFiltered*>(&ds); f && sameName(f->input(), name))
            out.push_back({datasetWhere(other), QStringLiteral("filter input"), false,
                           QStringLiteral("the filter names its outputs after its inputs")});
        if (const auto* p = dynamic_cast<const DatasetPluginOutput*>(&ds);
            pluginNames(p, name))
            out.push_back({datasetWhere(other), QStringLiteral("plugin ") + p->call().plugin, false,
                           QStringLiteral("plugin fields are not changed")});
    }
    for (const auto& [other, part] : doc.parts()) {
        if (!madeBy(doc, other).isEmpty())
            continue; // (its operation refers to it)
        Part copy = part;
        forEachPartText(copy, [&](const char* what, QString& text, TextKind kind, const QStringList& own) {
            if (textNames(doc, text, kind, own, name, datapath::folderOf(other)))
                out.push_back({partKind(part) + QLatin1Char(' ') + other, QLatin1String(what)});
        });
    }
    if (isDefinition(doc, name))
        for (const auto& d : doc.customs(CustomKind::Definition))
            if (definitionName(d.first) != name && definitionNames(d, name))
                out.push_back({QStringLiteral("definition ") + definitionName(d.first),
                               QStringLiteral("expression")});
    const bool part = isPartName(doc, name);
    forEachPartSetting(doc, [&](const Setting& s, const QString& text, bool label) {
        if ((part || s.state().expression) && partSettingNames(doc, s, text, label, name))
            out.push_back({s.path(), s.name()});
    });
    for (const QString& st : doc.preservedStatements())
        if (st.contains(name)) {
            out.push_back({QStringLiteral("Python statements"), QString(), false,
                           QStringLiteral("statements kept as written are not changed")});
            break;
        }
    return out;
}

std::set<QString> referencedDatasets(const Document& doc, const QString& under) {
    // (datasetReferences() for each dataset, walking the document once)
    std::set<QString> used;
    std::vector<QString> names;
    for (const auto& [name, entry] : doc.datasets())
        names.push_back(name);
    auto check = [&](const std::function<bool(const QString&)>& refersTo) {
        for (const QString& n : names)
            if (!used.count(n) && refersTo(n))
                used.insert(n);
    };
    const QString prefix = under + QLatin1Char('/');
    forEachDatasetSetting(doc, [&](const Setting& s, const Setting& owner) {
        if (!under.isEmpty() && !s.path().startsWith(prefix))
            return;
        const QVariant v = owner.value();
        const QString scope = settingScope(s);
        check([&](const QString& n) { return settingNames(doc, s.spec().cls, v, n, scope); });
    });
    forEachPartSetting(doc, [&](const Setting& s, const QString& text, bool label) {
        if (s.state().expression && (under.isEmpty() || s.path().startsWith(prefix)))
            check([&](const QString& n) { return partSettingNames(doc, s, text, label, n); });
    });
    if (!under.isEmpty())
        return used; // (only the widgets' settings)
    for (const auto& [other, entry] : doc.datasets()) {
        const Dataset& ds = *entry.dataset;
        const DerivedTexts t = derivedTexts(ds);
        for (size_t i = 0; i < t.texts.size(); ++i)
            check([&](const QString& n) {
                return namesDataset(doc, t.texts[i].second, n, t.whole[i], definitionScope(&ds, other));
            });
        if (const auto* f = dynamic_cast<const DatasetFiltered*>(&ds))
            used.insert(f->input());
        if (const auto* p = dynamic_cast<const DatasetPluginOutput*>(&ds))
            check([&](const QString& n) { return pluginNames(p, n); });
    }
    for (const auto& [other, part] : doc.parts()) {
        Part copy = part;
        forEachPartText(copy, [&](const char*, QString& text, TextKind kind, const QStringList& own) {
            check([&](const QString& n) { 
                return textNames(doc, text, kind, own, n, datapath::folderOf(other));
            });
        });
    }
    for (const QString& st : doc.preservedStatements())
        check([&](const QString& n) { return st.contains(n); });
    return used;
}

QString datasetRenameCaveat(const Document& doc, const QString& name) {
    auto it = doc.datasets().find(name);
    if (it == doc.datasets().end())
        return {};
    // FilterDatasets() names its outputs prefix + input + suffix
    if (dynamic_cast<const DatasetFiltered*>(it->second.dataset.get()))
        return QStringLiteral("A filtered dataset gets its name from its input again when the "
                              "document is opened.");
    if (it->second.link && !it->second.link->withRenames({{name, name + QLatin1Char('_')}}))
        return QStringLiteral("The file it is linked to gives it its old name again when the "
                              "document is opened.");
    return {};
}

namespace {

// The dataset, part or old definition with path `key`
bool isThing(const Document& doc, const QString& key) {
    return doc.nameTaken(key) || (!key.contains(datapath::kSeparator) && isDefinition(doc, key));
}

// One place in an expression that names a thing: bits first to last
struct NameUse {
    qsizetype first, last;
    QString part, key;
};

// What bits[i] and those after it name, read from folder `prefix`; as
// driver.py::_folder_dataset
std::optional<NameUse> chainUse(const Document& doc, const QStringList& bits, qsizetype i,
                                QString prefix, bool partsOnly) {
    const auto there = [&](const QString& key) {
        return partsOnly ? isPartName(doc, key) : isThing(doc, key);
    };
    const auto next = [&](qsizetype j) {
        return j + 2 < bits.size() && bits[j + 1].trimmed() == QLatin1String(".") &&
               isIdentifier(bits[j]) && isIdentifier(bits[j + 2]);
    };
    for (qsizetype j = i;; j += 2) {
        QString part;
        const QString key = datapath::joined(prefix, wordName(bits[j], &part));
        if (there(key)) {
            // (an operation is the folder of its results too)
            QString ignored;
            const bool through = part.isEmpty() && next(j) && doc.analysis(key) &&
                                 there(datapath::joined(key, wordName(bits[j + 2], &ignored)));
            if (!through) {
                if (argumentName(bits, j))
                    return std::nullopt;
                return NameUse{i, j, part, key};
            }
        }
        if (!next(j))
            return std::nullopt;
        prefix = datapath::joined(prefix, bits[j]);
    }
}

// The part after a quoted name, "_serr" in "`my x`_serr", or empty
QString quotedPart(const QStringList& bits, qsizetype i) {
    const QString after = bits.value(i + 1);
    return after.startsWith(QLatin1Char('_')) && isPart(after.mid(1)) ? after.mid(1) : QString();
}

// Whether bits[i] can begin a name
bool canBeginName(const QStringList& bits, qsizetype i, const QStringList& own) {
    if (quoted(bits[i]))
        return true;
    return !(i % 2) && !bits[i].isEmpty() && !(i && quoted(bits[i - 1])) &&
           !(i && bits[i - 1].trimmed() == QLatin1String(".")) && !own.contains(bits[i]);
}

std::vector<NameUse> namesUsed(const Document& doc, const QStringList& bits, const QString& scope,
                               const QStringList& own) {
    std::vector<NameUse> out;
    for (qsizetype i = 0; i < bits.size(); ++i) {
        if (!canBeginName(bits, i, own))
            continue;
        std::optional<NameUse> use;
        if (quoted(bits[i])) {
            const auto key = datapath::resolve(bits[i].mid(1, bits[i].size() - 2), scope);
            if (key && isThing(doc, *key)) {
                const QString part = quotedPart(bits, i);
                use = NameUse{i, part.isEmpty() ? i : i + 1, part, *key};
            }
        } else {
            use = chainUse(doc, bits, i, scope, false);
        }
        if (use) {
            out.push_back(*use);
            i = use->last;
        }
    }
    return out;
}

// bits `use` as name `to` (as written in its scope); `dotted`: without quotes
void writeName(QStringList& bits, const NameUse& use, const QString& to, bool dotted) {
    bits[use.first] = dotted ? QString(to).replace(datapath::kSeparator, QLatin1Char('.'))
                             : QLatin1Char('`') + to + QLatin1Char('`');
    if (!use.part.isEmpty())
        bits[use.first] += QLatin1Char('_') + use.part;
    for (qsizetype k = use.first + 1; k <= use.last; ++k)
        bits[k].clear();
}

bool isDefinitionOnly(const Document& doc, const QString& key) { return !doc.nameTaken(key); }

// The document as things get other paths, and with them what refers to them
class Renamer {
public:
    Renamer(const Document& doc, std::map<QString, QString> renamed)
        : m_doc(doc), m_renamed(std::move(renamed)) {}

    QString now(const QString& key) const {
        const auto it = m_renamed.find(key);
        return it == m_renamed.end() ? key : it->second;
    }

    // `text` read in folder `from`, for folder `to`
    QString expression(const QString& text, const QString& from, const QString& to,
                       const QStringList& own = {}) const {
        if (text.isEmpty())
            return text;
        QStringList bits = splitBits(text);
        bool changed = false;
        for (const NameUse& use : namesUsed(m_doc, bits, from, own)) {
            const QString target = now(use.key);
            const bool quotes = quoted(bits[use.first]);
            if (target == use.key && from == to)
                continue;
            // (as it is, if it is read so there)
            QString written;
            if (quotes) {
                written = bits[use.first].mid(1, bits[use.first].size() - 2);
            } else {
                QStringList words;
                for (qsizetype k = use.first; k <= use.last; k += 2)
                    words << bits[k];
                if (!use.part.isEmpty())
                    words.last().chop(use.part.size() + 1);
                written = words.join(datapath::kSeparator);
            }
            if (const auto r = datapath::resolve(written, to); r && *r == target)
                continue;
            const QString name = scopedName(target, to);
            const bool dotted = !quotes && canWriteDotted(name, to, &m_doc) &&
                                !own.contains(name.section(datapath::kSeparator, 0, 0));
            writeName(bits, use, name, dotted);
            changed = true;
        }
        return changed ? bits.join(QString()) : text;
    }

    // ... that can be a dataset's name, whatever it is
    QString name(const QString& text, const QString& from, const QString& to, bool* is) const {
        const auto key = datapath::resolve(text, from);
        *is = key && isThing(m_doc, *key);
        if (!*is)
            return text;
        const QString target = now(*key);
        const auto there = datapath::resolve(text, to);
        return there && *there == target ? text : scopedName(target, to);
    }

    QString data(const QString& text, const QString& from, const QString& to,
                 const QStringList& own = {}) const {
        bool is = false;
        const QString as = name(text, from, to, &is);
        return is ? as : expression(text, from, to, own);
    }

    QString label(const QString& text, const QString& from, const QString& to) const {
        return changedLabel(text, [&](const QString& e) { return expression(e, from, to); });
    }

    QString text(const QString& text, TextKind kind, const QString& from, const QString& to,
                 const QStringList& own) const {
        return kind == TextKind::Data    ? data(text, from, to, own)
               : kind == TextKind::Label ? label(text, from, to)
                                         : expression(text, from, to, own);
    }

    // the value of a setting of class `cls`
    QVariant setting(const QString& cls, const QVariant& v, const QString& from,
                     const QString& to) const {
        bool is = false;
        if (cls == QLatin1String("Datasets")) {
            QVariantList items;
            if (!pySequence(v, &items))
                return v;
            for (QVariant& i : items)
                i = name(i.toString(), from, to, &is);
            if (v.metaType() == QMetaType::fromType<PyTuple>())
                return QVariant::fromValue(PyTuple{items});
            return items;
        }
        if (!isString(v))
            return v;
        // Veusz DatasetOrStr and Dataset getData(): the name only
        if (cls == QLatin1String("DatasetOrStr") || cls == QLatin1String("Dataset"))
            return name(v.toString(), from, to, &is);
        return data(v.toString(), from, to);
    }

    // the dataset `ds`, or one with its expressions changed
    std::shared_ptr<const Dataset> dataset(const std::shared_ptr<const Dataset>& ds,
                                           const QString& from, const QString& to);

    // part `name`, whose names are read in folder `from`, for folder `to`
    Part part(const QString& name, const QString& from, const QString& to) const;

    // the changes in all but what is renamed
    void rest(OperationDatasetEntriesSet::Entries& entries, OperationPartsSet::New& parts);

private:
    const Document& m_doc;
    std::map<QString, QString> m_renamed;
    std::map<const void*, std::shared_ptr<const void>> m_shared;
};

std::shared_ptr<const Dataset> Renamer::dataset(const std::shared_ptr<const Dataset>& ds,
                                                const QString& from, const QString& to) {
    bool changed = false;
    // (`whole`: evalDatasetExpression(), else substituteDatasets())
    const auto text = [&](const QString& t, bool whole) {
        const QString n = whole ? data(t, from, to) : expression(t, from, to);
        changed = changed || n != t;
        return n;
    };
    if (const auto* e = dynamic_cast<const DatasetExpression*>(ds.get())) {
        DatasetExpression::Parts p = e->parts();
        for (QString* t : {&p.data, &p.serr, &p.nerr, &p.perr})
            *t = text(*t, false);
        return changed ? std::make_shared<DatasetExpression>(p, e->parametric()) : ds;
    }
    if (const auto* e2 = dynamic_cast<const Dataset2DExpression*>(ds.get())) {
        const QString x = text(e2->expr(), true);
        return changed ? std::make_shared<Dataset2DExpression>(x) : ds;
    }
    if (const auto* xyz = dynamic_cast<const Dataset2DXYZExpression*>(ds.get())) {
        const QString x = text(xyz->exprX(), false), y = text(xyz->exprY(), false),
                      z = text(xyz->exprZ(), false);
        return changed ? std::make_shared<Dataset2DXYZExpression>(x, y, z) : ds;
    }
    if (const auto* xy = dynamic_cast<const Dataset2DXYFunc*>(ds.get())) {
        const QString x = text(xy->expr(), false);
        return changed ? std::make_shared<Dataset2DXYFunc>(xy->xstep(), xy->ystep(), x) : ds;
    }
    // (histograms and filters share their parameters between outputs,
    // which keep sharing the renamed ones)
    const auto sharing = [&](const auto& old) {
        using Params = std::remove_cvref_t<decltype(*old)>;
        auto& p = m_shared[old.get()];
        if (!p) {
            Params n = *old;
            n.expr = text(n.expr, true);
            p = changed ? std::make_shared<const Params>(std::move(n)) : old;
        }
        return std::static_pointer_cast<const Params>(p);
    };
    if (const auto* hb = dynamic_cast<const DatasetHistoBins*>(ds.get())) {
        const auto p = sharing(hb->params());
        return p == hb->params() ? ds : std::make_shared<DatasetHistoBins>(p);
    }
    if (const auto* hv = dynamic_cast<const DatasetHistoValues*>(ds.get())) {
        const auto p = sharing(hv->params());
        return p == hv->params() ? ds : std::make_shared<DatasetHistoValues>(p);
    }
    if (const auto* f = dynamic_cast<const DatasetFiltered*>(ds.get())) {
        const auto p = sharing(f->params());
        return p == f->params() ? ds
                                : std::make_shared<DatasetFiltered>(p, f->input(), f->dataType());
    }
    return ds;
}

Part Renamer::part(const QString& name, const QString& from, const QString& to) const {
    const Part& was = *m_doc.part(name);
    // (a plugin that was not needed yet tells which settings are names)
    if (const auto* a = std::get_if<Analysis>(&was); a && m_doc.isTrusted())
        analysisKind(a->kind, true);
    Part out = was;
    // (what a rule names without a "/" is in each of its folders, and is not
    // one thing: a folder beside it that is not there stands for them)
    const auto* rule = std::get_if<Analysis>(&was);
    const bool each = rule && (rule->isRule() || !rule->rule.isEmpty());
    const QString kEach = QStringLiteral("\x01");
    const QString in = each ? datapath::joined(rule->isRule() ? from : datapath::folderOf(from), kEach)
                            : from;
    const QString now = each ? datapath::joined(rule->isRule() ? to : datapath::folderOf(to), kEach)
                             : to;
    forEachPartText(out, [&](const char*, QString& t, TextKind kind, const QStringList& own) {
        const QString n = text(t, kind, in, now, own);
        if (n != t)
            t = n;
    });
    auto* a = std::get_if<Analysis>(&out);
    if (!a)
        return out;
    const auto kind = analysisKind(a->kind);
    const auto& settings = std::get<Analysis>(was).settings;
    if (kind && kind->inputsRenamed && settings != a->settings)
        kind->inputsRenamed(settings, a->settings);
    const QString use = QStringLiteral("d/");
    // (of a kind that is not here: settings that are what it used)
    if (!kind) {
        const auto one = [&](QVariant& v) {
            const auto key = datapath::resolve(v.toString(), from);
            bool is = false;
            if (key && isString(v) && a->inputs.contains(use + *key))
                v = this->name(v.toString(), from, to, &is);
        };
        for (QVariant& v : a->settings) {
            QVariantList items;
            if (isString(v)) {
                one(v);
            } else if (pySequence(v, &items)) {
                const QVariantList before = items;
                for (QVariant& i : items)
                    one(i);
                if (items != before)
                    v = items;
            }
        }
    }
    QVariantMap inputs;
    for (const auto& [input, digest] : a->inputs.asKeyValueRange())
        inputs[input.startsWith(use) ? use + this->now(input.mid(2)) : input] = digest;
    a->inputs = inputs;
    return out;
}

void Renamer::rest(OperationDatasetEntriesSet::Entries& entries, OperationPartsSet::New& parts) {
    for (const auto& [name, entry] : m_doc.datasets()) {
        if (m_renamed.count(name))
            continue;
        const QString scope = definitionScope(entry.dataset.get(), name);
        if (auto ds = dataset(entry.dataset, scope, scope); ds != entry.dataset) {
            DatasetEntry e = entry;
            e.dataset = std::move(ds);
            entries[name] = e;
        }
    }
    for (const auto& [name, was] : m_doc.parts()) {
        if (m_renamed.count(name) || !madeBy(m_doc, name).isEmpty())
            continue; // (it follows its operation)
        const QString folder = datapath::folderOf(name);
        if (Part now = part(name, folder, folder); !(now == was))
            parts[name] = std::move(now);
    }
}

// The data scopes of the widgets as folders move: before and after
struct WidgetScopes {
    std::map<const Widget*, std::pair<QString, QString>> scopes;
    std::map<QString, QString> settings; // dataScope settings to change
};

WidgetScopes widgetScopes(const Document& doc,
                          const std::vector<std::pair<QString, QString>>& folders) {
    WidgetScopes out;
    if (!doc.root())
        return out;
    // where a folder goes ("" the top level stays)
    const auto moved = [&](const QString& f) {
        for (const auto& [from, to] : folders)
            if (f == from || datapath::isWithin(f, from))
                return datapath::joined(to, f.mid(from.size() + 1));
        return f;
    };
    // top down: each widget's scope before and after (its parent's as
    // changed), and its own value rewritten only if it no longer reads so
    const std::function<void(const Widget&, const QString&, const QString&)> walk =
        [&](const Widget& w, const QString& oldParent, const QString& newParent) {
            QString oldScope = oldParent, newScope = newParent;
            const Setting* s = w.settings().setting(QStringLiteral("dataScope"));
            const QString v = s ? s->value().toString().trimmed() : QString();
            if (!v.isEmpty()) {
                const auto r = oldParent == kNoDataScope ? std::nullopt
                                                         : datapath::resolveFolder(v, oldParent);
                if (!r) {
                    oldScope = newScope = QString(kNoDataScope);
                } else {
                    oldScope = *r;
                    newScope = moved(*r);
                    const auto now = newParent == kNoDataScope
                                         ? std::nullopt
                                         : datapath::resolveFolder(v, newParent);
                    if (!now || *now != newScope) {
                        const bool inside = newParent != kNoDataScope &&
                                            datapath::isWithin(newScope, newParent);
                        out.settings[s->path()] =
                            v.startsWith(datapath::kSeparator) || !inside
                                ? QString(datapath::kSeparator) + newScope
                                : datapath::reference(newScope, newParent);
                    }
                }
            }
            out.scopes[&w] = {oldScope, newScope};
            for (const auto& c : w.children())
                walk(*c, oldScope, newScope);
        };
    walk(*doc.root(), QString(), QString());
    return out;
}

// The settings of the widgets that name what `r` renames
void renameInSettings(const Document& doc, const Renamer& r, const WidgetScopes& scopes,
                      OperationMultiple& op) {
    for (const auto& [path, v] : scopes.settings)
        op.add(OperationSettingSet::value(path, v));
    const auto of = [&](const Setting& s) {
        const auto it = scopes.scopes.find(s.widget());
        return it == scopes.scopes.end() ? std::pair<QString, QString>() : it->second;
    };
    std::map<QString, QVariant> values; // by the path of the setting changed
    forEachDatasetSetting(doc, [&](const Setting& s, const Setting& owner) {
        const auto [from, to] = of(s);
        const QVariant v = owner.value();
        if (values.count(owner.path()))
            return;
        if (const QVariant n = r.setting(s.spec().cls, v, from, to); !pyEqual(n, v))
            values[owner.path()] = n;
    });
    for (const auto& [path, v] : values)
        op.add(OperationSettingSet::value(path, v));
    forEachPartSetting(doc, [&](const Setting& s, const QString& text, bool label) {
        const auto [from, to] = of(s);
        const bool follows = bool(s.state().expression);
        const QString now = label ? r.label(text, from, to)
                                  : r.expression(text, from, to,
                                                 follows ? QStringList{} : functionSettingNames(s));
        if (now != text)
            op.add(follows ? OperationSettingSet::expression(s.path(), now)
                           : OperationSettingSet::value(s.path(), now));
    });
}

// The operations of `doc` whose results are up to date stay so: names alone
// change
void noteInputs(const Document& doc, OperationMultiple& op, const Renamer& r) {
    QStringList fresh;
    for (const auto& [name, part] : doc.parts())
        if (const auto* a = std::get_if<Analysis>(&part);
            a && a->results && (a->manual ? !doc.outOfDate(name) : doc.resultsHold(name)))
            fresh << r.now(name);
    if (!fresh.isEmpty())
        op.add(std::make_unique<OperationInputsNoted>(fresh));
}

// What moves or is copied: things by their paths, and folders
struct Moved {
    std::map<QString, QString> things;
    std::vector<std::pair<QString, QString>> folders; // (those empty are among them)
};

Moved movedThings(const Document& doc, const std::vector<std::pair<QString, QString>>& moves,
                  bool copies) {
    Moved out;
    std::set<QString> targets;
    const auto add = [&](const QString& from, const QString& to) {
        if (!out.things.emplace(from, to).second)
            throw Error(QStringLiteral("'%1' cannot go to two places").arg(from));
        if (!targets.insert(to).second)
            throw Error(QStringLiteral("Two of them would be named '%1'").arg(to));
    };
    for (const auto& [fromName, toName] : moves) {
        // ("run1/": the folder, if a dataset has its name too)
        const bool folderOnly = fromName.trimmed().endsWith(datapath::kSeparator);
        const QString from = datapath::canonical(fromName);
        QString to = toName.trimmed();
        while (to.size() > 1 && to.endsWith(datapath::kSeparator))
            to.chop(1);
        const bool top = to.isEmpty() || to == QString(datapath::kSeparator);
        const bool thing = !folderOnly && doc.nameTaken(from);
        const bool folder = !from.isEmpty() && isDataFolder(doc, from) &&
                            (!thing || doc.analysis(from));
        if (from.isEmpty())
            throw Error(QStringLiteral("The top level cannot be renamed"));
        if (!thing && !folder)
            throw Error((folderOnly ? QStringLiteral("No folder '%1'")
                                    : QStringLiteral("There is no '%1' in the data"))
                            .arg(from));
        if (const QString why = top && !thing ? QString() : datapath::nameProblem(to); !why.isEmpty())
            throw Error((folder && !thing ? QStringLiteral("'%1' is not a valid folder: %2")
                                          : QStringLiteral("'%1' is not a valid name: %2"))
                            .arg(toName, why));
        to = top ? QString() : datapath::canonical(to);
        if (from == to)
            continue;
        if (thing) {
            if (const QString op = madeBy(doc, from); !op.isEmpty())
                throw Error(QStringLiteral("'%1' is made by operation '%2', and named by it")
                                .arg(from, op));
            if (const Analysis* a = doc.analysis(from); a && !a->rule.isEmpty() && !copies)
                throw Error(QStringLiteral("'%1' is made by rule '%2', and named by it")
                                .arg(from, a->rule));
            add(from, to);
        }
        if (!folder)
            continue;
        if (datapath::isWithin(to, from) && !to.isEmpty())
            throw Error(QStringLiteral("Folder '%1' cannot be moved into itself").arg(from));
        out.folders.emplace_back(from, to);
        for (const QString& name : doc.dataTree().order)
            if (datapath::isWithin(name, from) && doc.nameTaken(name))
                if (const QString now = datapath::joined(to, name.mid(from.size() + 1));
                    !out.things.count(name) || out.things[name] != now)
                    add(name, now);
    }
    for (const auto& [from, to] : out.things) {
        const Part* p = doc.part(from);
        if (const QString why = p ? partNameProblem(to) : datapath::nameProblem(to); !why.isEmpty())
            throw Error(QStringLiteral("'%1' cannot be used as a name: %2").arg(to, why));
        if (!copies && out.things.count(to))
            ;
        else if (const Part* there = doc.part(to))
            throw Error(QStringLiteral("There is a %1 named '%2' already").arg(partKind(*there), to));
        else if (!doc.datasetKey(to).isEmpty())
            throw Error(QStringLiteral("A dataset '%1' already exists").arg(to));
        else if (isDefinition(doc, to))
            throw Error(QStringLiteral("The name '%1' is used already").arg(to));
        // (only the results of an operation are in it)
        const QString op = madeBy(doc, from);
        for (QString f = datapath::folderOf(to); !f.isEmpty(); f = datapath::folderOf(f)) {
            const auto own = out.things.find(op);
            if (!op.isEmpty() && own != out.things.end() && own->second == f)
                continue;
            if (doc.analysis(f) && (copies || !out.things.count(f)))
                throw Error(QStringLiteral("'%1' is an operation: only its results are in it").arg(f));
        }
    }
    return out;
}

// The tree as things and folders move
void moveInTree(const Moved& moved, bool copies, DataTreeState& tree) {
    const auto now = [&](const QString& name) -> QString {
        const auto it = moved.things.find(name);
        if (it != moved.things.end())
            return it->second;
        if (name.endsWith(datapath::kSeparator))
            for (const auto& [from, to] : moved.folders) {
                if (name == from + datapath::kSeparator)
                    return to.isEmpty() ? to : to + datapath::kSeparator;
                if (datapath::isWithin(name, from))
                    return datapath::joined(to, name.mid(from.size() + 1));
            }
        return name;
    };
    QStringList order, later;
    QMap<QString, DataAttributes> attributes = copies ? tree.attributes
                                                      : QMap<QString, DataAttributes>();
    // (put at the end as they were made just now, in no order)
    QSet<QString> made;
    for (const auto& [from, to] : moved.things)
        made.insert(to);
    for (const QString& name : std::as_const(tree.order)) {
        const QString to = now(name);
        if ((copies || to == name) && !(made.contains(name) && !moved.things.count(name)))
            order << name;
        if (to == name || to.isEmpty() || to == QString(datapath::kSeparator))
            continue;
        // (in its place, unless it comes to another folder)
        const bool renamed = std::any_of(
            moved.folders.begin(), moved.folders.end(), [&](const auto& f) {
                return (name == f.first || datapath::isWithin(name, f.first)) &&
                       datapath::folderOf(f.first) == datapath::folderOf(f.second);
            });
        if (!copies && (renamed || datapath::folderOf(name) == datapath::folderOf(to)))
            order << to;
        else
            later << to;
    }
    // (their rows named by the same place)
    for (const auto& [name, a] : tree.attributes.asKeyValueRange()) {
        const QString to = now(name);
        if (copies && to == name)
            continue;
        DataAttributes n = a;
        if (const auto axis = datapath::resolve(a.rows, datapath::folderOf(name));
            axis && !a.rows.isEmpty()) {
            QString there = now(*axis);
            if (there == *axis)
                for (const auto& [from, folder] : moved.folders)
                    if (datapath::isWithin(*axis, from))
                        there = datapath::joined(folder, axis->mid(from.size() + 1));
            const QString scope = datapath::folderOf(to);
            if (const auto r = datapath::resolve(a.rows, scope); !r || *r != there)
                n.rows = datapath::reference(there, scope);
        }
        attributes[to] = n;
    }
    tree.order = order + later;
    tree.attributes = std::move(attributes);
}

// The tags of the results of operations that move: they are made anew
void tagOutputs(const Document& doc, const Moved& moved, OperationMultiple& op) {
    std::map<QString, QStringList> tagged;
    for (const auto& [from, to] : moved.things)
        if (!madeBy(doc, from).isEmpty())
            if (const auto it = doc.datasets().find(from); it != doc.datasets().end())
                for (const QString& tag : it->second.tags)
                    tagged[tag] << to;
    for (const auto& [tag, names] : tagged)
        op.add(std::make_unique<OperationDataTag>(tag, names));
}

QString told(const char* command, const std::vector<std::pair<QString, QString>>& moves) {
    if (moves.size() == 1)
        return QStringLiteral("%1(%2, %3)")
            .arg(QLatin1String(command), pyReprString(moves.front().first),
                 pyReprString(moves.front().second));
    QStringList items;
    for (const auto& [from, to] : moves)
        items << pyReprString(from) + QStringLiteral(": ") + pyReprString(to);
    return QStringLiteral("%1({%2})").arg(QLatin1String(command), items.join(QStringLiteral(", ")));
}

std::unique_ptr<OperationMultiple>
moveData(const Document& doc, const std::vector<std::pair<QString, QString>>& moves,
         const QString& descr, bool references) {
    auto op = std::make_unique<OperationMultiple>(descr);
    const Moved moved = movedThings(doc, moves, false);
    if (moved.things.empty() && moved.folders.empty())
        return op;
    Renamer r(doc, moved.things);
    OperationDatasetEntriesSet::Entries entries;
    OperationPartsSet::New parts;
    if (references)
        r.rest(entries, parts);
    // Veusz OperationDatasetRename: the linked file remembers the renames; what
    // was read from the same file shares it
    std::map<const LinkedFile*, std::map<QString, QString>> linked;
    std::map<const LinkedFile*, std::shared_ptr<const LinkedFile>> links;
    const auto linkOf = [&](const QString& name) -> std::shared_ptr<const LinkedFile> {
        if (const Variable* v = doc.variable(name))
            return v->link;
        const auto it = doc.datasets().find(name);
        return it == doc.datasets().end() ? nullptr : it->second.link;
    };
    for (const auto& [from, to] : moved.things)
        if (const auto link = linkOf(from))
            linked[link.get()][from] = to;
    for (const auto& [from, to] : moved.things)
        if (const auto link = linkOf(from); link && !links.count(link.get()))
            if (auto now = link->withRenames(linked[link.get()]))
                links[link.get()] = std::move(now);
    const auto relink = [&](std::shared_ptr<const LinkedFile>& link) {
        const auto it = links.find(link.get());
        if (it == links.end())
            return false;
        link = it->second;
        return true;
    };
    if (!links.empty()) {
        for (const auto& [name, entry] : doc.datasets()) {
            const auto it = entries.find(name);
            DatasetEntry e = it == entries.end() ? entry : *it->second;
            if (!moved.things.count(name) && relink(e.link))
                entries[name] = e;
        }
        for (const auto& [name, part] : doc.parts())
            if (const auto* v = std::get_if<Variable>(&part); v && !moved.things.count(name)) {
                Variable now = *v;
                if (relink(now.link))
                    parts[name] = now;
            }
    }
    OperationPartsSet::New before; // (their names are those of datasets then)
    for (const auto& [from, to] : moved.things) {
        if (!madeBy(doc, from).isEmpty())
            continue;
        const auto it = doc.datasets().find(from);
        if (it == doc.datasets().end()) {
            Part now = references ? r.part(from, datapath::folderOf(from), datapath::folderOf(to)) : *doc.part(from);
            if (auto* v = std::get_if<Variable>(&now))
                relink(v->link);
            parts[to] = std::move(now);
            parts.try_emplace(from, std::nullopt);
            continue;
        }
        DatasetEntry e = it->second;
        if (references) {
            e.dataset = r.dataset(e.dataset, definitionScope(e.dataset.get(), from),
                                  definitionScope(e.dataset.get(), to));
        }
        relink(e.link);
        entries[to] = std::move(e);
        entries.try_emplace(from, std::nullopt);
        if (doc.part(to))
            before[to] = std::nullopt;
    }
    for (const auto& [name, part] : before)
        if (const auto it = parts.find(name); it != parts.end() && !it->second)
            parts.erase(it);
    if (!before.empty())
        op->add(std::make_unique<OperationPartsSet>(std::move(before), descr));
    if (!entries.empty())
        op->add(std::make_unique<OperationDatasetEntriesSet>(std::move(entries), descr));
    if (!parts.empty())
        op->add(std::make_unique<OperationPartsSet>(std::move(parts), descr));
    tagOutputs(doc, moved, *op);
    if (references)
        renameInSettings(doc, r, widgetScopes(doc, moved.folders), *op);
    op->add(std::make_unique<OperationDataTreeSet>(
        descr, [moved](const Document&, DataTreeState& tree) { moveInTree(moved, false, tree); }));
    if (references)
        noteInputs(doc, *op, r);
    op->tellAs({told("MoveData", moves)});
    return op;
}

} // namespace

std::unique_ptr<Operation> moveDataOperation(const Document& doc,
                                             const std::vector<std::pair<QString, QString>>& moves,
                                             const QString& descr, bool references) {
    return moveData(doc, moves, descr.isEmpty() ? QStringLiteral("move data") : descr, references);
}

std::vector<std::pair<QString, QString>> movesInto(const Document& doc, const QStringList& paths,
                                                   const QString& folder) {
    const QString to = datapath::canonical(folder);
    if (const QString why = to.isEmpty() ? QString() : datapath::nameProblem(folder); !why.isEmpty())
        throw Error(QStringLiteral("'%1' is not a valid folder: %2").arg(folder, why));
    std::vector<std::pair<QString, QString>> out;
    for (const QString& path : paths) {
        const QString key = datapath::canonical(path);
        if (!dataPathTaken(doc, key))
            throw Error(QStringLiteral("There is no '%1' in the data").arg(path));
        // (one in a folder that moves too goes with it)
        const bool within = std::any_of(paths.begin(), paths.end(), [&](const QString& p) {
            return datapath::isWithin(key, datapath::canonical(p)) &&
                   isDataFolder(doc, datapath::canonical(p)) && !datapath::canonical(p).isEmpty();
        });
        const QString now = datapath::joined(to, datapath::leafOf(key));
        if (!within && now != key)
            out.emplace_back(path.trimmed().endsWith(datapath::kSeparator)
                                 ? key + datapath::kSeparator
                                 : key,
                             now);
    }
    return out;
}

std::unique_ptr<Operation> copyDataOperation(const Document& doc, const QString& fromName,
                                             const QString& toName) {
    const QString descr = QStringLiteral("copy data");
    const std::vector<std::pair<QString, QString>> moves{{fromName, toName}};
    if (datapath::canonical(toName).isEmpty())
        throw Error(QStringLiteral("A copy needs a name"));
    const Moved moved = movedThings(doc, moves, true);
    if (moved.things.empty() && moved.folders.empty())
        throw Error(QStringLiteral("The copy of '%1' needs another name").arg(fromName));
    for (const auto& [from, to] : moved.folders)
        if (dataPathTaken(doc, to))
            throw Error(QStringLiteral("The name '%1' is used already").arg(to));
    Renamer r(doc, moved.things);
    // A copy of all that was read from a file is read from it too; of a part of
    // it, only the values are copied
    std::map<const LinkedFile*, std::shared_ptr<const LinkedFile>> links;
    const auto linked = [&](const std::shared_ptr<const LinkedFile>& link)
        -> std::shared_ptr<const LinkedFile> {
        if (!link)
            return nullptr;
        if (const auto it = links.find(link.get()); it != links.end())
            return it->second;
        std::map<QString, QString> names;
        bool all = true;
        for (const auto& [name, entry] : doc.datasets())
            if (entry.link == link) {
                const auto it = moved.things.find(name);
                all = all && it != moved.things.end();
                if (it != moved.things.end())
                    names.insert(*it);
            }
        for (const auto& [name, part] : doc.parts())
            if (const auto* v = std::get_if<Variable>(&part); v && v->link == link) {
                const auto it = moved.things.find(name);
                all = all && it != moved.things.end();
                if (it != moved.things.end())
                    names.insert(*it);
            }
        return links[link.get()] = all ? link->withRenames(names) : nullptr;
    };
    OperationDatasetEntriesSet::Entries entries;
    OperationPartsSet::New parts;
    for (const auto& [from, to] : moved.things) {
        if (!madeBy(doc, from).isEmpty())
            continue;
        const auto it = doc.datasets().find(from);
        if (it == doc.datasets().end()) {
            Part now = r.part(from, datapath::folderOf(from), datapath::folderOf(to));
            if (auto* v = std::get_if<Variable>(&now))
                v->link = linked(v->link);
            // (copied alone, one that a rule made is not the rule's)
            if (auto* a = std::get_if<Analysis>(&now);
                a && !a->rule.isEmpty() && from == datapath::canonical(fromName))
                a->rule.clear();
            parts[to] = std::move(now);
            continue;
        }
        DatasetEntry e = it->second;
        e.link = linked(e.link);
        // (what a command of Veusz makes with others: its values)
        if (dynamic_cast<const DatasetPluginOutput*>(e.dataset.get()) ||
            dynamic_cast<const DatasetFiltered*>(e.dataset.get()))
            e.dataset = doc.evaluated(from);
        else
            e.dataset = r.dataset(e.dataset, definitionScope(e.dataset.get(), from),
                                  definitionScope(e.dataset.get(), to));
        entries[to] = std::move(e);
    }
    auto op = std::make_unique<OperationMultiple>(descr);
    if (!entries.empty())
        op->add(std::make_unique<OperationDatasetEntriesSet>(std::move(entries), descr));
    if (!parts.empty())
        op->add(std::make_unique<OperationPartsSet>(std::move(parts), descr));
    tagOutputs(doc, moved, *op);
    op->add(std::make_unique<OperationDataTreeSet>(
        descr, [moved](const Document&, DataTreeState& tree) { moveInTree(moved, true, tree); }));
    QStringList fresh;
    for (const auto& [from, to] : moved.things)
        if (const Analysis* a = doc.analysis(from);
            a && a->results && (a->manual ? !doc.outOfDate(from) : doc.resultsHold(from)))
            fresh << to;
    if (!fresh.isEmpty())
        op->add(std::make_unique<OperationInputsNoted>(fresh));
    op->tellAs({told("CopyData", moves)});
    return op;
}

QString expressionMoved(const Document& doc, const QString& expr, const QString& from,
                        const QString& to, const std::map<QString, QString>& renamed,
                        const QStringList& own) {
    return Renamer(doc, renamed).expression(expr, from, to, own);
}

QString dataMoved(const Document& doc, const QString& text, const QString& from, const QString& to) {
    return Renamer(doc, {}).data(text, from, to);
}

QString expressionQualified(const Document& doc, const QString& expr, const QString& scope,
                            const QStringList& own, bool partsOnly) {
    if (scope.isEmpty() || scope == kNoDataScope || expr.isEmpty())
        return expr;
    QStringList bits = splitBits(expr);
    const std::vector<NameUse> local = namesUsed(doc, bits, scope, own);
    std::vector<NameUse> found;
    for (qsizetype i = 0; i < bits.size(); ++i) {
        const auto in = std::find_if(local.begin(), local.end(),
                                     [&](const NameUse& u) { return u.first == i; });
        if (in != local.end()) {
            i = in->last;
            continue;
        }
        if (!canBeginName(bits, i, own))
            continue;
        std::optional<NameUse> use;
        QString folder = scope;
        do {
            folder = datapath::folderOf(folder);
            if (quoted(bits[i])) {
                // ("../x" and "/x" say where it is)
                const QString name = bits[i].mid(1, bits[i].size() - 2);
                const auto key = datapath::resolve(name, folder);
                if (!name.trimmed().startsWith(QLatin1Char('/')) &&
                    !name.trimmed().startsWith(QLatin1Char('.')) && key &&
                    (partsOnly ? isPartName(doc, *key) : isThing(doc, *key))) {
                    const QString part = quotedPart(bits, i);
                    use = NameUse{i, part.isEmpty() ? i : i + 1, part, *key};
                }
            } else {
                use = chainUse(doc, bits, i, folder, partsOnly);
            }
        } while (!use && !folder.isEmpty());
        if (use && !isDefinitionOnly(doc, use->key)) {
            found.push_back(*use);
            i = use->last;
        }
    }
    for (const NameUse& use : found) {
        const QString name = scopedName(use.key, scope);
        writeName(bits, use, name, !quoted(bits[use.first]) && canWriteDotted(name, scope, &doc) &&
                                       !own.contains(name.section(datapath::kSeparator, 0, 0)));
    }
    return found.empty() ? expr : bits.join(QString());
}

QString dataQualified(const Document& doc, const QString& text, const QString& scope) {
    if (scope.isEmpty() || scope == kNoDataScope || text.trimmed().isEmpty())
        return text;
    if (const auto key = datapath::resolve(text, scope); key && isThing(doc, *key))
        return text;
    const QString name = text.trimmed();
    if (!name.startsWith(QLatin1Char('/')) && !name.startsWith(QLatin1Char('.')))
        for (QString folder = scope; !folder.isEmpty();) {
            folder = datapath::folderOf(folder);
            if (const auto key = datapath::resolve(text, folder); key && doc.nameTaken(*key))
                return scopedName(*key, scope);
        }
    return expressionQualified(doc, text, scope);
}

QString labelQualified(const Document& doc, const QString& text, const QString& scope) {
    if (scope.isEmpty() || !text.contains(QLatin1String("%{{")))
        return text;
    return changedLabel(text, [&](const QString& e) {
        return expressionQualified(doc, e, scope, {}, true);
    });
}

void qualifyPart(const Document& doc, Part& part, const QString& scope) {
    if (!scope.isEmpty())
        forEachPartText(part, [&](const char*, QString& text, TextKind kind, const QStringList& own) {
            const QString now = kind == TextKind::Data    ? dataQualified(doc, text, scope)
                                : kind == TextKind::Label ? labelQualified(doc, text, scope)
                                                          : expressionQualified(doc, text, scope, own);
            if (now != text)
                text = now;
        });
}

std::vector<SettingInputs>
settingInputs(const Document& doc, const Widget& under,
              const std::function<QString(const Widget&)>& scopeOf) {
    std::vector<SettingInputs> out;
    const QString prefix = under.isRoot() ? QStringLiteral("/") : under.path() + QLatin1Char('/');
    const auto in = [&](const Setting& s) {
        return s.widget() && s.path().startsWith(prefix) &&
               !s.path().startsWith(QLatin1String("/StyleSheet/"));
    };
    const auto scoped = [&](const Setting& s) {
        return scopeOf ? scopeOf(*s.widget()) : effectiveDataScope(*s.widget());
    };
    const auto expression = [&](SettingInputs& to, const QString& expr, const QString& scope,
                                const QStringList& own) {
        for (const NameUse& use : namesUsed(doc, splitBits(expr), scope, own))
            if (!to.names.contains(use.key))
                to.names << use.key;
    };
    forEachDatasetSetting(doc, [&](const Setting& s, const Setting& owner) {
        if (!in(s))
            return;
        const QVariant v = owner.value();
        QStringList texts;
        if (s.spec().cls == QLatin1String("Datasets")) {
            QVariantList items;
            pySequence(v, &items);
            for (const QVariant& i : items)
                texts << i.toString();
        } else if (isString(v)) {
            texts << v.toString();
        }
        texts.removeAll(QString());
        if (texts.isEmpty())
            return;
        SettingInputs one{s.path(), texts.join(QStringLiteral(", ")), {}};
        const QString scope = scoped(s);
        if (scope != kNoDataScope)
            for (const QString& t : std::as_const(texts)) {
                const auto key = datapath::resolve(t, scope);
                if (key && doc.nameTaken(*key))
                    one.names << *key;
                else if (s.spec().cls == QLatin1String("DatasetExtended"))
                    expression(one, t, scope, {});
            }
        out.push_back(std::move(one));
    });
    forEachPartSetting(doc, [&](const Setting& s, const QString& text, bool label) {
        if (!in(s))
            return;
        // (a label may be the name of a dataset too: found above)
        const auto had = std::find_if(out.begin(), out.end(), [&](const SettingInputs& o) {
            return o.setting == s.path();
        });
        SettingInputs one{s.path(), text, {}};
        if (had != out.end()) {
            one.names = had->names;
            out.erase(had);
        }
        const QString scope = scoped(s);
        if (scope != kNoDataScope) {
            if (label)
                changedLabel(text, [&](const QString& expr) {
                    expression(one, expr, scope, {});
                    return expr;
                });
            else
                expression(one, text, scope,
                           s.state().expression ? QStringList() : functionSettingNames(s));
        }
        out.push_back(std::move(one));
    });
    return out;
}

QStringList expressionInputs(const Document& doc, const QString& expr, const QStringList& own,
                             const QString& scope) {
    QStringList out;
    for (const NameUse& use : namesUsed(doc, splitBits(expr), scope, own))
        if (!out.contains(use.key))
            out << use.key;
    out.sort();
    return out;
}

QStringList partInputs(const Document& doc, const QString& name) {
    QStringList out;
    const QString scope = doc.part(name) ? datapath::folderOf(datapath::canonical(name)) : QString();
    const auto add = [&](const QString& expr, const QStringList& own = {}) {
        for (const QString& n : expressionInputs(doc, expr, own, scope))
            if (!out.contains(n))
                out << n;
        return expr;
    };
    if (const Part* part = doc.part(name)) {
        Part copy = *part;
        forEachPartText(copy, [&](const char*, QString& text, TextKind kind, const QStringList& own) {
            if (kind == TextKind::Label)
                changedLabel(text, [&](const QString& expr) { return add(expr); });
            else if (const QString key = doc.datasetKey(datapath::resolve(text, scope).value_or(QString()));
                     kind == TextKind::Data && !key.isEmpty())
                out += out.contains(key) ? QStringList{} : QStringList{key};
            else
                add(text, own);
        });
        // (of a plugin that is not there: what its results were made from)
        if (const auto* a = std::get_if<Analysis>(part); a && !analysisKind(a->kind))
            for (const QString& use : a->inputs.keys())
                if (const QString used = use.mid(2);
                    use.startsWith(QLatin1String("d/")) && doc.nameTaken(used) && !out.contains(used))
                    out << used;
    } else {
        for (const auto& d : doc.customs(CustomKind::Definition))
            if (definitionName(d.first) == name)
                add(d.second.toString(), definitionArguments(d.first));
    }
    out.sort();
    return out;
}

QStringList definitionUsers(const Document& doc, const QString& name) {
    QStringList out;
    for (const auto& d : doc.customs(CustomKind::Definition))
        if (definitionName(d.first) != name && definitionNames(d, name))
            out << definitionName(d.first);
    return out;
}

std::unique_ptr<Operation> registerFunctionOperation(const Document& doc, const QString& path,
                                                     QString* name) {
    const Setting* s = doc.resolveSetting(nullptr, path);
    if (!s || !isFunctionSetting(*s) || !s->widget())
        throw Error(QStringLiteral("'%1' is not a function plotted").arg(path));
    const QString expr = s->value().toString();
    const SettingsGroup& w = s->widget()->settings();
    const auto text = [&](const char* setting, const char* def) {
        const Setting* v = w.setting(QLatin1String(setting));
        return v ? v->value().toString() : QString::fromLatin1(def);
    };
    Function f;
    f.exprs = {expr};
    const QString type = s->widget()->typeName();
    if (type == QLatin1String("implicit")) {
        f.over = {QStringLiteral("x"), QStringLiteral("y")};
        f.implicit = true;
    } else if (type == QLatin1String("function3d")) {
        const QString mode = text("mode", "x,y,z=fns(t)");
        f.over = mode.section(QLatin1Char('('), 1).section(QLatin1Char(')'), 0, 0)
                     .split(QLatin1Char(','));
    } else {
        f.over = {text("variable", type == QLatin1String("nonorthfunc") ? "a" : "x")};
        if (f.over.first() == QLatin1String("t")) {
            // "cos(t), sin(t)": the commas outside brackets
            f.exprs.clear();
            int depth = 0;
            qsizetype from = 0;
            for (qsizetype i = 0; i <= expr.size(); ++i) {
                const QChar c = i < expr.size() ? expr[i] : QLatin1Char(',');
                depth += QStringLiteral("([{").contains(c) ? 1 : QStringLiteral(")]}").contains(c) ? -1 : 0;
                if (c == QLatin1Char(',') && (depth == 0 || i == expr.size())) {
                    f.exprs << expr.mid(from, i - from).trimmed();
                    from = i + 1;
                }
            }
        }
    }
    if (type == QLatin1String("fit"))
        if (const Setting* v = w.setting(QStringLiteral("values")))
            for (const auto& [n, value] : v->value().toMap().asKeyValueRange())
                f.params[n] = pyRepr(value);
    for (const QString& n : unknownNames(doc, f, {}))
        f.params[n] = QStringLiteral("1");
    checkFunction(f);
    *name = uniquePartName(doc, QStringLiteral("f"));
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("register function"));
    op->add(OperationPartsSet::one(*name, f));
    op->add(OperationSettingSet::value(s->path(), *name));
    return op;
}

QVariant qualifiedSetting(const Document& doc, const Setting& s, const QVariant& v) {
    const QString scope = settingScope(s);
    if (scope.isEmpty() || scope == kNoDataScope)
        return v;
    const QString& cls = s.spec().cls;
    if (cls == QLatin1String("Datasets")) {
        QVariantList items;
        if (!pySequence(v, &items))
            return v;
        const QVariantList was = items;
        for (QVariant& i : items)
            i = dataQualified(doc, i.toString(), scope);
        if (items == was)
            return v;
        return v.metaType() == QMetaType::fromType<PyTuple>() ? QVariant::fromValue(PyTuple{items})
                                                              : QVariant(items);
    }
    if (!isString(v))
        return v;
    const QString text = v.toString();
    if (isDatasetSetting(cls))
        return dataQualified(doc, text, scope);
    if (isFunctionSetting(s))
        return expressionQualified(doc, text, scope, functionSettingNames(s), true);
    return labelQualified(doc, text, scope);
}

QString expressionReference(const QString& name, const QString& scope) {
    const QString ref =
        scope == kNoDataScope ? datapath::kSeparator + name : scopedName(name, scope);
    return partReference(ref);
}

void writeNamesInFolders(Document& doc) {
    Renamer r(doc, {});
    OperationDatasetEntriesSet::Entries entries;
    OperationPartsSet::New parts;
    for (const auto& [name, entry] : doc.datasets())
        if (auto ds = r.dataset(entry.dataset, {}, definitionScope(entry.dataset.get(), name));
            ds != entry.dataset) {
            DatasetEntry e = entry;
            e.dataset = std::move(ds);
            entries[name] = e;
        }
    for (const auto& [name, was] : doc.parts())
        if (madeBy(doc, name).isEmpty())
            // (what an operation makes is made anew)
            if (Part now = r.part(name, {}, datapath::folderOf(name));
                !(now == was) || std::holds_alternative<Analysis>(was))
                parts[name] = std::move(now);
    doc.setNamesAtTop(false);
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("names"));
    if (!entries.empty())
        op->add(std::make_unique<OperationDatasetEntriesSet>(std::move(entries), QString()));
    if (!parts.empty())
        op->add(std::make_unique<OperationPartsSet>(std::move(parts)));
    forEachPartSetting(doc, [&](const Setting& s, const QString& text, bool) {
        const bool follows = bool(s.state().expression);
        const QString now = follows ? expressionQualified(doc, text, settingScope(s))
                                    : qualifiedSetting(doc, s, text).toString();
        if (now != text)
            op->add(follows ? OperationSettingSet::expression(s.path(), now)
                            : OperationSettingSet::value(s.path(), now));
    });
    if (!op->isEmpty())
        doc.applyOperation(std::move(op));
}

std::unique_ptr<Operation> datasetRenameOperation(const Document& doc, const QString& fromName,
                                                  const QString& toName, bool references) {
    // Veusz validateDatasetName(), and (Feusz) the names of folders
    if (const QString why = datapath::nameProblem(toName); !why.isEmpty())
        throw Error(QStringLiteral("'%1' is not a valid dataset name: %2").arg(toName, why));
    const QString from = doc.datasetKey(fromName), to = datapath::canonical(toName);
    if (from.isEmpty())
        throw Error(QStringLiteral("No dataset '%1'").arg(fromName));
    if (from == to)
        throw Error(QStringLiteral("A dataset '%1' already exists").arg(to));
    auto op = moveData(doc, {{from, to}}, QStringLiteral("rename dataset"), references);
    op->tellAs({QStringLiteral("RenameDataset(%1, %2%3)")
                    .arg(pyReprString(from), pyReprString(to),
                         references ? QString() : QStringLiteral(", references=False"))});
    return op;
}

std::unique_ptr<Operation> partRenameOperation(const Document& doc, const QString& fromName,
                                               const QString& toName, bool references) {
    const Part* part = doc.part(fromName);
    if (!part && !isDefinition(doc, fromName))
        throw Error(QStringLiteral("There is no variable or function '%1'").arg(fromName));
    if (const QString why = partNameProblem(toName); !why.isEmpty())
        throw Error(QStringLiteral("'%1' cannot be used as a name: %2").arg(toName, why));
    const QString from = datapath::canonical(fromName), to = datapath::canonical(toName);
    if (doc.nameTaken(to) || isDefinition(doc, to))
        throw Error(QStringLiteral("The name '%1' is used already").arg(to));
    const QString command =
        QStringLiteral("RenamePart(%1, %2)").arg(pyReprString(from), pyReprString(to));
    if (part) {
        auto op = moveData(doc, {{from, to}}, QStringLiteral("rename ") + partKind(*part), references);
        op->tellAs({command});
        return op;
    }
    // an old definition
    if (to.contains(datapath::kSeparator))
        throw Error(QStringLiteral("A custom definition cannot be in a folder"));
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("rename definition"));
    CustomList list = doc.customs(CustomKind::Definition);
    for (auto& d : list) {
        if (references && definitionNames(d, from))
            d.second = renameDatasetInExpression(d.second.toString(), from, to);
        if (definitionName(d.first) == from)
            d.first = to + d.first.mid(d.first.indexOf(from) + from.size());
    }
    op->add(std::make_unique<OperationCustomsSet>(CustomKind::Definition, std::move(list)));
    if (!references)
        return op;
    Renamer r(doc, {{from, to}});
    OperationDatasetEntriesSet::Entries entries;
    OperationPartsSet::New parts;
    r.rest(entries, parts);
    if (!entries.empty())
        op->add(std::make_unique<OperationDatasetEntriesSet>(std::move(entries), QString()));
    if (!parts.empty())
        op->add(std::make_unique<OperationPartsSet>(std::move(parts)));
    renameInSettings(doc, r, widgetScopes(doc, {}), *op);
    noteInputs(doc, *op, r);
    op->tellAs({command});
    return op;
}

void renamePart(Document& doc, const QString& from, const QString& to) {
    doc.applyOperation(partRenameOperation(doc, from, to, true));
}

} // namespace feusz
