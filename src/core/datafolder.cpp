// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/datafolder.h"

#include "core/datapath.h"
#include "core/datasetrename.h"
#include "core/datatree.h"
#include "core/dates.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/linkedfile.h"
#include "core/operations.h"
#include "core/widget.h"

#include <algorithm>

namespace feusz {

namespace {

using Kind = Variable::Kind;

// `text` split at its "±" (or "+/-"), outside of strings: value and error
std::pair<QString, QString> valueAndError(const QString& text) {
    QChar quote;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (!quote.isNull()) {
            if (c == quote)
                quote = {};
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\''))
            quote = c;
        for (const QLatin1String sign : {QLatin1String("\xb1"), QLatin1String("+/-")})
            if (QStringView(text).mid(i).startsWith(sign))
                return {text.left(i).trimmed(), text.mid(i + sign.size()).trimmed()};
    }
    return {text.trimmed(), {}};
}

} // namespace

Variable typedValue(const QString& given, const Variable& had) {
    Variable v;
    v.kind = Kind::Text;
    const QString text = given.trimmed();
    if (text.startsWith(QLatin1Char('='))) {
        const auto [value, error] = valueAndError(text.mid(1));
        // (an expression gives a date only where one was)
        v.kind = had.kind == Kind::Date && error.isEmpty() ? Kind::Date : Kind::Number;
        v.value = value;
        v.error = error;
    } else if (text.startsWith(QLatin1Char('\''))) {
        v.value = text.mid(1);
    } else if (const auto [value, error] = valueAndError(text);
               plainNumber(value) && (error.isEmpty() || plainNumber(error))) {
        v.kind = Kind::Number;
        v.value = value;
        v.error = error;
    } else {
        v.kind = isDateTime(dateWithSeconds(text)) ? Kind::Date : Kind::Text;
        v.value = text;
    }
    if (v.kind == had.kind)
        v.format = had.format;
    return v;
}

QString typedText(const Variable& v) {
    const QString error =
        v.error.trimmed().isEmpty() ? QString() : QStringLiteral(" ± ") + v.error.trimmed();
    const QString value = v.value.trimmed();
    switch (v.kind) {
    case Kind::Text: {
        const Variable again = typedValue(v.value);
        return again.kind == Kind::Text && again.value == v.value ? v.value
                                                                  : QLatin1Char('\'') + v.value;
    }
    case Kind::Date:
        return isDateTime(dateWithSeconds(value)) ? value : QLatin1Char('=') + value;
    case Kind::Number:
        break;
    }
    return plainNumber(value) && (error.isEmpty() || plainNumber(v.error))
               ? value + error
               : QLatin1Char('=') + value + error;
}

std::unique_ptr<Operation> typedValueOperation(const Document& doc, const QString& name,
                                               const QString& text) {
    const QString path = datapath::canonical(name);
    const Part* part = doc.part(path);
    const auto* had = part ? std::get_if<Variable>(part) : nullptr;
    if (!had) {
        if (const QString why = partNameProblem(path); !why.isEmpty())
            throw Error(why);
        if (dataPathTaken(doc, path))
            throw Error(QStringLiteral("The name '%1' is used already").arg(path));
    } else if (!had->from.isEmpty()) {
        throw Error(QStringLiteral("'%1' is given by operation '%2'").arg(path, had->from));
    } else if (had->link) {
        throw Error(
            QStringLiteral("'%1' is read from a file: unlink it to change it").arg(path));
    }
    Part now = typedValue(text, had ? *had : Variable{});
    qualifyPart(doc, now, datapath::folderOf(path));
    return OperationPartsSet::one(path, now);
}

QStringList folderValues(const Document& doc, const QString& folder, bool results) {
    QStringList out;
    const qsizetype at = folder.isEmpty() ? 0 : folder.size() + 1;
    for (const DataNode& n : dataChildren(doc, folder)) {
        if (n.kind == DataNode::Kind::Value)
            out << n.path.mid(at);
        else if (results && n.kind == DataNode::Kind::Operation)
            for (const DataNode& in : dataDescendants(doc, n.path))
                if (in.kind == DataNode::Kind::Value)
                    out << in.path.mid(at);
    }
    return out;
}

std::vector<std::shared_ptr<const LinkedFile>> folderSources(const Document& doc,
                                                             const QString& folder) {
    std::vector<std::shared_ptr<const LinkedFile>> out;
    const auto add = [&](const std::shared_ptr<const LinkedFile>& link) {
        if (link && std::none_of(out.begin(), out.end(),
                                 [&](const auto& o) { return o->sameImport(*link); }))
            out.push_back(link);
    };
    for (const auto& [name, entry] : doc.datasets())
        if (datapath::isWithin(name, folder))
            add(entry.link);
    for (const auto& [name, part] : doc.parts())
        if (const auto* v = std::get_if<Variable>(&part); v && datapath::isWithin(name, folder))
            add(v->link);
    return out;
}

QString dataScopeFor(const Widget& w, const QString& folder) {
    const QString parent = w.parent() ? effectiveDataScope(*w.parent()) : QString();
    if (parent != kNoDataScope && folder == parent)
        return {}; // (inherited)
    return parent != kNoDataScope && !parent.isEmpty() && datapath::isWithin(folder, parent)
               ? datapath::reference(folder, parent)
               : QString(datapath::kSeparator) + folder;
}

std::vector<ScopeEffect> scopeEffects(const Document& doc, const Widget& widget,
                                      const QString& folder) {
    // (the scope of a widget in it: from there down)
    const auto scopeNow = [&](const Widget& w) {
        std::vector<const Widget*> chain;
        for (const Widget* p = &w; p && p != &widget; p = p->parent())
            chain.push_back(p);
        QString scope = folder;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
            if (const Setting* s = (*it)->settings().setting(QStringLiteral("dataScope")))
                if (const QString own = s->value().toString().trimmed(); !own.isEmpty()) {
                    const auto r = datapath::resolveFolder(own, scope);
                    if (!r)
                        return QString(kNoDataScope);
                    scope = *r;
                }
        return scope;
    };
    std::vector<ScopeEffect> out;
    std::vector<SettingInputs> was = settingInputs(doc, widget);
    std::vector<SettingInputs> now = settingInputs(doc, widget, scopeNow);
    for (size_t i = 0; i < was.size() && i < now.size(); ++i) {
        ScopeEffect e{was[i].setting, was[i].text, was[i].names, now[i].names, false, {}};
        e.missing = e.now.size() < e.was.size();
        for (qsizetype k = 0; k < e.was.size() && e.was.size() == e.now.size(); ++k) {
            const DataAttributes a = doc.dataAttributes(e.was[k]), b = doc.dataAttributes(e.now[k]);
            if (a.unit == b.unit && a.quantity == b.quantity)
                continue;
            const auto told = [&](const DataAttributes& d) {
                const QString all =
                    (d.quantity + QLatin1Char(' ') +
                     (d.unit.isEmpty() ? QString() : QLatin1Char('(') + d.unit + QLatin1Char(')')))
                        .trimmed();
                return all.isEmpty() ? QStringLiteral("–") : all;
            };
            e.differ << QStringLiteral("%1: %2, %3: %4").arg(e.was[k], told(a), e.now[k], told(b));
        }
        out.push_back(std::move(e));
    }
    return out;
}

} // namespace feusz
