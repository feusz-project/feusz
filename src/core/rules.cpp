// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/rules.h"

#include "core/datapath.h"
#include "core/dataset.h"
#include "core/datasetrename.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/error.h"
#include "core/operations.h"
#include "core/pyrepr.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace feusz {

namespace {

// Whether operation `name` was made by a rule
bool isMadeByRule(const Document& doc, const QString& name) {
    const Analysis* a = doc.analysis(name);
    return a && !a->rule.isEmpty();
}

QString patternText(const QStringList& patterns) { return patterns.join(QStringLiteral(", ")); }

} // namespace

QStringList folderPatterns(const QString& typed) {
    QStringList out;
    for (const QString& p : typed.split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (const QString t = p.trimmed(); !t.isEmpty() && !out.contains(t))
            out << t;
    return out;
}

QString patternProblem(const QStringList& patterns) {
    if (patterns.isEmpty())
        return QStringLiteral("it names no folders");
    for (const QString& p : patterns)
        if (p.contains(QLatin1Char('`')) || p.startsWith(datapath::kSeparator) ||
            datapath::canonical(p) != p)
            return QStringLiteral("'%1' names no folders beside it").arg(p);
    return {};
}

QStringList matchingFolders(const Document& doc, const QString& base, const QStringList& patterns) {
    std::vector<QRegularExpression> wanted;
    for (const QString& p : patterns) {
        QString re;
        for (const QChar c : p)
            re += c == QLatin1Char('*')   ? QStringLiteral("[^/]*")
                  : c == QLatin1Char('?') ? QStringLiteral("[^/]")
                                          : QRegularExpression::escape(QString(c));
        wanted.emplace_back(QRegularExpression::anchoredPattern(re));
    }
    QStringList out;
    QSet<QString> seen;
    const qsizetype at = base.isEmpty() ? 0 : base.size() + 1;
    for (const QString& name : doc.dataTree().order) {
        if (name.size() <= at || !datapath::isWithin(name, base))
            continue;
        if (isMadeByRule(doc, name) || isMadeByRule(doc, madeBy(doc, name)))
            continue;
        for (qsizetype end = name.indexOf(datapath::kSeparator, at); end >= 0;
             end = name.indexOf(datapath::kSeparator, end + 1)) {
            const QString folder = name.left(end);
            if (doc.analysis(folder))
                break;
            if (seen.contains(folder))
                continue;
            seen.insert(folder);
            if (std::any_of(wanted.begin(), wanted.end(), [&](const QRegularExpression& re) {
                    return re.match(folder.mid(at)).hasMatch();
                }))
                out << folder;
        }
    }
    return out;
}

std::vector<RuleMember> ruleMembers(const Document& doc, const QString& rule,
                                    const QStringList& each, const QString& into) {
    std::vector<RuleMember> out;
    for (const QString& folder : matchingFolders(doc, datapath::folderOf(rule), each)) {
        RuleMember m{folder, datapath::joined(folder, into), {}};
        if (const Analysis* a = doc.analysis(m.path); a && !a->rule.isEmpty()) {
            const Analysis* other = a->rule == rule ? nullptr : doc.analysis(a->rule);
            if (other && other->isRule() && other->into == into &&
                matchingFolders(doc, datapath::folderOf(a->rule), other->each).contains(folder))
                m.problem = QStringLiteral("rule '%1' makes its '%2'").arg(a->rule, into);
        } else if (dataPathTaken(doc, m.path)) {
            m.problem = QStringLiteral("it has something else named '%1'").arg(into);
        }
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<RuleMember> ruleMembers(const Document& doc, const QString& rule) {
    const Analysis* a = doc.analysis(rule);
    return a && a->isRule() ? ruleMembers(doc, datapath::canonical(rule), a->each, a->into)
                            : std::vector<RuleMember>{};
}

void checkRule(const Document& doc, const QString& name, const Analysis& rule) {
    if (const QString why = patternProblem(rule.each); !why.isEmpty())
        throw Error(QStringLiteral("Rule '%1': %2").arg(name, why));
    if (rule.into.contains(datapath::kSeparator) || datapath::canonical(rule.into) != rule.into)
        throw Error(QStringLiteral("Rule '%1' cannot name what it makes '%2'").arg(name, rule.into));
    if (const QString why = partNameProblem(rule.into); !why.isEmpty())
        throw Error(QStringLiteral("Rule '%1' cannot name what it makes '%2': %3")
                        .arg(name, rule.into, why));
    if (rule.kind == kCollectKind)
        throw Error(QStringLiteral("'%1' works on several folders by itself, without a rule")
                        .arg(rule.kind));
    QStringList taken;
    for (const RuleMember& m : ruleMembers(doc, datapath::canonical(name), rule.each, rule.into))
        if (!m.problem.isEmpty())
            taken << QStringLiteral("%1: %2").arg(m.folder, m.problem);
    if (!taken.isEmpty())
        throw Error(QStringLiteral("Rule '%1' cannot make '%2'. %3")
                        .arg(name, rule.into, taken.join(QStringLiteral("; "))));
}

void qualifyRule(const Document& doc, const QString& name, Analysis& rule) {
    std::optional<QVariantMap> all;
    for (const QString& folder :
         matchingFolders(doc, datapath::folderOf(datapath::canonical(name)), rule.each)) {
        Part p = rule;
        qualifyPart(doc, p, folder);
        const QVariantMap here = std::get<Analysis>(p).settings;
        if (!all) {
            all = here;
            continue;
        }
        // (one of them has it: read in each)
        for (auto [key, value] : all->asKeyValueRange())
            if (!pyEqual(value, here.value(key)))
                value = rule.settings.value(key);
    }
    if (all)
        rule.settings = *all;
}

QStringList similarFolders(const Document& doc, const QString& folder) {
    QString stem = datapath::leafOf(folder);
    while (!stem.isEmpty() && stem.back().isDigit())
        stem.chop(1);
    const QString base = datapath::folderOf(folder);
    QStringList out;
    for (const QString& f : matchingFolders(doc, base, {stem + QLatin1Char('*')}))
        if (const QString rest = datapath::leafOf(f).mid(stem.size());
            f == folder || std::all_of(rest.begin(), rest.end(), [](QChar c) { return c.isDigit(); }))
            out << f;
    return out;
}

QString patternFor(const Document& doc, const QStringList& folders) {
    if (folders.isEmpty())
        return {};
    const QString base = datapath::folderOf(folders.first());
    QStringList names;
    for (const QString& f : folders)
        names << datapath::leafOf(f);
    QString stem = names.first();
    for (const QString& n : std::as_const(names))
        while (!n.startsWith(stem))
            stem.chop(1);
    while (!stem.isEmpty() && stem.back().isDigit())
        stem.chop(1);
    const QStringList matched = matchingFolders(doc, base, {stem + QLatin1Char('*')});
    const bool same = matched.size() == folders.size() &&
                      std::all_of(folders.begin(), folders.end(),
                                  [&](const QString& f) { return matched.contains(f); });
    return same && (folders.size() > 1 || !stem.isEmpty()) ? stem + QLatin1Char('*')
                                                           : patternText(names);
}

QStringList missingInputs(const Document& doc, const QString& name, const QString& folder) {
    const QString own = datapath::folderOf(datapath::canonical(name));
    QStringList out;
    if (!own.isEmpty())
        for (const QString& input : partInputs(doc, name))
            if (datapath::isWithin(input, own))
                if (const QString there = input.mid(own.size() + 1);
                    !doc.nameTaken(datapath::joined(folder, there)))
                    out << there;
    return out;
}

std::unique_ptr<Operation> ruleFromOperation(const Document& doc, const QString& name,
                                             const QString& ruleName, const QStringList& each) {
    const QString key = datapath::canonical(name);
    const Analysis* a = doc.analysis(key);
    if (!a || a->isRule())
        throw Error(QStringLiteral("There is no operation '%1'").arg(name));
    if (!a->rule.isEmpty())
        throw Error(QStringLiteral("'%1' is made by rule '%2' already").arg(key, a->rule));
    const QString path = datapath::canonical(ruleName);
    if (dataPathTaken(doc, path))
        throw Error(QStringLiteral("The name '%1' is used already").arg(path));
    Analysis rule = *a;
    rule.results.reset();
    rule.inputs.clear();
    rule.each = each;
    rule.into = datapath::leafOf(key);
    if (!matchingFolders(doc, datapath::folderOf(path), each).contains(datapath::folderOf(key)))
        throw Error(QStringLiteral("The folder of '%1' is not one of '%2'")
                        .arg(key, patternText(each)));
    // (its own units, those of the rule)
    const auto& attributes = doc.dataTree().attributes;
    for (const QString& output : analysisOutputs(doc, key))
        if (const QString unit = attributes.value(output).unit; !unit.isEmpty())
            rule.units[output.mid(key.size() + 1)] = unit;
    Analysis made = *a;
    made.rule = path;
    made.units = rule.units;
    // (checked without it: it becomes the rule's)
    QStringList taken;
    for (const RuleMember& m : ruleMembers(doc, path, each, rule.into))
        if (!m.problem.isEmpty() && m.path != key)
            taken << QStringLiteral("%1: %2").arg(m.folder, m.problem);
    if (!taken.isEmpty())
        throw Error(QStringLiteral("Rule '%1' cannot make '%2'. %3")
                        .arg(path, rule.into, taken.join(QStringLiteral("; "))));
    OperationPartsSet::New parts;
    parts[path] = std::move(rule);
    parts[key] = std::move(made);
    return std::make_unique<OperationPartsSet>(std::move(parts), QStringLiteral("make rule"));
}

std::unique_ptr<Operation> syncRules(Document& doc) {
    bool any = false, collects = false;
    for (const auto& [name, part] : doc.parts())
        if (const auto* a = std::get_if<Analysis>(&part)) {
            any = any || a->isRule() || !a->rule.isEmpty();
            collects = collects || a->kind == kCollectKind;
        }
    if (!any && !collects)
        return nullptr;
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("apply rules"));
    const auto apply = [&](OperationPartsSet::New parts) {
        auto set = std::make_unique<OperationPartsSet>(std::move(parts), QStringLiteral("apply rules"));
        set->apply(doc);
        op->addApplied(std::move(set));
    };
    // (what one makes can be a folder of what the next works on: no, those do
    // not count; so once is enough)
    if (any) {
        std::map<QString, std::pair<QString, const Analysis*>> wanted;
        for (const auto& [name, part] : doc.parts())
            if (const auto* a = std::get_if<Analysis>(&part); a && a->isRule())
                for (const QString& folder :
                     matchingFolders(doc, datapath::folderOf(name), a->each)) {
                    const QString path = datapath::joined(folder, a->into);
                    if (isMadeByRule(doc, path) || !dataPathTaken(doc, path))
                        wanted.emplace(path, std::pair{name, a});
                }
        OperationPartsSet::New parts;
        for (const auto& [name, part] : doc.parts())
            if (const auto* a = std::get_if<Analysis>(&part);
                a && !a->rule.isEmpty() && !wanted.count(name))
                parts[name] = std::nullopt;
        for (const auto& [path, from] : wanted) {
            const Analysis* there = doc.analysis(path);
            Analysis now = *from.second;
            now.each.clear();
            now.into.clear();
            now.rule = from.first;
            now.results = there ? there->results : nullptr;
            now.inputs = there ? there->inputs : QVariantMap();
            if (!there || !(*there == now))
                parts[path] = std::move(now);
        }
        if (!parts.empty()) {
            try {
                apply(parts);
            } catch (const Error&) {
                // (one of them has a name that is taken: the others alone)
                for (auto& [name, part] : parts)
                    try {
                        OperationPartsSet::New one;
                        one[name] = part;
                        apply(std::move(one));
                    } catch (const Error&) {
                    }
            }
        }
    }
    if (collects) {
        OperationPartsSet::New parts;
        for (const auto& [name, part] : doc.parts()) {
            const auto* a = std::get_if<Analysis>(&part);
            if (!a || a->kind != kCollectKind)
                continue;
            try {
                for (const AnalysisOutput& o : outputsOf(doc, *a, definitionScope(doc, name))) {
                    const auto ds = doc.dataset(datapath::joined(name, o.name));
                    const auto* now = dynamic_cast<const DatasetAnalysisOutput*>(ds.get());
                    if (!now || now->kind() != o.datasetKind)
                        parts[name] = part;
                }
            } catch (const Error&) {
            }
        }
        if (!parts.empty())
            try {
                apply(std::move(parts));
            } catch (const Error&) {
            }
    }
    if (op->isEmpty())
        return nullptr;
    return op;
}

// --------------------------------------------------------------------------
// Collect

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr QLatin1String kFolderColumn{"folder"};

struct Collected {
    QString name;   // in each folder: "T", "fit/k"
    QString output; // the column
};

QStringList valueNames(const QVariant& v) {
    QVariantList items;
    if (v.typeId() == QMetaType::QString || !pySequence(v, &items))
        items = {v};
    QStringList out;
    for (const QVariant& i : std::as_const(items))
        for (QString n : folderPatterns(i.toString())) {
            // (also as expressions write them: "fit.k")
            n.replace(QLatin1Char('.'), datapath::kSeparator);
            if (n = datapath::canonical(n); !n.isEmpty() && !out.contains(n))
                out << n;
        }
    return out;
}

std::vector<Collected> collected(const QVariantMap& settings) {
    const QStringList names = valueNames(settings.value(QStringLiteral("values")));
    QStringList leaves;
    for (const QString& n : names)
        leaves << datapath::leafOf(n);
    std::vector<Collected> out;
    for (qsizetype i = 0; i < names.size(); ++i) {
        QString output = leaves.count(leaves[i]) == 1
                             ? leaves[i]
                             : QString(names[i]).replace(datapath::kSeparator, QLatin1Char('_'));
        if (output == kFolderColumn)
            output += QLatin1Char('2');
        out.push_back({names[i], output});
    }
    return out;
}

QStringList collectedFolders(const Document& doc, const QVariantMap& settings, const QString& base) {
    QVariantList items;
    const QVariant v = settings.value(QStringLiteral("folders"));
    QStringList patterns;
    if (v.typeId() == QMetaType::QString || !pySequence(v, &items))
        items = {v};
    for (const QVariant& i : std::as_const(items))
        patterns += folderPatterns(i.toString());
    if (const QString why = patternProblem(patterns); !why.isEmpty())
        throw Error(why);
    return matchingFolders(doc, base, patterns);
}

// The kind of the values, of the first folder that has one
Variable::Kind collectedKind(const Document& doc, const QStringList& folders, const QString& name) {
    for (const QString& f : folders)
        if (const Variable* v = doc.variable(datapath::joined(f, name)))
            return v->kind;
    return Variable::Kind::Number;
}

// What differs between folders, "K in run1, run2; mK in run3"
QString differing(const std::vector<std::pair<QString, QStringList>>& by) {
    QStringList out;
    for (const auto& [what, folders] : by)
        out << QStringLiteral("%1 in %2").arg(
            what, folders.size() > 3 ? QStringLiteral("%1 and %2 more")
                                           .arg(folders.mid(0, 3).join(QStringLiteral(", ")))
                                           .arg(folders.size() - 3)
                                     : folders.join(QStringLiteral(", ")));
    return out.join(QStringLiteral("; "));
}

void note(std::vector<std::pair<QString, QStringList>>& by, const QString& what,
          const QString& folder) {
    for (auto& [w, folders] : by)
        if (w == what) {
            folders << folder;
            return;
        }
    by.push_back({what, {folder}});
}

AnalysisResult collect(const Document& doc, const QVariantMap& settings) {
    AnalysisResult out;
    const QString base = expressionDataScope();
    const QStringList folders = collectedFolders(doc, settings, base);
    if (folders.isEmpty())
        throw Error(QStringLiteral("no folder matches"));
    const std::vector<Collected> values = collected(settings);
    if (values.empty())
        throw Error(QStringLiteral("no value is chosen"));
    QStringList paths;
    for (const QString& f : folders)
        paths << datapath::reference(f, base);
    out.datasets[kFolderColumn] = std::make_shared<DatasetText>(paths);
    QStringList gaps;
    // (one reason for several values: once)
    std::vector<std::pair<QString, QStringList>> failed;
    for (const Collected& c : values) {
        // (all told of before anything is put in one column)
        std::vector<std::pair<QString, QStringList>> kinds, units;
        QStringList without;
        for (const QString& f : folders) {
            const QString path = datapath::joined(f, c.name);
            const Variable* v = doc.variable(path);
            if (!v)
                continue;
            note(kinds, variableKindName(v->kind), datapath::reference(f, base));
            if (const QString unit = doc.dataAttributes(path).unit.trimmed(); !unit.isEmpty())
                note(units, unit, datapath::reference(f, base));
            else
                without << datapath::reference(f, base);
        }
        if (kinds.size() > 1)
            throw Error(QStringLiteral("'%1' is not the same kind of value in all folders: %2")
                            .arg(c.name, differing(kinds)));
        if (units.size() > 1)
            throw Error(QStringLiteral("'%1' has different units: %2").arg(c.name, differing(units)));
        if (!units.empty() && !without.isEmpty())
            gaps << QStringLiteral("'%1' has no unit in %2").arg(
                c.name, without.join(QStringLiteral(", ")));
        const Variable::Kind kind = collectedKind(doc, folders, c.name);
        Column numbers, errors;
        QStringList texts, exact;
        bool anyError = false;
        for (const QString& f : folders) {
            const QString path = datapath::joined(f, c.name);
            const QString row = datapath::reference(f, base);
            const auto value = doc.variable(path) ? doc.variableValue(path) : nullptr;
            const bool ok = value && value->ok;
            if (ok) {
            } else if (value) {
                const QString why = value->problem();
                out.outputLog[c.output]
                    << QStringLiteral("%1 has no '%2': %3").arg(row, c.name, why);
                note(failed, row + QStringLiteral(": ") + why, c.name);
            } else if (doc.dataset(path)) {
                gaps << QStringLiteral("%1: '%2' is a column, not one value").arg(row, c.name);
            } else {
                gaps << QStringLiteral("%1 has no '%2'").arg(row, c.name);
            }
            texts << (ok ? value->text : QString());
            numbers.push_back(ok ? value->number : kNaN);
            // (a value without an error is exact, as in expressions: a point whose
            // error is not a number would not be drawn or fitted)
            const bool hasError = ok && std::isfinite(value->error);
            errors.push_back(hasError ? value->error : ok ? 0. : kNaN);
            anyError = anyError || hasError;
            if (ok && !hasError)
                exact << row;
        }
        if (anyError && !exact.isEmpty())
            gaps << QStringLiteral("'%1' has no error in %2: taken as exact")
                        .arg(c.name, exact.join(QStringLiteral(", ")));
        if (kind == Variable::Kind::Text)
            out.datasets[c.output] = std::make_shared<DatasetText>(texts);
        else if (kind == Variable::Kind::Date)
            out.datasets[c.output] = std::make_shared<DatasetDateTime>(numbers);
        else if (anyError)
            out.datasets[c.output] = std::make_shared<Dataset1D>(numbers, errors);
        else
            out.datasets[c.output] = std::make_shared<Dataset1D>(numbers);
    }
    for (const auto& [why, names] : failed)
        gaps << QStringLiteral("%1 (%2)").arg(why, names.join(QStringLiteral(", ")));
    constexpr qsizetype kMost = 20;
    if (gaps.size() > kMost) {
        const qsizetype more = gaps.size() - kMost;
        gaps.resize(kMost);
        gaps << QStringLiteral("and %1 more").arg(more);
    }
    out.log = gaps;
    out.ok = true;
    return out;
}

} // namespace

DataAttributes collectedAttributes(const Document& doc, const Analysis& a, const QString& name,
                                   const QString& output) {
    DataAttributes out;
    for (const Collected& c : collected(a.settings)) {
        if (c.output != output)
            continue;
        try {
            for (const QString& f :
                 collectedFolders(doc, a.settings, definitionScope(doc, name)))
                if (const QString path = datapath::joined(f, c.name); doc.variable(path)) {
                    out.unit = doc.dataAttributes(path).unit;
                    if (!out.unit.isEmpty())
                        break;
                }
        } catch (const Error&) {
        }
    }
    return out;
}

AnalysisKind collectKind() {
    using Field = ExpressionEvaluator::PluginField;
    AnalysisKind k;
    k.name = kCollectKind;
    k.description = QStringLiteral("Columns of the values of several folders, with a row for each");
    Field folders;
    folders.type = QStringLiteral("FieldText");
    folders.name = QStringLiteral("folders");
    folders.descr = QStringLiteral("Folders beside it, as run*");
    folders.defaultValue = QString();
    Field values;
    values.type = QStringLiteral("FieldText");
    values.name = QStringLiteral("values");
    values.descr = QStringLiteral("Values in each, as T, fit.k");
    values.defaultValue = QString();
    k.fields = {folders, values};
    k.outputs = [](const Document& doc, const QVariantMap& settings) {
        std::vector<AnalysisOutput> out;
        const auto add = [&](const QString& name, const QString& kind) {
            AnalysisOutput o;
            o.name = name;
            o.what = AnalysisOutput::What::Dataset;
            o.datasetKind = kind;
            out.push_back(std::move(o));
        };
        add(kFolderColumn, QStringLiteral("text"));
        const QStringList in = collectedFolders(doc, settings, expressionDataScope());
        for (const Collected& c : collected(settings)) {
            const Variable::Kind kind = collectedKind(doc, in, c.name);
            add(c.output, kind == Variable::Kind::Text   ? QStringLiteral("text")
                          : kind == Variable::Kind::Date ? QStringLiteral("date")
                                                         : QStringLiteral("1d"));
        }
        return out;
    };
    k.run = collect;
    k.summary = [](const Document& doc, const QString& name) {
        const auto result = doc.analysisResult(name);
        const auto it = result->datasets.find(kFolderColumn);
        return QStringLiteral("%1 folder(s)").arg(
            it == result->datasets.end() ? 0 : it->second->size());
    };
    return k;
}

} // namespace feusz
