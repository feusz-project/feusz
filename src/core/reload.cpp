// SPDX-License-Identifier: GPL-3.0-or-later
#include "reload.h"

#include "dataset.h"
#include "document.h"
#include "error.h"
#include "importunits.h"
#include "linkedfile.h"
#include "operations.h"
#include "parts.h"
#include "vszreader.h"

#include <QFileInfo>

#include <algorithm>

namespace feusz {

std::vector<std::shared_ptr<const LinkedFile>> linkedFiles(const Document& doc,
                                                           const QSet<QString>* filenames) {
    std::vector<std::shared_ptr<const LinkedFile>> out;
    for (const auto& [name, entry] : doc.datasets()) {
        if (!entry.link || (filenames && !filenames->contains(entry.link->filename())))
            continue;
        if (std::find(out.begin(), out.end(), entry.link) == out.end())
            out.push_back(entry.link);
    }
    for (const auto& [name, part] : doc.parts()) {
        const auto* v = std::get_if<Variable>(&part);
        if (v && v->link && (!filenames || filenames->contains(v->link->filename())) &&
            std::find(out.begin(), out.end(), v->link) == out.end())
            out.push_back(v->link);
    }
    return out;
}

QStringList linksNotRead(const Document& doc) {
    QStringList out;
    for (const auto& link : linkedFiles(doc))
        if (!link->problem().isEmpty())
            out << QStringLiteral("'%1' was not read: %2. The values saved in the document are used")
                       .arg(link->filename(), link->problem());
    return out;
}

ReloadPlan::ReloadPlan() = default;
ReloadPlan::~ReloadPlan() = default;
ReloadPlan::ReloadPlan(ReloadPlan&&) noexcept = default;
ReloadPlan& ReloadPlan::operator=(ReloadPlan&&) noexcept = default;

void ReloadPlan::apply(Document& doc) {
    if (!m_op)
        return;
    if (doc.changeset() != m_changeset)
        throw Error(QStringLiteral("The document has changed since the files were read"));
    doc.applyOperation(std::move(m_op));
}

ReloadResult reloadLinkedDatasets(Document& doc, const QSet<QString>* filenames) {
    ReloadPlan plan = planReload(doc, filenames);
    plan.apply(doc);
    return std::move(plan.result);
}

ReloadPlan planReload(const Document& doc, const QSet<QString>* filenames) {
    ReloadPlan plan;
    plan.m_changeset = doc.changeset();
    ReloadResult& result = plan.result;
    OperationDatasetEntriesSet::Entries changes;
    OperationPartsSet::New variables;
    ImportedAttributes described; // (what is new in the document)
    // (names taken by datasets in the document as it will be)
    auto taken = [&](const QString& name) {
        const auto c = changes.find(name);
        if (c != changes.end())
            return c->second.has_value();
        return doc.datasets().count(name) > 0 || doc.part(name) || variables.count(name) > 0;
    };
    // the variables of `in` read from `link` (null: from any file)
    const auto variablesOf = [](const Document& in, const LinkedFile* link) {
        std::map<QString, Variable> out;
        for (const auto& [name, part] : in.parts())
            if (const auto* v = std::get_if<Variable>(&part);
                v && v->link && (!link || v->link.get() == link))
                out.emplace(name, *v);
        return out;
    };
    for (const auto& link : linkedFiles(doc, filenames)) {
        // Veusz reloadLinks(): the import run again in a temporary
        // document, from the command that saves the link
        Document temp;
        // (a user's plugin runs only for a trusted document)
        const bool keeps = link->keepsValues();
        QHash<QString, int> invalids;
        try {
            const QString text = link->saveText();
            ScriptRunner runner(temp, QFileInfo(link->filename()).absolutePath());
            temp.setTrusted(keeps && doc.isTrusted());
            for (const ScriptStatement& st : parseCommandScript(text))
                runner.run(st);
            invalids = runner.invalidConversions();
            // an import this build cannot do is kept, not run
            LoadResult kept;
            runner.finish(kept);
            if (kept.preservedCount > 0)
                throw Error(QStringLiteral("Cannot reload '%1': %2")
                                .arg(link->filename(), kept.warnings.join(QLatin1Char(' '))));
            if (keeps)
                result.warnings << kept.warnings;
        } catch (const Error& e) {
            result.problems << e.message();
            for (const auto& [name, entry] : doc.datasets())
                if (entry.link == link)
                    result.errors[name] = 1;
            continue;
        } catch (const ScriptSyntaxError& e) {
            result.problems << e.message();
            for (const auto& [name, entry] : doc.datasets())
                if (entry.link == link)
                    result.errors[name] = 1;
            continue;
        }
        // _deleteLinkedDatasets(): their tags are kept for those read again
        QMap<QString, QStringList> tags;
        for (const auto& [name, entry] : doc.datasets())
            if (entry.link == link) {
                tags[name] = entry.tags;
                changes[name] = std::nullopt;
            }
        // (the plugin may be another version now)
        const auto now = linkedFiles(temp);
        const auto wasRead = [&] {
            if (keeps && !now.empty())
                return now.front();
            const auto read = link->problem().isEmpty() ? link : link->withProblem({});
            // (and so may the file)
            const bool same = now.empty() || now.front()->contents().sha256 == link->contents().sha256;
            return same ? read : read->withContents(now.front()->contents());
        }();
        // (what is not known of either cannot be compared)
        const auto differs = [&](const char* key) {
            const QString k = QLatin1String(key), was = link->saved().value(k).toString();
            return !was.isEmpty() && was != wasRead->saved().value(k).toString();
        };
        const QString file = QFileInfo(link->filename()).fileName();
        const QString plugin = link->params().value(QStringLiteral("plugin")).toString();
        if (differs("version"))
            result.warnings
                << QStringLiteral("'%1' was read by the plugin '%2' %3, and the values here by its "
                                  "version %4")
                       .arg(file, plugin,
                            wasRead->saved().value(QStringLiteral("version")).toString(),
                            link->saved().value(QStringLiteral("version")).toString());
        else if (differs("sha256"))
            result.warnings << QStringLiteral("The plugin '%1', which read '%2', has changed since "
                                              "the values here were read")
                                   .arg(plugin, file);
        const auto had = variablesOf(doc, link.get()), given = variablesOf(temp, nullptr);
        // (Feusz) what the file gave before and gives no more is kept
        QStringList gone;
        for (const auto& [name, entry] : doc.datasets()) {
            if (entry.link != link)
                continue;
            const auto read = temp.datasets().find(name);
            if (read == temp.datasets().end()) {
                DatasetEntry e = entry;
                e.link = wasRead;
                changes[name] = e;
                gone << name;
            } else if (const Dataset &was = *entry.dataset, &is = *read->second.dataset;
                       was.dataType() != is.dataType() || was.dimensions() != is.dimensions()) {
                const auto kind = [](const Dataset& ds) {
                    return ds.dimensions() == 1 ? ds.dataType()
                                                : QStringLiteral("%1D").arg(ds.dimensions());
                };
                result.changed << QStringLiteral("%1: %2, was %3").arg(name, kind(is), kind(was));
            }
        }
        for (const auto& [name, v] : had)
            if (!given.count(name)) {
                Variable kept = v;
                kept.link = wasRead;
                variables[name] = kept;
                gone << name;
            }
        if (!gone.isEmpty()) {
            result.missing << gone;
            result.warnings << QStringLiteral("'%1' no longer gives %2: the last values are kept")
                                   .arg(link->filename(), gone.join(QStringLiteral(", ")));
        }
        // _moveReadDatasets(): those not clashing with other datasets
        for (const auto& [name, entry] : temp.datasets()) {
            if (taken(name))
                continue;
            DatasetEntry e = entry;
            e.link = wasRead;
            if (tags.contains(name))
                e.tags = tags.value(name);
            changes[name] = e;
            result.read << name;
        }
        // (Feusz) the unit that a file tells for what it did not give before.
        // One in the document is kept, and it is told if the file, now
        // another, has a different one.
        const bool changed = wasRead->contents().sha256 != link->contents().sha256;
        const auto describe = [&](const QString& name, bool had) {
            const DataAttributes is = temp.dataAttributes(name), here = doc.dataAttributes(name);
            if (!had && !is.isEmpty() && here.isEmpty())
                described[name] = is;
            else if (had && changed && !is.unit.isEmpty() && !here.unit.isEmpty() &&
                     !sameUnit(is.unit, here.unit))
                result.warnings << QStringLiteral("'%1' gives '%2' in the unit '%3' now, but the "
                                                  "document has '%4'")
                                       .arg(file, name, is.unit, here.unit);
        };
        for (const auto& [name, entry] : temp.datasets())
            if (const auto c = changes.find(name); c != changes.end() && c->second)
                describe(name, doc.datasets().count(name) > 0);
        // (Feusz) ... and the variables, in the format chosen for them
        for (const auto& [name, v] : given) {
            const auto old = had.find(name);
            if (old == had.end() && taken(name)) {
                result.warnings << QStringLiteral("'%1' gives a variable '%2', but the document "
                                                  "has something else of this name")
                                       .arg(link->filename(), name);
                continue;
            }
            Variable read = v;
            read.link = wasRead;
            if (old != had.end() && old->second.kind == v.kind)
                read.format = old->second.format;
            variables[name] = read;
            result.read << name;
            describe(name, old != had.end());
        }
        for (auto it = invalids.cbegin(); it != invalids.cend(); ++it)
            result.errors[it.key()] = it.value();
    }
    result.read.sort();
    const QString descr = QStringLiteral("reload linked datasets");
    // (there is none for the files of some only)
    const QStringList told =
        filenames && linkedFiles(doc).size() != linkedFiles(doc, filenames).size()
            ? QStringList()
            : QStringList{QStringLiteral("ReloadData()")};
    if (variables.empty() && described.empty()) {
        if (!changes.empty())
            plan.m_op =
                std::make_unique<OperationDatasetEntriesSet>(std::move(changes), descr, told);
        return plan;
    }
    auto op = std::make_unique<OperationMultiple>(descr);
    // (not as setting the variables, which their links do not allow)
    op->tellAs(told.isEmpty() ? QStringList{QStringLiteral("# ") + descr} : told);
    if (!changes.empty())
        op->add(std::make_unique<OperationDatasetEntriesSet>(std::move(changes), descr, told));
    if (!variables.empty())
        op->add(std::make_unique<OperationPartsSet>(std::move(variables), descr));
    if (!described.empty())
        op->add(std::make_unique<OperationDataTreeSet>(
            descr, [described](const Document&, DataTreeState& tree) {
                for (const auto& [key, a] : described)
                    tree.attributes[key] = a;
            }));
    plan.m_op = std::move(op);
    return plan;
}

} // namespace feusz
