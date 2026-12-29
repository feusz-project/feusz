// SPDX-License-Identifier: GPL-3.0-or-later
#include "putongraph.h"

#include "uicolors.h"

#include "core/commandinterface.h"
#include "core/datafolder.h"
#include "core/datasetrename.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/widget.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace feusz::app {

namespace {

const QString kScope = QStringLiteral("dataScope");

void visitAll(const Widget& w, const std::function<void(const Widget&)>& fn) {
    fn(w);
    for (const auto& c : w.children())
        visitAll(*c, fn);
}

bool isPlace(const Widget& w) {
    static const QStringList types{QStringLiteral("graph"), QStringLiteral("grid"),
                                   QStringLiteral("page"), QStringLiteral("polar"),
                                   QStringLiteral("ternary"), QStringLiteral("graph3d"),
                                   QStringLiteral("scene3d")};
    return types.contains(w.typeName());
}

// The plots in `graph` that name data
QList<const Widget*> plotsOf(const Document& doc, const Widget& graph) {
    QList<const Widget*> out;
    for (const auto& c : graph.children())
        if (c->settings().setting(kScope) && !isPlace(*c) && !c->typeName().startsWith(QLatin1String("axis")))
            for (const SettingInputs& i : settingInputs(doc, *c))
                if (!i.names.isEmpty()) {
                    out << c.get();
                    break;
                }
    return out;
}

QString shownPath(const QString& path) {
    return path.mid(1).replace(QLatin1Char('/'), QStringLiteral(" / "));
}

QString folderText(const QString& folder) {
    return folder.isEmpty() ? PutOnGraphDialog::tr("the top level") : folder;
}

} // namespace

QStringList PutOnGraphDialog::graphsWithPlots(const Document& doc) {
    QStringList out;
    visitAll(*doc.root(), [&](const Widget& w) {
        if (!w.isRoot() && isPlace(w) && !plotsOf(doc, w).isEmpty())
            out << w.path();
    });
    return out;
}

QStringList PutOnGraphDialog::addSeries(Document& doc, const QStringList& plots,
                                        const QString& folder) {
    QStringList made;
    doc.applyBatch(tr("add %1 to a graph").arg(folderText(folder)), [&] {
        CommandInterface ci(doc);
        for (const QString& plot : plots) {
            const Widget* from = doc.findWidget(plot);
            if (!from || !from->parent())
                throw Error(tr("There is no plot “%1”").arg(plot));
            const QString in = from->parent()->path();
            const QString scope = dataScopeFor(*from, folder);
            // (the next colour, not that of the other again)
            const Setting* color = from->settings().setting(QStringLiteral("color"));
            const bool own = color && color->state().value && !color->state().expression;
            const QString path = ci.CloneWidget(plot, in);
            ci.Set(path + QLatin1Char('/') + kScope, scope);
            if (own)
                ci.Set(path + QStringLiteral("/color"), QStringLiteral("auto"));
            made << path;
        }
    });
    return made;
}

void PutOnGraphDialog::showInstead(Document& doc, const QString& path, const QString& folder) {
    const Widget* w = doc.findWidget(path);
    if (!w || !w->settings().setting(kScope))
        throw Error(tr("There is no “%1” to show it in").arg(path));
    const QString scope = dataScopeFor(*w, folder);
    doc.applyBatch(tr("show %1").arg(folderText(folder)), [&] {
        CommandInterface(doc).Set(path + QLatin1Char('/') + kScope, scope);
    });
}

PutOnGraphDialog::PutOnGraphDialog(Document* doc, const QString& folder, const QString& graph,
                                   QWidget* parent)
    : QDialog(parent), m_doc(doc), m_folder(folder), m_graph(graph) {
    setObjectName(QStringLiteral("PutOnGraphDialog"));
    setWindowTitle(tr("Put %1 on a Graph").arg(folderText(folder)));
    auto* layout = new QVBoxLayout(this);
    m_add = new QRadioButton(tr("Add it beside what is there"), this);
    m_add->setObjectName(QStringLiteral("AddBeside"));
    m_instead = new QRadioButton(tr("Show it in place of what is there"), this);
    m_instead->setObjectName(QStringLiteral("ShowInstead"));
    m_add->setChecked(true);
    layout->addWidget(m_add);
    layout->addWidget(m_instead);
    auto* form = new QFormLayout;
    m_where = new QComboBox(this);
    m_where->setObjectName(QStringLiteral("PutWhere"));
    form->addRow(tr("In"), m_where);
    m_like = new QComboBox(this);
    m_like->setObjectName(QStringLiteral("PutLike"));
    form->addRow(tr("Drawn as"), m_like);
    layout->addLayout(form);
    m_effects = new QTreeWidget(this);
    m_effects->setObjectName(QStringLiteral("PutEffects"));
    m_effects->setRootIsDecorated(false);
    m_effects->setHeaderLabels({tr("Setting"), tr("Now"), tr("Then"), QString()});
    m_effects->setMinimumSize(560, 180);
    layout->addWidget(m_effects, 1);
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("PutNote"));
    m_note->setWordWrap(true);
    layout->addWidget(m_note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_ok = buttons->addButton(tr("Put it there"), QDialogButtonBox::AcceptRole);
    m_ok->setObjectName(QStringLiteral("PutOk"));
    m_ok->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_add, &QRadioButton::toggled, this, &PutOnGraphDialog::fillPlaces);
    connect(m_where, &QComboBox::currentIndexChanged, this, &PutOnGraphDialog::fillLike);
    connect(m_like, &QComboBox::currentIndexChanged, this, &PutOnGraphDialog::update);
    fillPlaces();
}

QString PutOnGraphDialog::place() const { return m_where->currentData().toString(); }

void PutOnGraphDialog::fillPlaces() {
    // (the graph asked for, or what it is in)
    const QString was = m_where->count() ? place() : m_graph;
    const QStringList graphs = graphsWithPlots(*m_doc);
    {
        const QSignalBlocker block(m_where);
        m_where->clear();
        if (m_add->isChecked())
            for (const QString& g : graphs)
                m_where->addItem(shownPath(g), g);
        else
            visitAll(*m_doc->root(), [&](const Widget& w) {
                if (!w.isRoot() && isPlace(w) &&
                    std::any_of(graphs.begin(), graphs.end(), [&](const QString& g) {
                        return g == w.path() || g.startsWith(w.path() + QLatin1Char('/'));
                    }))
                    m_where->addItem(shownPath(w.path()), w.path());
            });
        m_where->setCurrentIndex(std::max(0, m_where->findData(was)));
    }
    fillLike();
}

void PutOnGraphDialog::fillLike() {
    {
        const QSignalBlocker block(m_like);
        m_like->clear();
        const Widget* graph = m_doc->findWidget(place());
        if (graph && m_add->isChecked()) {
            // the plots of each folder, those of the one asked for left out if
            // there are others
            QStringList scopes;
            std::map<QString, QStringList> plots;
            for (const Widget* p : plotsOf(*m_doc, *graph)) {
                const QString scope = effectiveDataScope(*p);
                if (!scopes.contains(scope))
                    scopes << scope;
                plots[scope] << p->path();
            }
            if (scopes.size() > 1)
                scopes.removeAll(m_folder);
            for (const QString& s : std::as_const(scopes)) {
                QStringList names;
                for (const QString& p : plots[s])
                    names << p.section(QLatin1Char('/'), -1);
                m_like->addItem(
                    tr("%1 (%2)").arg(folderText(s), names.join(QStringLiteral(", "))), plots[s]);
            }
        }
    }
    m_like->setEnabled(m_add->isChecked());
    update();
}

void PutOnGraphDialog::update() {
    m_effects->clear();
    const bool adding = m_add->isChecked();
    const QStringList paths = adding ? m_like->currentData().toStringList() : QStringList{place()};
    int missing = 0, differ = 0, found = 0, same = 0;
    for (const QString& path : paths) {
        const Widget* w = m_doc->findWidget(path);
        if (!w)
            continue;
        const qsizetype strip = (adding ? path.lastIndexOf(QLatin1Char('/')) : path.size()) + 1;
        for (const ScopeEffect& e : scopeEffects(*m_doc, *w, m_folder)) {
            if (e.was.isEmpty() && e.now.isEmpty())
                continue; // (a text)
            QString note;
            if (e.missing) {
                note = tr("not there: %1").arg(e.text);
                ++missing;
            } else if (!e.differ.isEmpty()) {
                note = e.differ.join(QStringLiteral("; "));
                ++differ;
            } else if (e.was == e.now) {
                note = tr("the same in every folder");
                ++same;
            }
            found += e.was != e.now;
            auto* item = new QTreeWidgetItem(
                m_effects, {e.setting.mid(strip), e.was.join(QStringLiteral(", ")),
                            e.now.isEmpty() ? QStringLiteral("–") : e.now.join(QStringLiteral(", ")),
                            note});
            item->setToolTip(3, note);
            if (e.missing)
                item->setForeground(3, errorTextColor());
        }
    }
    for (int c = 0; c < 3; ++c)
        m_effects->resizeColumnToContents(c);
    QStringList notes;
    if (m_where->count() == 0)
        notes << tr("There is no graph with data yet: plot columns of a folder first.");
    else if (!found)
        notes << tr("Nothing would change: what these plots show is named by a path from the "
                    "top, or the same is in that folder.");
    if (missing)
        notes << tr("%n setting(s) would find less than now.", nullptr, missing);
    if (differ)
        notes << tr("%n setting(s) would show another quantity or unit.", nullptr, differ);
    m_note->setText(notes.join(QLatin1Char(' ')));
    m_ok->setEnabled(!paths.isEmpty() && !paths.first().isEmpty() && found);
}

QStringList PutOnGraphDialog::apply() {
    if (m_add->isChecked())
        return addSeries(*m_doc, m_like->currentData().toStringList(), m_folder);
    showInstead(*m_doc, place(), m_folder);
    return {place()};
}

} // namespace feusz::app
