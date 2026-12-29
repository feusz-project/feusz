// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/definitionfile.h"

#include "core/analysis.h"
#include "core/datapath.h"
#include "core/datasetrename.h"
#include "core/document.h"
#include "core/error.h"
#include "core/operations.h"
#include "core/parts.h"
#include "core/pyrepr.h"
#include "core/fszreader.h"
#include "core/vszreader.h"

#include <QSet>

#include <algorithm>
#include <map>

namespace feusz {

namespace {

using Kind = CustomKind;
using Item = DefinitionItem;

const CustomList& listOf(const Document& doc, CustomKind kind) { return doc.customs(kind); }

bool hasName(const CustomList& list, const QString& name) {
    return std::any_of(list.begin(), list.end(), [&](const auto& c) { return c.first == name; });
}

const std::pair<QString, QVariant>* definitionNamed(const Document& doc, const QString& name) {
    for (const auto& d : listOf(doc, Kind::Definition))
        if (definitionName(d.first) == name)
            return &d;
    return nullptr;
}

// What Veusz wrote made variables and functions, but for what can be none,
// and what that uses (which can only use what is written so too)
void toParts(Document& doc) {
    const CustomList list = listOf(doc, Kind::Definition);
    std::map<QString, Part> parts;
    QStringList written;
    for (const auto& [name, value] : list) {
        const auto part = definitionPart(name, value.toString());
        const auto* v = part ? std::get_if<Variable>(&*part) : nullptr;
        if (!part || (v && !computeVariable(doc, *v).ok) || parts.count(definitionName(name)))
            written << definitionName(name);
        else
            parts.emplace(definitionName(name), *part);
    }
    for (qsizetype i = 0; i < written.size(); ++i)
        for (const auto& [name, value] : list)
            if (definitionName(name) == written[i])
                for (const QString& w : expressionWords(value.toString()))
                    if (parts.count(w) && !written.contains(w))
                        written << w;
    OperationPartsSet::New made;
    for (auto& [name, part] : parts)
        if (!written.contains(name))
            made.emplace(name, std::move(part));
    if (!made.empty())
        doc.applyOperation(std::make_unique<OperationPartsSet>(std::move(made)));
}

// Whether what has `name` in `doc` can give way to another
bool replaceable(const Document& doc, const QString& name) {
    return doc.datasetKey(name).isEmpty() && !doc.analysis(name) && madeBy(doc, name).isEmpty();
}

CustomList replaced(CustomList list, const QString& name, const QVariant& value) {
    std::erase_if(list, [&](const auto& c) { return c.first == name; });
    list.emplace_back(name, value);
    return list;
}

void setCustoms(Document& doc, CustomKind kind, CustomList list) {
    doc.applyOperation(std::make_unique<OperationCustomsSet>(kind, std::move(list)));
}

} // namespace

// Those of a document as text (.fsz)
static DefinitionFile definitionsOfDocument(const QString& text) {
    Document all;
    const LoadResult r = loadDocumentText(all, text);
    if (!r.ok)
        throw Error(r.error);
    DefinitionFile out;
    out.contents = std::make_unique<Document>();
    for (int kind = 0; kind < kCustomKinds; ++kind)
        if (const CustomList& list = all.customs(CustomKind(kind)); !list.empty())
            setCustoms(*out.contents, CustomKind(kind), list);
    OperationPartsSet::New parts;
    for (const auto& [name, part] : all.parts()) {
        if (std::holds_alternative<Analysis>(part) || !madeBy(all, name).isEmpty())
            continue;
        Part own = part;
        if (auto* v = std::get_if<Variable>(&own))
            v->link = nullptr;
        parts[name] = std::move(own);
    }
    if (!parts.empty())
        out.contents->applyOperation(std::make_unique<OperationPartsSet>(std::move(parts)));
    toParts(*out.contents);
    out.contents->clearHistory();
    return out;
}

DefinitionFile readDefinitions(const QString& commands) {
    if (isDocumentText(commands))
        return definitionsOfDocument(commands);
    DefinitionFile out;
    out.contents = std::make_unique<Document>();
    static const QStringList wanted = {
        QStringLiteral("SetVariable"), QStringLiteral("SetFunction"), QStringLiteral("AddCustom"),
        QStringLiteral("RemoveCustom")};
    std::vector<ScriptStatement> statements;
    try {
        statements = parseCommandScript(restoreFeuszStatements(commands));
    } catch (const ScriptSyntaxError& e) {
        throw Error(QStringLiteral("Line %1: %2").arg(e.line()).arg(e.message()));
    }
    ScriptRunner runner(*out.contents, ScriptRunner::Live{});
    runner.allowOnly(wanted);
    for (const ScriptStatement& st : statements) {
        if (!st.isLiteralCall) {
            // (a program: what it would make is not known without running it)
            if (std::any_of(wanted.begin(), wanted.end(),
                            [&](const QString& w) { return st.source.contains(w); }))
                out.warnings << QStringLiteral("Line %1: %2").arg(st.line).arg(st.problem);
            continue;
        }
        if (!wanted.contains(st.function))
            continue;
        try {
            runner.run(st);
        } catch (const Error& e) {
            out.warnings << QStringLiteral("Line %1: %2").arg(st.line).arg(e.message());
        }
    }
    toParts(*out.contents);
    out.contents->clearHistory();
    return out;
}

DefinitionFile readDefinitionFile(const QString& filename) {
    QString invalid;
    const QString text = documentCommands(filename, &invalid);
    DefinitionFile out = readDefinitions(text);
    if (!invalid.isEmpty())
        out.warnings.prepend(invalid);
    return out;
}

std::vector<DefinitionItem> definitionsOf(const Document& doc) {
    std::vector<Item> out;
    for (const auto& [name, part] : doc.parts()) {
        if (std::holds_alternative<Analysis>(part) || !madeBy(doc, name).isEmpty())
            continue;
        if (const auto* v = std::get_if<Variable>(&part))
            out.push_back({Item::Kind::Variable, name, v->value});
        else if (const auto* f = std::get_if<Function>(&part))
            out.push_back({Item::Kind::Function, name, f->exprs.join(QStringLiteral(", "))});
    }
    for (const auto& [name, value] : listOf(doc, Kind::Definition))
        out.push_back({name.contains(QLatin1Char('(')) ? Item::Kind::Function
                                                       : Item::Kind::Variable,
                       definitionName(name), value.toString(), true});
    std::stable_sort(out.begin(), out.end(),
                     [](const Item& a, const Item& b) { return a.kind < b.kind; });
    for (const auto& [name, value] : listOf(doc, Kind::Import))
        out.push_back({Item::Kind::Import, name, value.toString()});
    QSet<QString> seen;
    for (const auto& [name, value] : listOf(doc, Kind::Color))
        if (!seen.contains(name)) {
            seen << name;
            out.push_back({Item::Kind::Color, name, value.toString()});
        }
    seen.clear();
    for (const auto& [name, value] : listOf(doc, Kind::Colormap))
        if (!seen.contains(name)) {
            seen << name;
            out.push_back({Item::Kind::ColorMap, name, pyRepr(value)});
        }

    for (Item& item : out) {
        if (item.kind != Item::Kind::Variable && item.kind != Item::Kind::Function)
            continue;
        QStringList inputs, words;
        if (item.written) {
            words = expressionWords(item.value);
            inputs = words;
        } else {
            inputs = partInputs(doc, item.name);
            Part part = *doc.part(item.name);
            forEachPartText(part, [&](const char*, QString& text, TextKind kind,
                                      const QStringList&) {
                if (kind != TextKind::Label)
                    words += expressionWords(text);
                else
                    replacedInLabel(text, [&](const QString& whole, const QString& expr) {
                        words += expressionWords(expr);
                        return whole;
                    });
            });
        }
        for (size_t i = 0; i < out.size(); ++i) {
            const Item& other = out[i];
            if (&other == &item)
                continue;
            if (other.kind == Item::Kind::Import) {
                // (all of a module: what of it is used is not known here)
                const QString names = other.value.trimmed();
                bool used = names == QLatin1String("*");
                if (names.isEmpty())
                    used = words.contains(other.name.section(QLatin1Char('.'), 0, 0));
                for (const QString& n : names.split(QLatin1Char(',')))
                    used = used || words.contains(n.trimmed());
                if (used)
                    item.uses.push_back(i);
            } else if ((other.kind == Item::Kind::Variable ||
                        other.kind == Item::Kind::Function) &&
                       inputs.contains(other.name)) {
                item.uses.push_back(i);
            }
        }
    }
    return out;
}

bool hasDefinition(const Document& doc, const DefinitionItem& item) {
    switch (item.kind) {
    case Item::Kind::Variable:
    case Item::Kind::Function:
        return doc.nameTaken(item.name) || definitionNamed(doc, item.name);
    case Item::Kind::Import: {
        const CustomList& list = listOf(doc, Kind::Import);
        return std::any_of(list.begin(), list.end(), [&](const auto& c) {
            return c.first == item.name && c.second.toString() == item.value;
        });
    }
    case Item::Kind::Color:
        return hasName(listOf(doc, Kind::Color), item.name);
    case Item::Kind::ColorMap:
        return hasName(listOf(doc, Kind::Colormap), item.name);
    }
    return false;
}

int takeDefinitions(Document& doc, Document& from, const std::vector<size_t>& items,
                    IfThere there) {
    const std::vector<Item> all = definitionsOf(from);
    std::vector<Item> chosen;
    for (const size_t i : items) {
        Item item = all.at(i);
        const bool used = hasDefinition(doc, item);
        const bool part = item.kind == Item::Kind::Variable || item.kind == Item::Kind::Function;
        if (used && (there == IfThere::Keep || item.kind == Item::Kind::Import))
            continue;
        if (used && part && (there == IfThere::Rename || !replaceable(doc, item.name))) {
            // (a name neither has)
            QString to;
            for (int n = 2;; ++n) {
                to = item.name + QString::number(n);
                const Item other{item.kind, to, {}};
                if (!hasDefinition(doc, other) && !hasDefinition(from, other))
                    break;
            }
            renamePart(from, item.name, to);
            item.name = to;
        }
        chosen.push_back(std::move(item));
    }
    if (chosen.empty())
        return 0;
    doc.applyBatch(QStringLiteral("import definitions"), [&] {
        const auto ofKind = [&](Item::Kind kind, bool written, const auto& fn) {
            for (const Item& item : chosen)
                if (item.kind == kind && item.written == written)
                    fn(item);
        };
        ofKind(Item::Kind::Import, false, [&](const Item& item) {
            CustomList list = listOf(doc, Kind::Import);
            list.emplace_back(item.name, item.value);
            setCustoms(doc, Kind::Import, std::move(list));
        });
        const auto written = [&](const Item& item) {
            const auto* d = definitionNamed(from, item.name);
            if (doc.part(item.name))
                doc.applyOperation(OperationPartsSet::one(item.name, std::nullopt));
            const auto* old = definitionNamed(doc, item.name);
            // (the list changes)
            const QString before = old ? old->first : QString(), call = d->first,
                          value = d->second.toString();
            changeDefinition(doc, before, call, value);
        };
        // (in the order of the file: each after those it uses)
        for (const auto& [name, value] : CustomList(listOf(from, Kind::Definition)))
            for (const Item& item : chosen)
                if (item.written && item.name == definitionName(name))
                    written(item);
        const auto part = [&](const Item& item) {
            Part p = *from.part(item.name);
            if (auto* v = std::get_if<Variable>(&p))
                v->link = nullptr; // (only its value comes)
            const bool definition = definitionNamed(doc, item.name);
            doc.applyOperation(definition
                                   ? std::make_unique<OperationPartsSet>(
                                         definitionsToParts(doc, item.name, p))
                                   : OperationPartsSet::one(item.name, p));
        };
        ofKind(Item::Kind::Variable, false, part);
        ofKind(Item::Kind::Function, false, part);
        // (colors: nothing follows a new name but what comes with it)
        const auto freeName = [&](const Item& item, CustomKind kind) {
            if (there != IfThere::Rename || !hasName(listOf(doc, kind), item.name))
                return item.name;
            for (int n = 2;; ++n)
                if (const QString to = QStringLiteral("%1_%2").arg(item.name).arg(n);
                    !hasName(listOf(doc, kind), to) && !hasName(listOf(from, kind), to))
                    return to;
        };
        const auto take = [&](CustomKind kind, const QString& name, const QString& to) {
            // (of two of one name the last counts)
            const QVariant* value = nullptr;
            for (const auto& c : listOf(from, kind))
                if (c.first == name)
                    value = &c.second;
            if (value)
                setCustoms(doc, kind, replaced(listOf(doc, kind), to, *value));
            else if (hasName(listOf(doc, kind), to)) {
                CustomList list = listOf(doc, kind);
                std::erase_if(list, [&](const auto& c) { return c.first == to; });
                setCustoms(doc, kind, std::move(list));
            }
        };
        ofKind(Item::Kind::Color, false, [&](const Item& item) {
            take(Kind::Color, item.name, freeName(item, Kind::Color));
        });
        ofKind(Item::Kind::ColorMap, false, [&](const Item& item) {
            const QString to = freeName(item, Kind::Colormap);
            take(Kind::Colormap, item.name, to);
            take(Kind::Palette, item.name, to); // (how it is made)
        });
    });
    return int(chosen.size());
}

QString definitionsFileText(const Document& doc) {
    return QStringLiteral("# Definitions of a Feusz document\n") +
           partsSaveText(doc) + customsSaveText(doc);
}

} // namespace feusz
