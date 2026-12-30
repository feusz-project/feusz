// SPDX-License-Identifier: GPL-3.0-or-later
#include "reload.h"

#include "dataset.h"
#include "derived.h"
#include "document.h"
#include "error.h"
#include "importunits.h"
#include "linkedfile.h"
#include "operations.h"
#include "parts.h"
#include "vszreader.h"

#include <QRegularExpression>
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

QStringList missingData(const Document& doc) {
    // (by why, in turn)
    std::vector<std::pair<QString, QStringList>> by;
    const auto note = [&](const QString& name, const QString& why) {
        if (why.isEmpty())
            return;
        const auto it = std::find_if(by.begin(), by.end(), [&](const auto& b) { return b.first == why; });
        if (it == by.end())
            by.push_back({why, {name}});
        else
            it->second << name;
    };
    for (const auto& [name, entry] : doc.datasets())
        note(name, entry.link ? entry.missing : QString());
    for (const auto& [name, part] : doc.parts())
        if (const auto* v = std::get_if<Variable>(&part); v && v->link)
            note(name, v->missing);
    QStringList out;
    constexpr qsizetype kMost = 8;
    for (const auto& [why, names] : by)
        out << QStringLiteral("%1. Missing: %2")
                   .arg(why, names.size() > kMost
                                 ? QStringLiteral("%1 and %2 more")
                                       .arg(names.mid(0, kMost).join(QStringLiteral(", ")))
                                       .arg(names.size() - kMost)
                                 : names.join(QStringLiteral(", ")));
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

namespace {

QString kindOfDataset(const Dataset& ds) {
    return ds.dimensions() == 2                         ? QStringLiteral("2d")
           : ds.dimensions() != 1                       ? QStringLiteral("nd")
           : ds.dataType() == QLatin1String("text")     ? QStringLiteral("text")
           : dynamic_cast<const DatasetDateTime*>(&ds) ? QStringLiteral("date")
                                                       : QStringLiteral("1d");
}

} // namespace

ReloadPlan planReload(const Document& doc, const QSet<QString>* filenames, bool onlyKnown) {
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
        QHash<QString, int> invalids;
        // What was read before stays when a file cannot be read; what was
        // missing (as when the document is opened) is told why now
        const auto failed = [&](const QString& why) {
            result.problems << why;
            bool any = false, all = true; // (missing)
            const auto count = [&](const QString& missing) {
                (missing.isEmpty() ? all : any) = !missing.isEmpty();
            };
            for (const auto& [name, entry] : doc.datasets())
                if (entry.link == link) {
                    result.errors[name] = 1;
                    count(entry.missing);
                }
            for (const auto& [name, v] : variablesOf(doc, link.get()))
                count(v.missing);
            if (!any || !all)
                return;
            for (const auto& [name, entry] : doc.datasets())
                if (entry.link == link) {
                    DatasetEntry e = entry;
                    e.missing = why;
                    changes[name] = e;
                }
            for (const auto& [name, v] : variablesOf(doc, link.get())) {
                Variable now = v;
                now.missing = why;
                variables[name] = now;
            }
        };
        // (what is not there is told in few words. A plugin's own trouble comes first)
        if (!link->isByPlugin() && !QFileInfo::exists(link->filename())) {
            failed(QStringLiteral("'%1' is not there").arg(link->filename()));
            continue;
        }
        try {
            const QString text = link->saveText();
            ScriptRunner runner(temp, QFileInfo(link->filename()).absolutePath());
            temp.setTrusted(link->isByPlugin() && doc.isTrusted());
            for (const ScriptStatement& st : parseCommandScript(text))
                runner.run(st);
            invalids = runner.invalidConversions();
            // an import this build cannot do is kept, not run
            LoadResult kept;
            runner.finish(kept);
            if (kept.preservedCount > 0) {
                // (why, without what is about the command read here)
                static const QRegularExpression about(
                    QStringLiteral("^Line \\d+: data not imported: "));
                QStringList why;
                for (const QString& w : std::as_const(kept.warnings))
                    if (about.match(w).hasMatch())
                        why << QString(w).remove(about);
                throw Error(QStringLiteral("'%1' was not read: %2")
                                .arg(link->filename(), (why.isEmpty() ? kept.warnings : why)
                                                           .join(QStringLiteral("; "))));
            }
            if (link->isByPlugin())
                result.warnings << kept.warnings;
        } catch (const Error& e) {
            failed(e.message());
            continue;
        } catch (const ScriptSyntaxError& e) {
            failed(e.message());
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
            if (link->isByPlugin() && !now.empty())
                return now.front();
            // (and so may the file)
            const bool same = now.empty() || now.front()->contents().sha256 == link->contents().sha256;
            return same ? link : link->withContents(now.front()->contents());
        }();
        if (!link->contents().sha256.isEmpty() &&
            link->contents().sha256 != wasRead->contents().sha256 &&
            !result.changedFiles.contains(link->filename()))
            result.changedFiles << link->filename();
        // (what is not known of either cannot be compared)
        const auto differs = [&](const char* key) {
            const QString k = QLatin1String(key), was = link->reader().value(k).toString();
            return !was.isEmpty() && was != wasRead->reader().value(k).toString();
        };
        const QString file = QFileInfo(link->filename()).fileName();
        const QString plugin = link->params().value(QStringLiteral("plugin")).toString();
        if (differs("version"))
            result.warnings
                << QStringLiteral("'%1' was read by the plugin '%2' %3, and before by its version "
                                  "%4")
                       .arg(file, plugin,
                            wasRead->reader().value(QStringLiteral("version")).toString(),
                            link->reader().value(QStringLiteral("version")).toString());
        else if (differs("sha256"))
            result.warnings << QStringLiteral("The plugin '%1', which read '%2', has changed since "
                                              "it was read before")
                                   .arg(plugin, file);
        const auto had = variablesOf(doc, link.get()), given = variablesOf(temp, nullptr);
        // (Feusz) what the file gave before and gives no more has no values: the
        // last ones do not belong to the others
        QStringList gone;
        const QString why = QStringLiteral("'%1' does not have all that the document uses of it")
                                .arg(link->filename());
        for (const auto& [name, entry] : doc.datasets()) {
            if (entry.link != link)
                continue;
            const auto read = temp.datasets().find(name);
            if (read == temp.datasets().end()) {
                DatasetEntry e = entry;
                e.link = wasRead;
                e.dataset = emptyDatasetOfKind(kindOfDataset(*entry.dataset));
                e.missing = why;
                changes[name] = e;
                if (entry.missing.isEmpty())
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
                Variable none;
                none.kind = v.kind;
                none.format = v.format;
                none.link = wasRead;
                none.missing = why;
                variables[name] = none;
                if (v.missing.isEmpty())
                    gone << name;
            }
        if (!gone.isEmpty()) {
            result.missing << gone;
            result.warnings << QStringLiteral("'%1' no longer gives %2")
                                   .arg(link->filename(), gone.join(QStringLiteral(", ")));
        }
        // _moveReadDatasets(): those not clashing with other datasets
        for (const auto& [name, entry] : temp.datasets()) {
            if (taken(name) || (onlyKnown && !tags.contains(name)))
                continue;
            DatasetEntry e = entry;
            e.link = wasRead;
            if (tags.contains(name))
                e.tags = tags.value(name);
            changes[name] = e;
            result.read << name;
        }
        // (Feusz) the quantity and unit are those of the file, as the values are,
        // but where the document has its own. Another unit is told.
        const auto describe = [&](const QString& name, bool had) {
            const DataAttributes is = temp.dataAttributes(name), here = doc.dataAttributes(name);
            DataAttributes now = here;
            now.fileQuantity = is.quantity;
            now.fileUnit = is.unit;
            now.copiedFrom.clear();
            if (here.quantity == here.fileQuantity)
                now.quantity = is.quantity;
            if (here.unit == here.fileUnit)
                now.unit = is.unit;
            if (had && !sameUnit(is.unit, here.fileUnit)) {
                const QString was = here.fileUnit.isEmpty()
                                        ? QStringLiteral("before without one")
                                        : QStringLiteral("before in '%1'").arg(here.fileUnit);
                result.warnings
                    << (is.unit.isEmpty()
                            ? QStringLiteral("'%1' gives '%2' without a unit now, %3").arg(file, name, was)
                            : QStringLiteral("'%1' gives '%2' in the unit '%3' now, %4")
                                  .arg(file, name, is.unit, was)) +
                           (now.unit == is.unit
                                ? QString()
                                : QStringLiteral("; the document has '%1'").arg(now.unit));
            }
            if (!(now == here))
                described[name] = now;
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
            if (onlyKnown && old == had.end())
                continue;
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
