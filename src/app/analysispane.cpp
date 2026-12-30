// SPDX-License-Identifier: GPL-3.0-or-later
#include "analysispane.h"

#include "backgroundwork.h"
#include "icons.h"
#include "insertgroups.h"
#include "operationrunner.h"
#include "plugindialog.h"
#include "pluginfields.h"
#include "ruledialog.h"
#include "teardown.h"
#include "uicolors.h"
#include "userplugins.h"

#include "core/analysis.h"
#include "core/commandinterface.h"
#include "core/datapath.h"
#include "core/datasetrename.h"
#include "core/derived.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/numberformat.h"
#include "core/operations.h"
#include "core/pyrepr.h"
#include "core/rules.h"
#include "render/export.h"
#include "render/renderer.h"

#include <QCheckBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace feusz::app {

namespace {

QString shownNumber(const QVariant& v) {
    return v.isValid() && !v.isNull() ? v.typeId() == QMetaType::QString ? v.toString() : pyRepr(v)
                                      : QString();
}

// the older datasets that make others with them, as one line: the first of
// each command, its kind and what it is
struct Older {
    QString name, kind, value;
};
QList<Older> olderOperations(const Document& doc) {
    QList<Older> out;
    std::set<const void*> seen;
    for (const auto& [name, entry] : doc.datasets()) {
        const Dataset* ds = entry.dataset.get();
        if (const auto* f = dynamic_cast<const DatasetFiltered*>(ds)) {
            if (seen.insert(f->params().get()).second)
                out << Older{name, QStringLiteral("Filter"), f->params()->expr};
        } else if (const auto* h = dynamic_cast<const DatasetHistoBins*>(ds)) {
            if (seen.insert(h->params().get()).second)
                out << Older{name, QStringLiteral("Histogram"), h->params()->expr};
        } else if (const auto* v = dynamic_cast<const DatasetHistoValues*>(ds)) {
            if (seen.insert(v->params().get()).second)
                out << Older{name, QStringLiteral("Histogram"), v->params()->expr};
        } else if (const auto* p = dynamic_cast<const DatasetPluginOutput*>(ds)) {
            if (seen.insert(&p->call()).second)
                out << Older{name, p->call().plugin, QString()};
        }
    }
    return out;
}

// what operation `name` makes, as its kind lists it
QStringList outputsInOrder(const Document& doc, const QString& name) {
    QStringList all = analysisOutputs(doc, name), out;
    const Analysis* a = doc.analysis(name);
    try {
        if (a)
            for (const AnalysisOutput& o : outputsOf(doc, *a, datapath::folderOf(name)))
                if (const QString n = datapath::joined(name, o.name); all.removeAll(n))
                    out << n;
    } catch (const Error&) {
    }
    return out + all;
}

} // namespace

namespace {

QString shownKind(const QString& kind) {
    const QString title = UserPlugins::instance().operationTitle(kind);
    return title.isEmpty() ? kind : title;
}

} // namespace

AnalysisPane::AnalysisPane(Document* doc, QWidget* parent) : PartsPane(doc, parent) {
    setObjectName(QStringLiteral("AnalysisPane"));
    setEmptyText(tr("An operation calculates from the data: a fit gives the parameters of a "
                    "function, statistics give a mean, a filter gives datasets. What it gives has "
                    "names, to be used and plotted.\n\n“New” makes one."));
    m_kind = new QLabel(this);
    m_kind->setWordWrap(true);
    editorLayout()->addWidget(m_kind);
    m_auto = new QCheckBox(tr("Calculate again whenever something it uses changes"), this);
    m_auto->setObjectName(QStringLiteral("AnalysisAuto"));
    editorLayout()->addWidget(m_auto);
    connect(m_auto, &QCheckBox::clicked, this, [this](bool on) {
        const Analysis* a = document()->analysis(current());
        // (one of a plugin does not hold the window)
        if (on && !(a && isUserKind(a->kind)) && !maySelfCalculate())
            m_auto->setChecked(false);
        else
            commit();
    });
    m_state = new QLabel(this);
    m_state->setObjectName(QStringLiteral("AnalysisState"));
    m_state->setWordWrap(true);
    editorLayout()->addWidget(m_state);
    m_stop = new QPushButton(tr("Stop"), this);
    m_stop->setObjectName(QStringLiteral("AnalysisStop"));
    editorLayout()->addWidget(m_stop, 0, Qt::AlignLeft);
    connect(m_stop, &QPushButton::clicked, this, [this] {
        if (m_runner)
            m_runner->stop();
    });
    connect(&UserPlugins::instance(), &UserPlugins::changed, this, [this] {
        m_tried.clear();
        refresh();
    });
    m_other = new QLabel(tr("Made by an older command. It is calculated again whenever something "
                            "it uses changes."),
                         this);
    m_other->setWordWrap(true);
    editorLayout()->addWidget(m_other);
    // (below what tells its state: it may be long)
    m_params = new QTableWidget(0, 6, this);
    m_params->setObjectName(QStringLiteral("AnalysisParams"));
    m_params->setHorizontalHeaderLabels(
        {tr("Parameter"), tr("Start"), tr("Fixed"), tr("Lowest"), tr("Highest"), tr("Result")});
    m_params->verticalHeader()->hide();
    // (what is not typed as wide as it is, so that a result is read whole; the
    // rest shared by what is)
    auto* head = m_params->horizontalHeader();
    head->setSectionResizeMode(QHeaderView::Stretch);
    for (int c : {0, 2, 5})
        head->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    head->setMinimumSectionSize(m_params->fontMetrics().averageCharWidth() * 8);
    editorLayout()->addWidget(m_params);
    connect(m_params, &QTableWidget::itemChanged, this, &AnalysisPane::commit);
    m_edit = new QPushButton(tr("Edit…"), this);
    m_edit->setObjectName(QStringLiteral("AnalysisEdit"));
    editorLayout()->addWidget(m_edit, 0, Qt::AlignLeft);
    connect(m_edit, &QPushButton::clicked, this, [this] { emit editDatasetRequested(current()); });

    m_repeat = new QPushButton(tr("Do this in other folders…"), this);
    m_repeat->setObjectName(QStringLiteral("AnalysisRepeat"));
    m_repeat->setToolTip(tr("The same operation in each folder like this one, also in those that "
                            "come later"));
    editorLayout()->addWidget(m_repeat, 0, Qt::AlignLeft);
    connect(m_repeat, &QPushButton::clicked, this, &AnalysisPane::repeatInFolders);
    m_toRule = new QPushButton(tr("Open the rule"), this);
    m_toRule->setObjectName(QStringLiteral("AnalysisToRule"));
    editorLayout()->addWidget(m_toRule, 0, Qt::AlignLeft);
    connect(m_toRule, &QPushButton::clicked, this, [this] {
        if (const Analysis* a = document()->analysis(current()); a && !a->rule.isEmpty())
            emit nameRequested(a->rule);
    });
    m_rule = new QWidget(this);
    auto* rule = new QFormLayout(m_rule);
    rule->setContentsMargins(0, 0, 0, 0);
    m_each = new QLineEdit(m_rule);
    m_each->setObjectName(QStringLiteral("AnalysisEach"));
    m_each->setToolTip(tr("The folders beside the rule that it works in: “*” stands for any letters, "
                          "as in run*. Several with commas between them"));
    rule->addRow(tr("In each folder"), m_each);
    m_into = new QLabel(m_rule);
    rule->addRow(tr("Makes there"), m_into);
    m_units = new QLineEdit(m_rule);
    m_units->setObjectName(QStringLiteral("AnalysisUnits"));
    m_units->setPlaceholderText(tr("k = s^{-1}; A = V"));
    m_units->setToolTip(tr("The units of what it gives, by name"));
    rule->addRow(tr("Units"), m_units);
    for (QLineEdit* e : {m_each, m_units})
        connect(e, &QLineEdit::editingFinished, this, &AnalysisPane::commitRule);
    editorLayout()->addWidget(m_rule);

    m_picture = new QLabel(this);
    m_picture->setObjectName(QStringLiteral("AnalysisPreview"));
    m_picture->setAlignment(Qt::AlignCenter);
    m_picture->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_picture->setMinimumSize(120, 150);
    setPicture(m_picture);
    m_outputs = new QTableWidget(0, 3, this);
    m_outputs->setObjectName(QStringLiteral("AnalysisOutputs"));
    m_outputs->setHorizontalHeaderLabels({tr("Gives"), tr("Value"), tr("Format")});
    m_outputs->verticalHeader()->hide();
    m_outputs->horizontalHeader()->setStretchLastSection(true);
    previewLayout()->addWidget(m_outputs, 1);
    m_members = new QTableWidget(0, 2, this);
    m_members->setObjectName(QStringLiteral("AnalysisMembers"));
    m_members->setHorizontalHeaderLabels({tr("Folder"), tr("Result")});
    m_members->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_members->verticalHeader()->hide();
    m_members->horizontalHeader()->setStretchLastSection(true);
    previewLayout()->addWidget(m_members, 1);
    connect(m_members, &QTableWidget::itemDoubleClicked, this, [this](QTableWidgetItem* item) {
        emit nameRequested(item->data(Qt::UserRole).toString());
    });
    connect(m_outputs, &QTableWidget::itemChanged, this,
            [this](QTableWidgetItem* item) { commitFormat(item->row()); });
    connect(m_outputs, &QTableWidget::itemDoubleClicked, this, [this](QTableWidgetItem* item) {
        if (item->column() < 2)
            emit nameRequested(item->data(Qt::UserRole).toString());
    });
    m_log = new QLabel(this);
    m_log->setObjectName(QStringLiteral("AnalysisLog"));
    m_log->setWordWrap(true);
    m_log->setTextInteractionFlags(Qt::TextSelectableByMouse);
    previewLayout()->addWidget(m_log);
    m_drawing = new LatestWork(this);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(50);
    connect(m_timer, &QTimer::timeout, this, [this] {
        m_undrawn = m_picture->isHidden();
        if (!m_undrawn)
            drawPreview();
    });
    connect(newMenu(), &QMenu::aboutToShow, this, &AnalysisPane::fillNewMenu);
    refresh();
}

AnalysisPane::~AnalysisPane() { disconnectChildren(this); }

const QList<AnalysisPane::NewGroup>& AnalysisPane::newGroups() {
    const auto list = [](std::initializer_list<const char*> kinds) {
        QStringList out;
        for (const char* k : kinds)
            out << QLatin1String(k);
        return out;
    };
    static const QList<NewGroup> groups = {
        {"NewFit", QT_TR_NOOP("Fit"), QT_TR_NOOP("A new fit of a function to data"), "feusz-fit",
         list({"Fit", "Fit peaks"})},
        {"NewStatistics", QT_TR_NOOP("Statistics"),
         QT_TR_NOOP("Mean, spread and distribution of values"), "feusz-statistics",
         list({"Statistics", "Histogram"})},
        {"NewCurve", QT_TR_NOOP("Curve"),
         QT_TR_NOOP("Smooth a curve, or find its slope, area or peaks"), "feusz-curves",
         list({"Smooth", "Derivative", "Integral", "Peaks"})},
        {"NewFilter", QT_TR_NOOP("Filter"), QT_TR_NOOP("Only the points where a condition is true"),
         "feusz-filter", list({"Filter"})},
        {"NewOther", QT_TR_NOOP("More"), QT_TR_NOOP("Other operations on datasets, and plugins"),
         "feusz-more", {}},
    };
    return groups;
}

void AnalysisPane::ownActions(QMenu* menu, qsizetype first) {
    QList<QPointer<QAction>> own;
    for (QAction* a : menu->actions().mid(first))
        own << a;
    if (own.isEmpty())
        return;
    connect(this, &QObject::destroyed, menu, [menu, own] {
        menu->setProperty("feuszFilled", false);
        for (const QPointer<QAction>& a : own) {
            if (a && a->menu())
                delete a->menu(); // (and its action)
            else
                delete a.data();
        }
    });
}

void AnalysisPane::addKinds(QMenu* menu, const QStringList& kinds) {
    const qsizetype first = menu->actions().size();
    static const std::map<QString, const char*> icons = {
        {QStringLiteral("Fit"), "feusz-fit"},
        {QStringLiteral("Fit peaks"), "feusz-fit-peaks"},
        {QStringLiteral("Statistics"), "feusz-statistics"},
        {QStringLiteral("Histogram"), "feusz-histogram"},
        {QStringLiteral("Smooth"), "feusz-smooth"},
        {QStringLiteral("Derivative"), "feusz-derivative"},
        {QStringLiteral("Integral"), "feusz-integral"},
        {QStringLiteral("Peaks"), "feusz-peaks"},
        {QStringLiteral("Filter"), "feusz-filter"}};
    for (const QString& name : kinds) {
        const QString object = QStringLiteral("NewOperation") + name;
        if (menu->findChild<QAction*>(object)) // (filled before)
            continue;
        const auto kind = analysisKind(name);
        if (!kind)
            continue;
        const bool fit = kind->field(QStringLiteral("start"));
        QAction* a = menu->addAction(name, this, [this, name, fit] {
            addOperation(name, fit && m_fitSettings ? m_fitSettings() : QVariantMap{});
        });
        a->setObjectName(object);
        a->setParent(menu);
        a->setToolTip(kind->description);
        a->setStatusTip(kind->description);
        if (const auto it = icons.find(name); it != icons.end())
            a->setIcon(icon(QLatin1String(it->second)));
    }
    ownActions(menu, first);
}

void AnalysisPane::fillNewMenu() {
    QMenu* menu = newMenu();
    if (!menu->isEmpty()) {
        addUserKinds(menu);
        return;
    }
    for (const NewGroup& g : newGroups()) {
        if (g.kinds.isEmpty()) {
            addMenuHeading(menu, tr(g.title));
            addOtherKinds(menu);
        } else {
            if (g.kinds.size() > 1)
                addMenuHeading(menu, tr(g.title));
            else if (!menu->isEmpty())
                menu->addSeparator();
            addKinds(menu, g.kinds);
        }
    }
}

void AnalysisPane::addUserKinds(QMenu* menu) {
    // (new each time: others may be in use)
    const char* const own = "feuszUserKind";
    for (QAction* a : menu->actions())
        if (a->property(own).toBool())
            delete a;
    UserPlugins::instance().refresh();
    bool first = true;
    for (const UserPlugin& p : UserPlugins::instance().plugins())
        for (const UserPlugin::Operation& o : p.operations) {
            QList<QAction*> added;
            if (std::exchange(first, false))
                added << menu->addSeparator();
            added << menu->addAction(o.title, this, [this, name = o.name] {
                addOperation(name);
                emit madeFromMenu();
            });
            added.last()->setObjectName(QStringLiteral("NewOperation") + o.name);
            const QString told = o.description.isEmpty() ? p.name
                                                         : p.name + QLatin1Char('\n') + o.description;
            added.last()->setToolTip(told);
            added.last()->setStatusTip(told.section(QLatin1Char('\n'), 0, 1)
                                           .replace(QLatin1Char('\n'), QLatin1String(": ")));
            for (QAction* a : added) {
                a->setProperty(own, true);
                connect(this, &QObject::destroyed, a, &QObject::deleteLater);
            }
        }
}

void AnalysisPane::loadKind(const QString& name) {
    ExpressionEvaluator* e = expressionEvaluator();
    if (!e || m_tried.contains(name) || !document()->isTrusted())
        return;
    m_tried << name;
    // (it may never end: neither waited for nor deleted then)
    QThread* worker = QThread::create([e, name] { e->pluginOperation(name, true); });
    worker->setStackSize(16 * 1024 * 1024);
    connect(worker, &QThread::finished, this, [this, name] {
        if (const Analysis* a = document()->analysis(current()); a && a->kind == name && !m_fields)
            load(current());
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void AnalysisPane::addOtherKinds(QMenu* menu) {
    if (menu->property("feuszFilled").toBool()) {
        addUserKinds(menu);
        return;
    }
    const auto users = qScopeGuard([&] { addUserKinds(menu); });
    menu->setProperty("feuszFilled", true);
    QStringList known, others;
    for (const NewGroup& g : newGroups())
        known << g.kinds;
    for (const auto& kind : analysisKinds())
        if (!known.contains(kind->name))
            others << kind->name;
    addKinds(menu, others);
    const auto add = [this](QMenu* to, const QString& kind, const QString& text) {
        QAction* a = to->addAction(text, this, [this, kind] { addOperation(kind); });
        a->setObjectName(QStringLiteral("NewOperation") + kind);
    };
    // (the plugins by their menu paths, read when first shown)
    const qsizetype first = menu->actions().size();
    QString error;
    for (const auto& plugin : PluginDialog::plugins(&error)) {
        QMenu* m = menu;
        for (qsizetype i = 0; i + 1 < plugin.menu.size(); ++i) {
            QMenu* sub = nullptr;
            for (QAction* a : m->actions())
                if (a->menu() && a->text() == plugin.menu[i])
                    sub = a->menu();
            m = sub ? sub : m->addMenu(plugin.menu[i]);
        }
        add(m, plugin.name, plugin.menu.isEmpty() ? plugin.name : plugin.menu.last());
    }
    if (!error.isEmpty())
        menu->addAction(error)->setEnabled(false);
    ownActions(menu, first);
}

namespace {

// Why a rule does not give anything in folder `m` (empty: it does, or is to be
// calculated)
QString memberProblem(const Document& doc, const Analysis& rule, const RuleMember& m) {
    if (!m.problem.isEmpty())
        return m.problem;
    const Analysis* a = doc.analysis(m.path);
    if (!a)
        return QObject::tr("it could not be made there");
    const auto result = doc.analysisResult(m.path);
    return result->ok || result->waits || (rule.manual && !a->results) ? QString()
                                                                        : result->problem();
}

QString unitsText(const QMap<QString, QString>& units) {
    QStringList out;
    for (const auto& [output, unit] : units.asKeyValueRange())
        out << QStringLiteral("%1 = %2").arg(output, unit);
    return out.join(QStringLiteral("; "));
}

} // namespace

QList<PartsPane::Row> AnalysisPane::rows() const {
    const Document& doc = *document();
    QList<Row> out;
    for (const auto& [name, part] : doc.parts()) {
        const auto* a = std::get_if<Analysis>(&part);
        if (!a)
            continue;
        const QString kind = shownKind(a->kind);
        Row r{name, kind};
        if (a->isRule()) {
            const auto members = ruleMembers(doc, name);
            QStringList bad;
            for (const RuleMember& m : members)
                if (const QString why = memberProblem(doc, *a, m); !why.isEmpty())
                    bad << QStringLiteral("%1: %2").arg(m.folder, why);
            r.value = tr("Rule: %1 in %2 (%n folder(s))", nullptr, int(members.size()))
                          .arg(kind, a->each.join(QStringLiteral(", ")));
            r.problem = bad.join(QLatin1Char('\n'));
            out << r;
            continue;
        }
        const auto result = doc.analysisResult(name);
        if (a->manual && !a->results)
            r.value = tr("%1 (not calculated yet)").arg(kind);
        else if (result->waits)
            r.value = (doc.waitsForRun(name) ? tr("%1 (out of date)") : tr("%1 (being calculated)"))
                          .arg(kind);
        else if (!result->ok)
            r.problem = result->problem();
        else if (doc.outOfDate(name))
            r.value = tr("%1 (out of date)").arg(kind);
        out << r;
    }
    for (const Older& o : olderOperations(doc)) {
        Row r{o.name, o.value.isEmpty() ? o.kind : QStringLiteral("%1: %2").arg(o.kind, o.value)};
        r.group = tr("Made by older commands");
        r.problem = doc.evaluationProblem(o.name);
        r.editable = false;
        out << r;
    }
    return out;
}

void AnalysisPane::load(const QString& name) {
    const Document& doc = *document();
    const Analysis* a = doc.analysis(name);
    const bool older = !name.isEmpty() && !a;
    m_other->setVisible(older);
    m_edit->setVisible(older);
    nameEdit()->setEnabled(!older);
    for (QWidget* w : {static_cast<QWidget*>(m_auto), static_cast<QWidget*>(m_state),
                       static_cast<QWidget*>(m_outputs), static_cast<QWidget*>(m_log)})
        w->setVisible(a);
    const bool rule = a && a->isRule(), made = a && !a->rule.isEmpty();
    m_rule->setVisible(rule);
    m_members->setVisible(rule);
    if (rule) {
        m_outputs->hide();
        m_log->hide();
        m_state->hide();
    }
    m_toRule->setVisible(made);
    m_repeat->setVisible(a && !rule && !made && !datapath::folderOf(name).isEmpty() &&
                         a->kind != kCollectKind);
    nameEdit()->setEnabled(!older && !made);
    m_auto->setEnabled(!made);
    m_params->setEnabled(!made);
    const auto kind = a ? analysisKind(a->kind) : nullptr;
    const bool user = a && isUserKind(a->kind);
    if (user && !kind)
        loadKind(a->kind);
    m_stop->hide();
    if (!a || a->kind != m_fieldsOf) {
        // (perhaps in one's own signal)
        if (m_fields) {
            m_fields->hide();
            m_fields->deleteLater();
            m_fields = nullptr;
        }
        m_fieldsOf.clear();
    }
    m_kind->clear();
    if (older)
        for (const Older& o : olderOperations(doc))
            if (o.name == name)
                m_kind->setText(o.kind);
    const bool fit = kind && kind->field(QStringLiteral("start"));
    m_params->setVisible(fit);
    if (!a) {
        loadOutputs({});
        if (m_drawing)
            m_drawing->cancel();
        m_image = {};
        return;
    }
    m_kind->setText(kind ? QStringLiteral("<b>%1</b> — %2").arg((kind->title.isEmpty() ? a->kind : kind->title)
                                                                    .toHtmlEscaped(),
                                                                kind->description.toHtmlEscaped())
                         : tr("%1 (not known here)").arg(a->kind));
    if (kind && !m_fields) {
        m_fields = new PluginFields(document(), kind->fields, this);
        m_fields->setObjectName(QStringLiteral("AnalysisFields"));
        // (after the name and the kind)
        editorLayout()->insertWidget(3, m_fields);
        connect(m_fields, &PluginFields::edited, this, &AnalysisPane::commit);
        m_fieldsOf = a->kind;
    }
    if (m_fields)
        m_fields->setValues(a->settings);
    if (m_fields)
        m_fields->setEnabled(!made);
    m_auto->setVisible(a->kind != kCollectKind);
    m_auto->setChecked(!a->manual);
    if (rule) {
        loadRule(name);
        if (!fit) {
            m_timer->start();
            loadOutputs({});
            return;
        }
    }
    const auto result = doc.analysisResult(name);
    const bool old = doc.outOfDate(name);
    const QString other = user ? otherVersion(*a) : QString();
    m_stop->setVisible(result->waits && !doc.waitsForRun(name));
    m_state->setText(rule ? QString()
                     : made && !old && result->ok ? tr("Made by the rule “%1”").arg(a->rule)
                     : result->waits
                         ? doc.waitsForRun(name)
                               ? tr("Out of date. It takes long, so it is calculated again only by "
                                    "“Calculate”")
                               : tr("Being calculated…")
                     : !other.isEmpty()
                         ? tr("%1. “Calculate” calculates them again").arg(other)
                     : !kind && result->ok && !old && !(user && doc.isTrusted())
                         ? tr("Shown as saved with the document. %1").arg(analysisKindProblem(a->kind))
                     : !a->manual ? old ? tr("It uses results that are out of date") : QString()
                     : !a->results ? tr("Not calculated yet")
                     : old         ? tr("Out of date: something it uses has changed")
                                   : tr("Up to date"));
    m_log->setText(result->ok ? result->log.join(QLatin1Char('\n')) : QString());
    if (!rule && !result->ok && !result->waits && !(a->manual && !a->results))
        showProblem(result->problem());

    if (fit) {
        const QSignalBlocker quiet(m_params);
        const QVariantMap start = a->settings.value(QStringLiteral("start")).toMap();
        const QVariantMap lower = a->settings.value(QStringLiteral("lower")).toMap();
        const QVariantMap upper = a->settings.value(QStringLiteral("upper")).toMap();
        const QVariantList fixed = a->settings.value(QStringLiteral("fixed")).toList();
        const QStringList names = kind->parameters ? kind->parameters(a->settings) : start.keys();
        const QStringList folders = rule ? matchingFolders(doc, datapath::folderOf(name), a->each)
                                         : QStringList{datapath::folderOf(name)};
        m_params->setRowCount(int(names.size()));
        for (int r = 0; r < int(names.size()); ++r) {
            const QString& parameter = names[r];
            // what an expression gives, in each folder of a rule
            const auto tell = [&](QTableWidgetItem* item, const QVariant& v) {
                if (v.typeId() != QMetaType::QString) {
                    item->setToolTip(tr("A number, or an expression such as max(y) or 2*T of what is "
                                        "in the folder"));
                    return;
                }
                Variable expression;
                expression.value = v.toString();
                QStringList lines;
                bool failed = false;
                for (const QString& folder : folders.mid(0, 10)) {
                    const DataScopeGuard in(folder);
                    const VariableValue now = computeVariable(doc, expression);
                    failed = failed || !now.ok;
                    const QString shown = now.ok ? formatNumber(now.number, QStringLiteral("%.5Vg"))
                                                 : now.problem();
                    lines << (rule ? QStringLiteral("%1: %2").arg(folder, shown)
                                   : QStringLiteral("= %1").arg(shown));
                }
                if (folders.size() > 10)
                    lines << QStringLiteral("…");
                item->setToolTip(lines.join(QLatin1Char('\n')));
                if (failed)
                    item->setForeground(errorTextColor());
            };
            const auto set = [&](int column, const QString& text, bool edit) {
                auto* item = new QTableWidgetItem(text);
                if (!edit)
                    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                m_params->setItem(r, column, item);
                return item;
            };
            set(0, parameter, false);
            // (Auto: found from the data)
            tell(set(1, start.contains(parameter) ? shownNumber(start.value(parameter)) : tr("Auto"),
                     true),
                 start.value(parameter));
            auto* check = set(2, QString(), false);
            check->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            check->setCheckState(fixed.contains(parameter) ? Qt::Checked : Qt::Unchecked);
            tell(set(3, shownNumber(lower.value(parameter)), true), lower.value(parameter));
            tell(set(4, shownNumber(upper.value(parameter)), true), upper.value(parameter));
            const auto v = doc.variableValue(datapath::joined(name, parameter));
            set(5, v && v->ok ? variableText(*v, Variable::Kind::Number, {}) : QString(), false);
        }
        const int h = m_params->fontMetrics().height() + 8;
        m_params->verticalHeader()->setDefaultSectionSize(h);
        // (all its rows: one scroll bar, the page's)
        m_params->setFixedHeight(m_params->horizontalHeader()->sizeHint().height() + 4 +
                                 h * std::max(int(names.size()), 1));
        // (narrower than its columns need, the whole is scrolled)
        int width = 2 * m_params->frameWidth() + 2;
        for (int c = 0; c < m_params->columnCount(); ++c)
            width += c == 0 || c == 2 || c == 5 ? m_params->horizontalHeader()->sectionSize(c)
                                                : m_params->horizontalHeader()->minimumSectionSize();
        m_params->setMinimumWidth(width);
    }
    m_timer->start();
    loadOutputs(name);
}

void AnalysisPane::loadRule(const QString& name) {
    const Document& doc = *document();
    const Analysis& a = *doc.analysis(name);
    m_each->setText(a.each.join(QStringLiteral(", ")));
    m_into->setText(a.into);
    m_units->setText(unitsText(a.units));
    const std::vector<RuleMember> members = ruleMembers(doc, name);
    m_members->setRowCount(int(members.size()));
    for (int r = 0; r < int(members.size()); ++r) {
        const RuleMember& m = members[size_t(r)];
        const QString why = memberProblem(doc, a, m);
        const Analysis* there = doc.analysis(m.path);
        const auto result = there ? doc.analysisResult(m.path) : nullptr;
        QString text = why;
        if (why.isEmpty() && result && result->ok)
            text = (doc.outOfDate(m.path) ? tr("(out of date) ") : QString()) +
                   analysisSummary(doc, m.path)
                       .replace(QLatin1String("\\\\"), QLatin1String(", "))
                       .simplified();
        else if (why.isEmpty())
            text = tr("Not calculated yet");
        for (int col : {0, 1}) {
            auto* item = new QTableWidgetItem(col ? text : m.folder);
            item->setToolTip(col ? text : m.path);
            item->setData(Qt::UserRole, there ? m.path : m.folder);
            if (col && !why.isEmpty())
                item->setForeground(errorTextColor());
            m_members->setItem(r, col, item);
        }
    }
    m_members->resizeColumnToContents(0);
    m_members->verticalHeader()->setDefaultSectionSize(m_members->fontMetrics().height() + 6);
    m_members->setFixedHeight(m_members->horizontalHeader()->sizeHint().height() + 4 +
                              std::clamp(m_members->rowCount(), 1, 20) *
                                  m_members->verticalHeader()->defaultSectionSize());
}

void AnalysisPane::commitRule() {
    const QString name = current();
    const Analysis* old = document()->analysis(name);
    if (!old || !old->isRule())
        return;
    if (!attempt([&] {
            Analysis a = *old;
            a.each = folderPatterns(m_each->text());
            a.units.clear();
            for (const QString& one : m_units->text().split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                const QString output = one.section(QLatin1Char('='), 0, 0).trimmed();
                const QString unit = one.section(QLatin1Char('='), 1).trimmed();
                if (output.isEmpty() || !one.contains(QLatin1Char('=')))
                    throw Error(tr("Write units as “k = s^{-1}; A = V”"));
                if (!unit.isEmpty())
                    a.units[output] = unit;
            }
            a.settings = settingsShown();
            a.manual = !m_auto->isChecked();
            checkRule(*document(), name, a);
            qualifyRule(*document(), name, a);
            const QStringList in = matchingFolders(*document(), datapath::folderOf(name), a.each);
            if (const auto kind = analysisKind(a.kind); kind && kind->complete && !in.isEmpty()) {
                const DataScopeGuard folder(in.first());
                a.settings = kind->complete(*document(), a.settings, false);
            }
            if (!(a == *old))
                document()->applyOperation(OperationPartsSet::one(name, a, tr("change rule")));
        }))
        load(name);
}

bool AnalysisPane::repeatInFolders() {
    finishTyping();
    const Analysis* a = document()->analysis(current());
    if (!a || a->isRule() || !a->rule.isEmpty())
        return false;
    RuleDialog dialog(document(), current(), this);
    QString made;
    if (dialog.exec() != QDialog::Accepted || !attempt([&] { made = dialog.apply(); }))
        return false;
    select(made);
    return true;
}

void AnalysisPane::loadOutputs(const QString& name) {
    const Document& doc = *document();
    const QSignalBlocker quiet(m_outputs);
    m_outputs->setRowCount(0);
    if (doc.analysis(name))
        for (const QString& n : outputsInOrder(doc, name)) {
            const int r = m_outputs->rowCount();
            m_outputs->insertRow(r);
            const auto set = [&](int column, const QString& text, bool edit = false) {
                auto* item = new QTableWidgetItem(text);
                if (!edit)
                    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                item->setData(Qt::UserRole, n);
                item->setToolTip(partReference(n));
                m_outputs->setItem(r, column, item);
                return item;
            };
            set(0, n.mid(name.size() + 1));
            if (const Variable* v = doc.variable(n)) {
                const auto value = doc.variableValue(n);
                auto* item = set(1, value->ok ? variableText(*value, v->kind, v->format)
                                              : value->problem());
                if (!value->ok)
                    item->setForeground(errorTextColor());
                set(2, v->format, true);
            } else if (const Function* f = doc.function(n)) {
                set(1, f->exprs.join(QStringLiteral(", ")));
                set(2, QString());
            } else {
                const auto ds = doc.evaluated(n);
                const QString why = doc.evaluationProblem(n);
                auto* item = set(1, why.isEmpty() ? tr("dataset of %1").arg(ds ? ds->size() : 0) : why);
                if (!why.isEmpty())
                    item->setForeground(errorTextColor());
                set(2, QString());
            }
        }
    m_outputs->verticalHeader()->setDefaultSectionSize(m_outputs->fontMetrics().height() + 6);
    m_outputs->resizeColumnToContents(0);
    m_outputs->resizeColumnToContents(1);
    // (as high as what is in it, to a limit: the rest is the page's)
    m_outputs->setFixedHeight(m_outputs->horizontalHeader()->sizeHint().height() + 4 +
                              std::clamp(m_outputs->rowCount(), 1, 12) *
                                  m_outputs->verticalHeader()->defaultSectionSize());
}

bool AnalysisPane::hasPicture() const {
    const Analysis* a = document()->analysis(current());
    const auto kind = a && !a->isRule() ? analysisKind(a->kind) : nullptr;
    return kind && (kind->picture != AnalysisKind::Picture::None ||
                    kind->field(QStringLiteral("start")));
}

void AnalysisPane::pictureShown() {
    if (m_timer)
        m_timer->start();
}

QString AnalysisPane::curve() const {
    // (of several the first)
    if (document()->analysis(current()))
        for (const QString& n : outputsInOrder(*document(), current()))
            if (document()->function(n))
                return n;
    return {};
}

QStringList AnalysisPane::components() const {
    const Analysis* a = document()->analysis(current());
    const auto kind = a ? analysisKind(a->kind) : nullptr;
    if (!kind || !kind->parameters)
        return {};
    QStringList out;
    QString baseline;
    for (const QString& n : outputsInOrder(*document(), current())) {
        if (!document()->function(n) || n == curve())
            continue;
        const QString call = partReference(n) + QStringLiteral("(x)");
        if (n.endsWith(QLatin1String("/baseline")))
            baseline = QStringLiteral(" + ") + call;
        else
            out << call;
    }
    for (QString& n : out)
        n += baseline;
    return out;
}

std::optional<AnalysisPane::Plot> AnalysisPane::plotted() const {
    const Analysis* a = document()->analysis(current());
    const auto kind = a ? analysisKind(a->kind) : nullptr;
    if (!kind || kind->picture == AnalysisKind::Picture::None)
        return std::nullopt;
    if (kind->picture == AnalysisKind::Picture::Bars) {
        const QString bins = current() + QStringLiteral("/bins"),
                      values = current() + QStringLiteral("/values");
        QVariantList edges;
        pySequence(a->settings.value(QStringLiteral("edges")), &edges);
        if (edges.isEmpty() && !a->settings.value(QStringLiteral("log")).toBool())
            return Plot{QStringLiteral("bar"),
                        {{QStringLiteral("posn"), bins},
                         {QStringLiteral("lengths"), QVariantList{values}},
                         {QStringLiteral("barfill"), 1.0},
                         {QStringLiteral("groupfill"), 1.0}}};
        // (bars are all of one width: these as lines from edge to edge)
        return Plot{QStringLiteral("xy"),
                    {{QStringLiteral("xData"), bins},
                     {QStringLiteral("yData"), values},
                     {QStringLiteral("marker"), QStringLiteral("none")},
                     {QStringLiteral("PlotLine/hide"), true}}};
    }
    QList<std::pair<QString, QVariant>> out{
        {QStringLiteral("xData"), current() + QStringLiteral("/x")},
        {QStringLiteral("yData"), current() + QStringLiteral("/y")}};
    if (kind->picture == AnalysisKind::Picture::PointsOverData)
        out.emplace_back(QStringLiteral("PlotLine/hide"), true);
    else
        out.emplace_back(QStringLiteral("marker"), QStringLiteral("none"));
    return Plot{QStringLiteral("xy"), out};
}

QVariantMap AnalysisPane::settingsShown() const {
    const Analysis* a = document()->analysis(current());
    if (!a)
        return {};
    QVariantMap out = a->settings;
    if (m_fields)
        out.insert(m_fields->values());
    if (!m_params->isVisibleTo(this) || !out.contains(QStringLiteral("start")))
        return out;
    const auto kind = analysisKind(a->kind);
    const bool findsStarts = kind && kind->parameters;
    QVariantMap start, lower, upper;
    QVariantList fixed;
    for (int r = 0; r < m_params->rowCount(); ++r) {
        const QString n = m_params->item(r, 0)->text();
        // (a number, or an expression)
        const auto given = [&](int column) -> std::optional<QVariant> {
            const QString text = m_params->item(r, column)->text().trimmed();
            double v = 0;
            if (text.isEmpty() || (column == 1 && findsStarts &&
                                   (text == tr("Auto") ||
                                    !text.compare(QLatin1String("auto"), Qt::CaseInsensitive))))
                return std::nullopt;
            return plainNumber(text, &v) ? QVariant(v) : QVariant(text);
        };
        if (const auto v = given(1))
            start[n] = *v;
        else if (!findsStarts || m_params->item(r, 2)->checkState() == Qt::Checked)
            throw Error(tr("“%1” needs a value to start from").arg(n));
        if (const auto v = given(3))
            lower[n] = *v;
        if (const auto v = given(4))
            upper[n] = *v;
        if (m_params->item(r, 2)->checkState() == Qt::Checked)
            fixed << n;
    }
    out[QStringLiteral("start")] = start;
    out[QStringLiteral("lower")] = lower;
    out[QStringLiteral("upper")] = upper;
    out[QStringLiteral("fixed")] = fixed;
    return out;
}

void AnalysisPane::commit() {
    const QString name = current();
    const Analysis* old = document()->analysis(name);
    if (!old || !old->rule.isEmpty())
        return;
    if (old->isRule())
        return commitRule();
    if (!attempt([&] {
            Analysis a = *old;
            a.settings = settingsShown();
            const DataScopeGuard folder(datapath::folderOf(name));
            Part named = a;
            qualifyPart(*document(), named, expressionDataScope());
            a = std::get<Analysis>(named);
            const auto kind = analysisKind(a.kind);
            if (kind && kind->complete)
                a.settings = kind->complete(*document(), a.settings, false);
            a.manual = !m_auto->isChecked();
            if (!a.manual) {
                if (kind && !kind->keeps) { // (else they may not be there again)
                    a.results.reset();
                    a.inputs.clear();
                }
            } else if (!old->manual) {
                // (what it gives now is kept)
                const Document::AnalysisRun run = isUserKind(a.kind)
                                                      ? document()->resultToSave(name)
                                                      : document()->runAnalysis(name);
                if (!run.result)
                    throw Error(document()->analysisResult(name)->problem());
                if (run.result->ok) {
                    a.results = run.result;
                    a.inputs = run.inputs;
                }
            }
            if (!(a == *old))
                document()->applyOperation(OperationPartsSet::one(name, a));
        }))
        load(name);
}

void AnalysisPane::commitFormat(int row) {
    const QString name = current();
    const Analysis* old = document()->analysis(name);
    if (!old || !m_outputs->item(row, 2))
        return;
    // (of what a rule made: for all of them)
    const QString owner = old->rule.isEmpty() ? name : old->rule;
    old = document()->analysis(owner);
    if (!old)
        return;
    const QString n = m_outputs->item(row, 2)->data(Qt::UserRole).toString();
    const QString format = m_outputs->item(row, 2)->text().trimmed();
    if (!document()->variable(n))
        return;
    attempt([&] {
        Analysis a = *old;
        const QString output = n.mid(name.size() + 1);
        if (format.isEmpty())
            a.formats.remove(output);
        else
            a.formats[output] = format;
        if (!(a == *old))
            document()->applyOperation(OperationPartsSet::one(owner, a));
    });
}

namespace {

// Operation `name`, or those a rule made
QStringList operationsOf(const Document& doc, const QString& name) {
    if (!doc.analysis(name)->isRule())
        return {name};
    QStringList out;
    for (const RuleMember& m : ruleMembers(doc, name))
        if (m.problem.isEmpty() && doc.analysis(m.path))
            out << m.path;
    return out;
}

} // namespace

bool AnalysisPane::maySelfCalculate() {
    // (then the window waits for it after each change: tried first, where it
    // can be cancelled)
    const QString name = current();
    if (!document()->analysis(name))
        return false;
    const QStringList runs = operationsOf(*document(), name);
    const std::unique_ptr<Document> copy = document()->snapshot();
    qint64 took = 0;
    if (!runInBackground(this, tr("Calculating %1…").arg(name), 0,
                         [&](const std::atomic<bool>&, std::atomic<int>&) {
                             QElapsedTimer time;
                             time.start();
                             for (const QString& n : runs)
                                 copy->runAnalysis(n);
                             took = time.elapsed();
                         }))
        return false;
    if (took <= m_longest)
        return true;
    return QMessageBox::question(
               this, tr("Calculate automatically"),
               tr("Calculating %1 took %2 s. The window waits as long whenever something it uses "
                  "changes. Calculate it automatically all the same?")
                   .arg(name, QString::number(double(took) / 1000, 'f', 1)),
               QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

AnalysisPane::Outcome AnalysisPane::calculate() {
    const QString name = current();
    if (!document()->analysis(name))
        return Outcome::Failed;
    const QStringList names = operationsOf(*document(), name);
    const bool rule = document()->analysis(name)->isRule();
    std::vector<Document::AnalysisRun> runs(size_t(names.size()));
    const std::unique_ptr<Document> copy = document()->snapshot();
    copy->letPluginsRun();
    QElapsedTimer time;
    time.start();
    const quint64 changeset = document()->changeset();
    if (!runInBackground(this, tr("Calculating %1…").arg(name), rule ? int(names.size()) : 0,
                         [&](const std::atomic<bool>& stop, std::atomic<int>& done) {
                             for (qsizetype i = 0; i < names.size() && !stop; ++i) {
                                 runs[size_t(i)] = copy->runAnalysis(names[i]);
                                 ++done;
                             }
                         }))
        return Outcome::Cancelled;
    QStringList failed;
    const bool done = attempt([&] {
        // (the window is responsive meanwhile, but not to be edited)
        if (document()->changeset() != changeset)
            throw Error(tr("The document was changed meanwhile: calculate again"));
        if (!rule && !runs.front().result->ok)
            throw Error(runs.front().result->problem());
        if (m_runner && time.elapsed() <= m_runner->longest())
            for (const QString& n : names)
                document()->setWaitsForRun(n, false);
        document()->applyBatch(tr("calculate"), [&] {
            for (qsizetype i = 0; i < names.size(); ++i) {
                const Document::AnalysisRun& run = runs[size_t(i)];
                if (!run.result || !run.result->ok)
                    failed << QStringLiteral("%1: %2").arg(
                        names[i], run.result ? run.result->problem() : QString());
                // (one that fails is left as it was; the others do not need it)
                else
                    document()->applyOperation(analysisResultOperation(*document(), names[i], run));
            }
        });
    });
    if (done && !failed.isEmpty()) {
        showProblem(failed.join(QLatin1Char('\n')));
        return Outcome::Failed;
    }
    return done ? Outcome::Done : Outcome::Failed;
}

QString AnalysisPane::create() { return addOperation(QStringLiteral("Statistics")); }

QString AnalysisPane::addOperation(const QString& kindName, const QVariantMap& settings) {
    finishTyping();
    QString made;
    if (!attempt([&] {
            auto kind = analysisKind(kindName);
            if (!kind && isUserKind(kindName)) {
                if (!runInBackground(this, tr("Loading the plugin…"), 0,
                                     [&](const std::atomic<bool>&, std::atomic<int>&) {
                                         kind = analysisKind(kindName, true);
                                     }))
                    return;
            }
            if (!kind)
                throw Error(analysisKindProblem(kindName));
            // ("fit", "movingaverage"; of a plugin the operation's own name)
            QString stem;
            for (const QChar c : kindName.section(QLatin1Char(':'), -1).toLower())
                if (c.isLetterOrNumber() && c.unicode() < 128)
                    stem += c;
            if (!partNameProblem(stem).isEmpty())
                stem = QStringLiteral("operation");
            const QString name = newName(stem + QLatin1Char('1'));
            CommandInterface ci(*document());
            // (names from the top, as those of its folder: a copy of this follows)
            QVariantMap named = settings;
            for (QVariant& v : named)
                if (const QString n = v.toString();
                    v.typeId() == QMetaType::QString && document()->nameTaken(n))
                    v = datapath::reference(n, newFolder());
            ci.AddOperation(name, kindName, named);
            made = name;
        }))
        return {};
    select(made);
    return made;
}

void AnalysisPane::copy(const QString& name, const QString& copy) {
    if (document()->analysis(name))
        document()->applyOperation(copyDataOperation(*document(), name, copy));
    else
        throw Error(tr("It cannot be copied here"));
}

void AnalysisPane::remove(const QString& name) {
    if (document()->analysis(name))
        document()->applyOperation(removeDataOperation(*document(), {name}));
    else
        throw Error(tr("Its datasets are deleted in the Sheets mode"));
}

bool AnalysisPane::canChange(const QString& name) const {
    const Analysis* a = document()->analysis(name);
    return !a || a->rule.isEmpty();
}

void AnalysisPane::rename(const QString& from, const QString& to) {
    renamePart(*document(), from, to);
}

void AnalysisPane::resizeEvent(QResizeEvent* event) {
    PartsPane::resizeEvent(event);
    m_timer->start();
}

const QImage& AnalysisPane::preview() {
    if (m_timer->isActive() || m_undrawn) {
        m_timer->stop();
        m_undrawn = false;
        drawPreview();
    }
    m_drawing->finish();
    return m_image;
}

void AnalysisPane::drawPreview() {
    // the data and the fitted function or curve, as the page would draw them
    m_drawing->cancel();
    const Analysis* a = document()->analysis(current());
    const auto curve = plotted();
    if (!a || (!curve && !a->settings.contains(QStringLiteral("start"))) ||
        !document()->analysisResult(current())->ok) {
        m_image = {};
        m_picture->clear();
        return;
    }
    const std::shared_ptr<Document> doc = document()->snapshot();
    const double ratio = devicePixelRatioF();
    const QColor paper = uiColor(QStringLiteral("page"));
    try {
        while (!doc->root()->children().empty())
            doc->applyOperation(std::make_unique<OperationWidgetDelete>(
                doc->root()->children().back()->path()));
        CommandInterface ci(*doc);
        const QSize size = m_picture->size().expandedTo(QSize(120, 90));
        ci.Add(QStringLiteral("page"), {{QStringLiteral("name"), QStringLiteral("p")}});
        ci.To(QStringLiteral("/p"));
        ci.Set(QStringLiteral("width"), QStringLiteral("%1cm").arg(size.width() / 37.8));
        ci.Set(QStringLiteral("height"), QStringLiteral("%1cm").arg(size.height() / 37.8));
        ci.Add(QStringLiteral("graph"), {{QStringLiteral("name"), QStringLiteral("g")}});
        ci.To(QStringLiteral("g"));
        const auto kind = analysisKind(a->kind);
        const bool peaks = kind && kind->picture == AnalysisKind::Picture::PointsOverData;
        const bool over = kind && (kind->picture == AnalysisKind::Picture::LineOverData || peaks);
        if (!curve || over) {
            KwArgs points{{QStringLiteral("xData"), a->settings.value(QStringLiteral("x"))},
                          {QStringLiteral("yData"), a->settings.value(QStringLiteral("y"))}};
            if (peaks)
                points << qMakePair(QStringLiteral("marker"), QVariant(QStringLiteral("none")));
            else
                points << qMakePair(QStringLiteral("PlotLine/hide"), QVariant(true));
            ci.Add(QStringLiteral("xy"), points);
        }
        if (curve) {
            KwArgs args;
            for (const auto& [key, value] : curve->settings)
                args << qMakePair(key, value);
            ci.Add(curve->widget, args);
        } else {
            const QString model = partReference(current()) + QStringLiteral(".model");
            const QStringList parts = components();
            const int steps = parts.isEmpty() ? 50 : kPeakSteps;
            for (const QString& part : parts)
                ci.Add(QStringLiteral("function"),
                       {{QStringLiteral("function"), part},
                        {QStringLiteral("steps"), steps},
                        {QStringLiteral("Line/style"), QStringLiteral("dashed")}});
            ci.Add(QStringLiteral("function"), {{QStringLiteral("function"), model},
                                                 {QStringLiteral("steps"), steps}});
        }
    } catch (const Error& e) {
        m_image = {};
        m_picture->setText(e.message());
        return;
    }
    const QString name = current();
    if (!m_drawing->start([this, doc, ratio, paper, name](const std::atomic<bool>& cancel) {
            render::RenderOptions options;
            options.cancel = &cancel;
            QImage image;
            QString problem;
            try {
                const render::RenderResult r =
                    render::renderPage(*doc, *render::pages(*doc).front(), options);
                image = render::renderImage(r.list, 96 * ratio, paper);
                image.setDevicePixelRatio(ratio);
                problem = r.error;
            } catch (const Error& e) {
                problem = e.message();
            }
            return [this, image, problem, name] {
                m_image = image;
                m_drawn = name;
                if (image.isNull())
                    m_picture->setText(problem);
                else
                    m_picture->setPixmap(QPixmap::fromImage(image));
            };
        }) &&
        m_drawn != name) {
        // (not the picture of another meanwhile)
        m_image = {};
        m_picture->setText(tr("Drawing…"));
    }
}

} // namespace feusz::app
