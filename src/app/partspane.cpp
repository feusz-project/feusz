// SPDX-License-Identifier: GPL-3.0-or-later
#include "partspane.h"
#include "icons.h"

#include "definitionsdialog.h"
#include "pageview.h"
#include "teardown.h"
#include "uicolors.h"

#include "core/analysis.h"
#include "core/datapath.h"
#include "core/datatree.h"
#include "core/datasetrename.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QFontDatabase>
#include <QHash>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <map>

namespace feusz::app {

namespace {

constexpr int NameRole = Qt::UserRole;
constexpr int FolderRole = Qt::UserRole + 1;
constexpr int TargetRole = Qt::UserRole + 2; // of a usage: a name, not a path

void forEachItem(QTreeWidgetItem* parent, const std::function<void(QTreeWidgetItem*)>& fn) {
    for (int i = 0; i < parent->childCount(); ++i) {
        fn(parent->child(i));
        forEachItem(parent->child(i), fn);
    }
}

QLabel* heading(const QString& text, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    QFont f = l->font();
    f.setBold(true);
    l->setFont(f);
    return l;
}

} // namespace

void PartsPane::fitRows(QListWidget* list) {
    const int row = std::max(list->sizeHintForRow(0), list->fontMetrics().height() + 2);
    list->setFixedHeight(std::clamp(list->count(), 1, 6) * row + 2 * list->frameWidth() + 2);
    list->setVisible(list->count() > 0);
}

QListWidgetItem* PartsPane::addUsed(QListWidget* to, const QString& text, const QString& path,
                                    const QString& name) {
    auto* item = new QListWidgetItem(text, to);
    if (!path.isEmpty())
        item->setData(NameRole, path);
    if (!name.isEmpty())
        item->setData(TargetRole, name);
    item->setToolTip(path.isEmpty() ? text : path);
    return item;
}

QString PartsPane::usedPath(const QListWidgetItem* item) { return item->data(NameRole).toString(); }
QString PartsPane::usedName(const QListWidgetItem* item) {
    return item->data(TargetRole).toString();
}

PartsPane::PartsPane(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc) {
    // (its size must not make the page's place wider while it is not shown)
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto* split = m_split = new QSplitter(Qt::Horizontal, this);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(split);

    // the list
    auto* left = new QWidget(split);
    auto* ll = new QVBoxLayout(left);
    ll->setContentsMargins(4, 4, 4, 4);
    // (what is done to the list, over it: in the same place in each mode)
    auto* buttons = new QHBoxLayout;
    m_new = new QPushButton(tr("New"), left);
    m_new->setObjectName(QStringLiteral("NewPart"));
    m_duplicate = new QPushButton(tr("Duplicate"), left);
    m_duplicate->setObjectName(QStringLiteral("DuplicatePart"));
    m_remove = new QPushButton(tr("Delete"), left);
    m_remove->setObjectName(QStringLiteral("DeletePart"));
    m_more = new QToolButton(left);
    m_more->setObjectName(QStringLiteral("MoreParts"));
    m_more->setAutoRaise(true);
    m_more->setText(QStringLiteral("⋯"));
    m_more->setPopupMode(QToolButton::InstantPopup);
    m_more->setStyleSheet(QStringLiteral("QToolButton::menu-indicator{image:none}"));
    m_more->setToolTip(tr("What else can be made here, and files"));
    m_more->setAccessibleName(tr("More"));
    m_more->hide();
    for (QWidget* b : std::initializer_list<QWidget*>{m_new, m_more, m_duplicate, m_remove})
        buttons->addWidget(b);
    ll->addLayout(buttons);
    m_filter = new QLineEdit(left);
    m_filter->setPlaceholderText(tr("Filter"));
    m_filter->setClearButtonEnabled(true);
    ll->addWidget(m_filter);
    m_list = new QTreeWidget(left);
    m_list->setObjectName(QStringLiteral("PartList"));
    m_list->setHeaderLabels({tr("Name"), tr("Value")});
    m_list->setUniformRowHeights(true);
    m_list->header()->setStretchLastSection(true);
    ll->addWidget(m_list, 1);

    // the editor
    auto* scroll = new QScrollArea(split);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* middle = new QWidget(scroll);
    auto* ml = new QVBoxLayout(middle);
    m_empty = new QLabel(middle);
    m_empty->setWordWrap(true);
    m_empty->setText(tr("Nothing is chosen. “New” makes one."));
    ml->addWidget(m_empty);
    m_editor = new QWidget(middle);
    m_editorLayout = new QVBoxLayout(m_editor);
    m_editorLayout->setContentsMargins(0, 0, 0, 0);
    m_form = new QFormLayout;
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_name = new QLineEdit(m_editor);
    m_name->setObjectName(QStringLiteral("PartName"));
    m_name->setToolTip(tr("Its name in expressions. In a folder: “fit/a”, written fit.a"));
    m_form->addRow(tr("Name"), m_name);
    // (made by an operation: changed there)
    m_madeBy = new QPushButton(m_editor);
    m_madeBy->setObjectName(QStringLiteral("PartMadeBy"));
    m_editorLayout->addWidget(m_madeBy, 0, Qt::AlignLeft);
    connect(m_madeBy, &QPushButton::clicked, this,
            [this] { emit nameRequested(madeBy(*m_doc, m_current)); });
    m_editorLayout->addLayout(m_form);
    ml->addWidget(m_editor);
    // what is told of a name expressions know by themselves
    m_builtIn = new QWidget(middle);
    m_builtIn->setObjectName(QStringLiteral("BuiltInName"));
    auto* bl = new QVBoxLayout(m_builtIn);
    bl->setContentsMargins(0, 0, 0, 0);
    m_builtInCall = new QLabel(m_builtIn);
    m_builtInCall->setObjectName(QStringLiteral("BuiltInCall"));
    m_builtInCall->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_builtInText = new QLabel(m_builtIn);
    m_builtInText->setObjectName(QStringLiteral("BuiltInText"));
    for (QLabel* l : {m_builtInCall, m_builtInText}) {
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        bl->addWidget(l);
    }
    m_builtInHelp = new QPlainTextEdit(m_builtIn);
    m_builtInHelp->setObjectName(QStringLiteral("BuiltInHelp"));
    m_builtInHelp->setReadOnly(true);
    m_builtInHelp->setFont(m_builtInCall->font());
    m_builtInHelp->setMinimumHeight(300);
    bl->addWidget(m_builtInHelp, 1);
    ml->addWidget(m_builtIn, 1);
    m_problem = new QLabel(middle);
    m_problem->setObjectName(QStringLiteral("PartProblem"));
    m_problem->setWordWrap(true);
    m_problem->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ml->addWidget(m_problem);
    ml->addStretch(1);
    scroll->setWidget(middle);

    // what it gives, and its uses
    // (scrolled where it is low, as with the console shown: the page is not
    // squeezed for the lists)
    auto* rightScroll = new QScrollArea(split);
    rightScroll->setObjectName(QStringLiteral("PartGives"));
    rightScroll->setWidgetResizable(true);
    rightScroll->setFrameShape(QFrame::NoFrame);
    rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* right = new QWidget(rightScroll);
    auto* rl = new QVBoxLayout(right);
    rl->setContentsMargins(4, 4, 4, 4);
    // (the page it is seen on, or it alone)
    m_pictureSwitch = new QWidget(right);
    auto* switchRow = new QHBoxLayout(m_pictureSwitch);
    switchRow->setContentsMargins(0, 0, 0, 0);
    m_switchFrame = new QFrame(m_pictureSwitch);
    m_switchFrame->setObjectName(QStringLiteral("PictureSwitch"));
    m_switchFrame->setAccessibleName(tr("What is shown here"));
    m_switchFrame->setStyleSheet(choiceStyle(m_switchFrame->objectName()));
    auto* sl = new QHBoxLayout(m_switchFrame);
    sl->setContentsMargins(1, 1, 1, 1);
    sl->setSpacing(2);
    auto* which = new QButtonGroup(this);
    const auto choice = [&](const char* name, const QString& text, const QString& tip, bool page) {
        auto* b = new QToolButton(m_switchFrame);
        b->setObjectName(QLatin1String(name));
        b->setText(text);
        b->setToolTip(tip);
        b->setCheckable(true);
        b->setAutoRaise(true);
        which->addButton(b);
        sl->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, page] { setShowsPage(page); });
        return b;
    };
    m_showPicture = choice("ShowPreview", tr("Preview"), tr("It alone"), false);
    m_showPage = choice("ShowPage", tr("Page"), tr("The page: what uses it is framed"), true);
    switchRow->addWidget(m_switchFrame);
    switchRow->addStretch(1);
    rl->addWidget(m_pictureSwitch);
    m_pictureSwitch->hide();
    m_pageTitle = new QLabel(right);
    m_pageTitle->setWordWrap(true);
    rl->addWidget(m_pageTitle);
    // (its own least height: PageView sets its minimum by the page)
    auto* pageArea = new QWidget(right);
    pageArea->setObjectName(QStringLiteral("PartPageArea"));
    pageArea->setMinimumHeight(150);
    m_pageLayout = new QVBoxLayout(pageArea);
    m_pageLayout->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(pageArea, 3);
    m_previewLayout = new QVBoxLayout;
    rl->addLayout(m_previewLayout);
    m_inputsTitle = heading(QString(), right);
    rl->addWidget(m_inputsTitle);
    m_inputs = new QListWidget(right);
    m_inputs->setObjectName(QStringLiteral("PartInputs"));
    rl->addWidget(m_inputs);
    m_usagesTitle = heading(QString(), right);
    rl->addWidget(m_usagesTitle);
    m_usages = new QListWidget(right);
    m_usages->setObjectName(QStringLiteral("PartUsages"));
    rl->addWidget(m_usages);

    rightScroll->setWidget(right);

    split->addWidget(left);
    split->addWidget(scroll);
    split->addWidget(rightScroll);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    split->setStretchFactor(2, 2);
    split->setChildrenCollapsible(false);
    middle->setMinimumWidth(300);
    scroll->setMinimumWidth(200);
    rightScroll->setMinimumWidth(200);
    resetLayout();

    connect(m_new, &QPushButton::clicked, this, [this] {
        if (!m_new->menu())
            addNew();
    });
    connect(m_duplicate, &QPushButton::clicked, this, &PartsPane::duplicateCurrent);
    connect(m_remove, &QPushButton::clicked, this, &PartsPane::removeCurrent);
    auto* del = new QAction(m_list);
    del->setShortcut(QKeySequence::Delete);
    del->setShortcutContext(Qt::WidgetShortcut);
    m_list->addAction(del);
    connect(del, &QAction::triggered, this, &PartsPane::removeCurrent);
    connect(m_filter, &QLineEdit::textChanged, this, &PartsPane::rebuildList);
    connect(m_name, &QLineEdit::editingFinished, this, [this] { renameCurrent(m_name->text()); });
    connect(m_list, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (m_updating || !item)
            return;
        if (!item->data(0, NameRole).isValid()) {
            // (a folder: what is new goes there)
            if (const QString f = item->data(0, FolderRole).toString();
                !f.startsWith(QLatin1Char('\n')))
                m_folder = f;
            return;
        }
        choose(item->data(0, NameRole).toString());
        loadCurrent();
    });
    connect(m_list, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* i) {
        if (m_updating)
            return;
        if (const QString f = i->data(0, FolderRole).toString(); !m_collapsed.contains(f))
            m_collapsed << f;
    });
    connect(m_list, &QTreeWidget::itemExpanded, this,
            [this](QTreeWidgetItem* i) {
                if (!m_updating) // (not opened by the filter)
                    m_collapsed.removeAll(i->data(0, FolderRole).toString());
                // (the names in it were not counted while it was closed)
                const int width = m_list->columnWidth(0);
                m_list->resizeColumnToContents(0);
                if (m_list->columnWidth(0) < width)
                    m_list->setColumnWidth(0, width);
            });
    const auto go = [this](QListWidgetItem* item) {
        if (const QString path = usedPath(item); !path.isEmpty())
            emit widgetRequested(path);
        else if (const QString name = usedName(item); !name.isEmpty())
            emit nameRequested(name);
    };
    connect(m_inputs, &QListWidget::itemClicked, this, go);
    connect(m_usages, &QListWidget::itemClicked, this, go);
    connect(m_doc, &Document::changed, this, &PartsPane::documentChanged);
    connect(m_doc, &Document::trustChanged, this, &PartsPane::documentChanged);
}

PartsPane::~PartsPane() { disconnectChildren(this); }

QString PartsPane::problem() const { return m_problem->text(); }

void PartsPane::setProblem(const QString& why) {
    m_refused = why;
    showProblem(why);
}

QMenu* PartsPane::newMenu() {
    if (!m_new->menu())
        m_new->setMenu(new QMenu(m_new));
    return m_new->menu();
}

QMenu* PartsPane::moreMenu() {
    if (!m_more->menu()) {
        m_more->setMenu(new QMenu(m_more));
        m_more->menu()->setObjectName(QStringLiteral("MorePartsMenu"));
        m_more->menu()->setToolTipsVisible(true);
        m_more->show();
        // (the list is as wide as its buttons need)
        m_more->parentWidget()->layout()->activate();
        resetLayout();
    }
    return m_more->menu();
}

void PartsPane::addFileActions(const QList<DefinitionItem::Kind>& kinds) {
    if (!moreMenu()->isEmpty())
        moreMenu()->addSeparator();
    QAction* in = moreMenu()->addAction(tr("Import from a file…"), this, [this, kinds] {
        finishTyping();
        const QString f = QFileDialog::getOpenFileName(this, tr("Import definitions"), {},
                                                       DefinitionsDialog::filter());
        if (f.isEmpty())
            return;
        DefinitionsDialog d(m_doc, kinds, this);
        if (const QString e = d.load(f); !e.isEmpty()) {
            QMessageBox::warning(this, tr("Error - Feusz"),
                                 tr("Unable to load '%1'\n\n%2").arg(f, e));
            return;
        }
        if (d.exec() != QDialog::Accepted)
            return;
        emit message(tr("%n definition(s) imported (undo takes them back).", nullptr, d.taken()));
        selectTaken(d.first());
    });
    in->setObjectName(QStringLiteral("ImportDefinitions"));
    in->setToolTip(tr("Variables, functions and colors of another document of Feusz or Veusz"));
    QAction* out = moreMenu()->addAction(tr("Save all to a file…"), this, [this] {
        finishTyping();
        const QString f = QFileDialog::getSaveFileName(
            this, tr("Save definitions"), {}, tr("Feusz document (*.fsz)"));
        if (f.isEmpty())
            return;
        if (isVeuszFileName(f)) {
            QMessageBox::warning(this, tr("Save definitions"),
                                 tr("Choose a supported document extension (%1).")
                                     .arg(QStringLiteral("fsz")));
            return;
        }
        QSaveFile file(f);
        if (!file.open(QIODevice::WriteOnly) ||
            file.write(definitionsFileText(*m_doc).toUtf8()) < 0 ||
            !file.commit()) {
            QMessageBox::critical(this, tr("Error - Feusz"),
                                  tr("Unable to save '%1'\n\n%2").arg(f, file.errorString()));
            return;
        }
        emit message(tr("The document's variables, functions and colors were saved."));
    });
    out->setObjectName(QStringLiteral("SaveDefinitions"));
    out->setToolTip(tr("This document's variables, functions, imports and colors, for others"));
}

QStringList PartsPane::names() const {
    QStringList out;
    forEachItem(m_list->invisibleRootItem(), [&](QTreeWidgetItem* i) {
        if (i->data(0, NameRole).isValid() && !isBuiltIn(i->data(0, NameRole).toString()))
            out << i->data(0, NameRole).toString();
    });
    return out;
}

void PartsPane::documentChanged() {
    // (values are computed to be shown: not for a mode that is not)
    m_dirty = true;
    if (isVisible())
        refresh();
}

void PartsPane::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (m_listBuiltIns == BuiltIns::Wanted) {
        m_listBuiltIns = BuiltIns::Listed;
        m_dirty = true;
    }
    if (m_dirty)
        refresh();
    else
        updatePage();
}

void PartsPane::setPicture(QWidget* picture) {
    m_picture = picture;
    m_pageLayout->addWidget(picture, 1);
    m_pictureSwitch->show();
}

bool PartsPane::showsPage() const {
    if (!m_picture || m_current.isEmpty() || !hasPicture())
        return true;
    return m_pageChosen.value_or(m_added == m_current);
}

void PartsPane::setShowsPage(bool page) {
    m_pageChosen = page;
    updatePage();
}

void PartsPane::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() != QEvent::PaletteChange || !m_switchFrame)
        return;
    if (const QString style = choiceStyle(m_switchFrame->objectName());
        style != m_switchFrame->styleSheet())
        m_switchFrame->setStyleSheet(style);
}

void PartsPane::showAdded() {
    m_added = m_current;
    updatePage();
}

void PartsPane::setPictureOption(QWidget* option) {
    m_pictureOption = option;
    m_pictureSwitch->layout()->addWidget(option);
}

void PartsPane::setPage(const QString& page, const QString& target) {
    m_pagePath = page;
    m_target = target;
    updatePage();
}

void PartsPane::updatePage() {
    if (!isVisible())
        return;
    const bool page = showsPage();
    if (m_added != m_current)
        m_added.clear();
    (page ? m_showPage : m_showPicture)->setChecked(true);
    m_showPicture->setEnabled(!m_current.isEmpty() && hasPicture());
    if (m_pictureOption)
        m_pictureOption->setVisible(!page);
    if (page && !m_page) {
        m_page = new PageView(m_doc, this);
        m_page->setObjectName(QStringLiteral("PartPage"));
        m_page->setMinimumSize(120, 150);
        m_page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        m_pageLayout->insertWidget(0, m_page, 1);
        connect(m_page, &PageView::widgetClicked, this,
                [this](const QString& path) { emit widgetRequested(path); });
    }
    if (m_picture && m_picture->isHidden() == !page) {
        m_picture->setVisible(!page);
        if (!page)
            pictureShown();
    }
    if (m_page)
        m_page->setVisible(page);
    m_pageTitle->setVisible(page);
    if (!page)
        return;
    // the page chosen, or the first that shows it if that one does not
    const auto on = [](const QString& widget, const QString& in) {
        return !in.isEmpty() && (widget + QLatin1Char('/')).startsWith(in + QLatin1Char('/'));
    };
    QString shown = m_pagePath;
    if (!m_usedIn.isEmpty() && std::none_of(m_usedIn.begin(), m_usedIn.end(),
                                            [&](const QString& w) { return on(w, shown); }))
        shown = m_usedIn.first().section(QLatin1Char('/'), 0, 1);
    m_page->setPagePath(shown);
    m_page->setPreview(m_usedIn, m_target);
    m_pageTitle->setText(shown.isEmpty()      ? tr("No page yet")
                         : m_current.isEmpty() || isBuiltIn(m_current) || !tellsUses(m_current)
                             ? shown.mid(1)
                         : m_usedIn.isEmpty()  ? tr("%1 (it is not on it)").arg(shown.mid(1))
                                               : shown.mid(1));
}

void PartsPane::refresh() {
    m_dirty = false;
    rebuildList();
    loadCurrent();
}

void PartsPane::listBuiltIns(bool functions) {
    m_listBuiltIns = BuiltIns::Wanted;
    m_builtInFunctions = functions;
    collapseAtFirst(tr("Built-in"));
}

QTreeWidgetItem* PartsPane::builtInItem(const QString& filter) {
    ExpressionEvaluator* evaluator = expressionEvaluator();
    if (m_listBuiltIns != BuiltIns::Listed || !evaluator)
        return nullptr;
    const auto& all = evaluator->builtInNames();
    if (m_allBuiltIns.isEmpty())
        for (const auto& b : all)
            if (b.function == m_builtInFunctions)
                m_allBuiltIns << b.name;
    // (the document's own go before them)
    QSet<QString> taken;
    const auto take = [&](const QString& name) {
        if (m_allBuiltIns.contains(name))
            taken << name;
    };
    for (const auto& kv : m_doc->datasetsByName())
        take(kv.first);
    for (const auto& kv : m_doc->parts())
        take(kv.first);
    for (const auto& [name, value] : m_doc->customs(CustomKind::Definition))
        take(definitionName(name));
    // (many: made again only for another list)
    const QColor faint = palette().color(QPalette::Disabled, QPalette::Text);
    QStringList key(taken.begin(), taken.end());
    key.sort();
    key << filter << (m_doc->isTrusted() ? QStringLiteral("trusted") : faint.name());
    if (key == m_builtInKey)
        return m_builtInGroup.release();
    m_builtInKey = key;
    m_builtIns = m_allBuiltIns;
    m_builtIns.subtract(taken);
    auto group = std::make_unique<QTreeWidgetItem>(QStringList{tr("Built-in")});
    group->setData(0, FolderRole, QLatin1Char('\n') + group->text(0));
    for (const auto& b : all) {
        const QString& told = b.value.isEmpty() ? b.summary : b.value;
        if (!m_builtIns.contains(b.name) || (!filter.isEmpty() &&
                                             !b.name.contains(filter, Qt::CaseInsensitive) &&
                                             !told.contains(filter, Qt::CaseInsensitive)))
            continue;
        auto* item = new QTreeWidgetItem(group.get(), {b.name, told});
        item->setData(0, NameRole, b.name);
        item->setToolTip(0, b.signature.isEmpty() ? b.name : b.signature);
        item->setToolTip(1, told);
        if (!b.untrusted && !m_doc->isTrusted())
            for (int c : {0, 1})
                item->setForeground(c, faint);
    }
    return group->childCount() ? group.release() : nullptr;
}

void PartsPane::loadBuiltIn() {
    const bool shown = isBuiltIn(m_current);
    m_builtIn->setVisible(shown);
    if (!shown)
        return;
    for (const auto& b : expressionEvaluator()->builtInNames()) {
        if (b.name != m_current)
            continue;
        m_builtInCall->setText(b.signature);
        m_builtInCall->setVisible(!b.signature.isEmpty());
        QStringList told;
        if (!b.value.isEmpty())
            told << QStringLiteral("%1 = %2").arg(b.name, b.value);
        if (!b.summary.isEmpty())
            told << b.summary;
        if (b.labels)
            told << tr("Only in labels: %{{ … }}%.");
        if (!b.untrusted)
            told << tr("Only in documents that are trusted.");
        m_builtInText->setText(told.join(QStringLiteral("\n\n")));
    }
    const QString help = expressionEvaluator()->builtInHelp(m_current);
    m_builtInHelp->setVisible(!help.isEmpty());
    if (m_builtInHelp->toPlainText() != help)
        m_builtInHelp->setPlainText(help);
}

void PartsPane::rebuildList() {
    const QScopedValueRollback<bool> updating(m_updating, true);
    const int scrolled = m_list->verticalScrollBar()->value();
    const QString filter = m_filter->text().trimmed();
    // (kept while the rest is made again, unless it changes)
    if (m_builtInShown) {
        m_builtInGroup.reset(m_list->takeTopLevelItem(m_list->indexOfTopLevelItem(m_builtInShown)));
        m_builtInShown = nullptr;
    }
    m_list->clear();
    std::map<QString, QTreeWidgetItem*> folders;
    const std::function<QTreeWidgetItem*(const QString&)> folder =
        [&](const QString& path) -> QTreeWidgetItem* {
        if (path.isEmpty())
            return m_list->invisibleRootItem();
        QTreeWidgetItem*& item = folders[path];
        if (!item) {
            QTreeWidgetItem* in = folder(datapath::folderOf(path));
            item = new QTreeWidgetItem(in, {datapath::leafOf(path)});
            item->setData(0, FolderRole, path);
            item->setExpanded(!m_collapsed.contains(path));
        }
        return item;
    };
    std::map<QString, QTreeWidgetItem*> groups;
    bool found = false;
    QTreeWidgetItem* chosen = nullptr;
    // (in the order of the tree of data)
    QList<Row> all = rows();
    QHash<QString, qsizetype> place;
    for (const DataNode& n : dataDescendants(*m_doc, {}))
        place.insert(n.path, place.size());
    std::stable_sort(all.begin(), all.end(), [&](const Row& a, const Row& b) {
        const auto at = [&](const Row& r) {
            return r.group.isEmpty() ? place.value(r.name, place.size()) : place.size();
        };
        return at(a) < at(b);
    });
    for (const Row& r : std::as_const(all)) {
        found = found || r.name == m_current;
        const QString& label = r.label.isEmpty() ? r.name : r.label;
        if (!filter.isEmpty() && !label.contains(filter, Qt::CaseInsensitive) &&
            !r.value.contains(filter, Qt::CaseInsensitive))
            continue;
        QTreeWidgetItem* in = nullptr;
        if (r.group.isEmpty()) {
            in = folder(datapath::folderOf(r.name));
        } else {
            QTreeWidgetItem*& g = groups[r.group];
            if (!g) {
                g = new QTreeWidgetItem(m_list, {r.group});
                g->setData(0, FolderRole, QLatin1Char('\n') + r.group);
                g->setExpanded(!filter.isEmpty() ||
                               !m_collapsed.contains(QLatin1Char('\n') + r.group));
                g->setFirstColumnSpanned(true);
            }
            in = g;
        }
        auto* item = new QTreeWidgetItem(
            in, {r.group.isEmpty() ? datapath::leafOf(label) : label,
                 r.problem.isEmpty() ? r.value : r.problem});
        item->setData(0, NameRole, r.name);
        if (!r.icon.isNull())
            item->setIcon(0, r.icon);
        item->setToolTip(0, r.note.isEmpty() ? label : r.note);
        item->setToolTip(1, item->text(1));
        if (!r.problem.isEmpty())
            item->setForeground(1, errorTextColor());
        if (!r.editable) {
            QFont f = item->font(0);
            f.setItalic(true);
            item->setFont(0, f);
        }
        if (r.name == m_current)
            chosen = item;
    }
    if (QTreeWidgetItem* group = builtInItem(filter)) {
        m_builtInShown = group;
        m_list->addTopLevelItem(group);
        group->setFirstColumnSpanned(true);
        group->setExpanded(!filter.isEmpty() ||
                           !m_collapsed.contains(group->data(0, FolderRole).toString()));
        if (!found && !m_current.isEmpty())
            for (int i = 0; i < group->childCount() && !chosen; ++i)
                if (group->child(i)->data(0, NameRole).toString() == m_current)
                    chosen = group->child(i);
    }
    found = found || isBuiltIn(m_current);
    if (!found)
        m_current.clear();
    if (chosen)
        m_list->setCurrentItem(chosen);
    m_list->resizeColumnToContents(0);
    // (where it was, if the one chosen is in sight there)
    m_list->verticalScrollBar()->setValue(scrolled);
    if (chosen)
        m_list->scrollToItem(chosen);
}

void PartsPane::choose(const QString& name) {
    // (what is still being typed was the other's: load() keeps it only for
    // the same part)
    if (name != m_current)
        for (QLineEdit* e : m_editor->findChildren<QLineEdit*>())
            e->setModified(false);
    m_current = name;
    m_refused.clear();
    if (!name.isEmpty() && !isBuiltIn(name) && name == datapath::canonical(name)) {
        m_folder = datapath::folderOf(name);
        while (!m_folder.isEmpty() && m_doc->analysis(m_folder))
            m_folder = datapath::folderOf(m_folder);
    }
}

QString PartsPane::newFolder() const {
    return isDataFolder(*m_doc, m_folder) && !m_doc->analysis(m_folder) ? m_folder : QString();
}

QString PartsPane::newName(const QString& stem) const {
    return uniquePartName(*m_doc, datapath::joined(newFolder(), stem));
}

void PartsPane::setFolder(const QString& folder) {
    if (m_dirty)
        rebuildList();
    if (!folder.isEmpty() && !datapath::isWithin(m_current, folder)) {
        // (one of its own rather than of a folder in it)
        QString first;
        for (const QString& n : names())
            if (datapath::folderOf(n) == folder) {
                first = n;
                break;
            } else if (first.isEmpty() && datapath::isWithin(n, folder)) {
                first = n;
            }
        if (!first.isEmpty())
            select(first);
    }
    m_folder = folder;
}

bool PartsPane::select(const QString& name) {
    if (m_dirty)
        rebuildList();
    if (!has(name) && !m_filter->text().isEmpty())
        m_filter->clear(); // (it may hide it)
    if (!has(name))
        return false;
    choose(name);
    m_dirty = false;
    rebuildList();
    loadCurrent();
    return true;
}

void PartsPane::loadCurrent() {
    const QScopedValueRollback<bool> updating(m_updating, true);
    m_editor->setVisible(!m_current.isEmpty());
    m_empty->setVisible(m_current.isEmpty());
    const bool builtIn = isBuiltIn(m_current);
    m_duplicate->setEnabled(!m_current.isEmpty() && !builtIn && canCopy(m_current));
    m_remove->setEnabled(!m_current.isEmpty() && !builtIn && canChange(m_current));
    const QString operation = m_current.isEmpty() ? QString() : madeBy(*m_doc, m_current);
    m_madeBy->setVisible(!operation.isEmpty());
    m_madeBy->setText(tr("Made by %1: go there").arg(operation));
    if (!operation.isEmpty())
        m_remove->setEnabled(false);
    m_name->setEnabled(true);
    if (!m_name->hasFocus() || !m_name->isModified())
        m_name->setText(shownName(m_current));
    showProblem({});
    m_form->setRowVisible(m_name, true);
    load(builtIn ? QString() : m_current);
    loadBuiltIn();
    if (!operation.isEmpty() || builtIn || !canChange(m_current))
        m_name->setEnabled(false);
    updateUses();
    emit shown(m_current);
}

void PartsPane::setEmptyText(const QString& text) { m_empty->setText(text); }

void PartsPane::showProblem(const QString& problem) {
    const QString shown = m_refused.isEmpty() ? problem : m_refused;
    m_problem->setText(shown);
    QPalette p = m_problem->palette();
    p.setColor(QPalette::WindowText, errorTextColor());
    m_problem->setPalette(p);
    m_problem->setVisible(!shown.isEmpty());
}

bool PartsPane::attempt(const std::function<void()>& edit) {
    m_refused.clear();
    try {
        edit();
    } catch (const Error& e) {
        m_refused = e.message();
        showProblem(m_refused);
        emit refused(m_refused);
        return false;
    }
    if (isVisible() && m_dirty)
        refresh();
    return true;
}

void PartsPane::resetLayout() { m_split->setSizes({180, 340, 300}); }

void PartsPane::finishTyping() {
    // (a button or a menu may have left the focus in the field)
    QWidget* f = QApplication::focusWidget();
    if (f && m_editor->isAncestorOf(f))
        f->clearFocus();
}

QString PartsPane::addNew() {
    return addMade([this] { return create(); });
}

QString PartsPane::addMade(const std::function<QString()>& make) {
    finishTyping();
    QString made;
    if (!attempt([&] { made = make(); }) || made.isEmpty())
        return {};
    m_dirty = true;
    select(made);
    m_name->setFocus();
    m_name->selectAll();
    return made;
}

void PartsPane::duplicateCurrent() {
    finishTyping();
    if (m_current.isEmpty() || isBuiltIn(m_current) || !canCopy(m_current))
        return;
    const QString made = copyKey(m_current);
    if (!attempt([&] { copy(m_current, made); }))
        return;
    m_dirty = true;
    select(made);
}

void PartsPane::removeCurrent() {
    if (m_current.isEmpty() || isBuiltIn(m_current) || !canChange(m_current))
        return;
    const QString name = m_current;
    const auto places = uses(name).size();
    if (!attempt([&] { remove(name); }))
        return;
    m_dirty = true;
    if (isVisible())
        refresh();
    if (places > 0)
        emit message(tr("“%1” was deleted; %n place(s) used it (undo brings it back).", nullptr,
                        int(places))
                         .arg(shownName(name)));
}

void PartsPane::renameCurrent(const QString& name) {
    const QString to = name.trimmed();
    if (m_current.isEmpty() || to == shownName(m_current) || isBuiltIn(m_current) ||
        !canChange(m_current))
        return;
    const QString from = m_current;
    m_name->setModified(false);
    if (!attempt([&] { rename(from, to); })) {
        m_name->setText(shownName(from));
        return;
    }
    m_dirty = true;
    select(renamedKey(from, to));
}

QString PartsPane::renamedKey(const QString&, const QString& to) const {
    return datapath::canonical(to);
}

QString PartsPane::copyKey(const QString& key) const { return uniquePartName(*m_doc, key); }

std::vector<DatasetReference> PartsPane::uses(const QString& name) const {
    return datasetReferences(*m_doc, name);
}

QStringList PartsPane::inputsOf(const QString& name) const { return partInputs(*m_doc, name); }

void PartsPane::updateUses() {
    m_inputs->clear();
    m_usages->clear();
    m_usedIn.clear();
    const auto told = qScopeGuard([this] {
        for (QListWidget* l : {m_inputs, m_usages})
            fitRows(l);
        m_inputsTitle->setVisible(m_inputs->count() > 0);
        m_inputsTitle->setText(tr("Uses"));
        m_usagesTitle->setVisible(!m_current.isEmpty() && !isBuiltIn(m_current) &&
                                  tellsUses(m_current));
        m_usagesTitle->setText(m_usages->count() ? tr("Used in") : tr("Not used yet"));
        updatePage();
    });
    if (m_current.isEmpty() || isBuiltIn(m_current))
        return;
    for (const QString& n : inputsOf(m_current))
        addUsed(m_inputs, n, {}, n);
    std::vector<DatasetReference> references = uses(m_current);
    // (an operation is used where what it makes is)
    if (m_doc->analysis(m_current))
        for (const QString& n : analysisOutputs(*m_doc, m_current))
            for (DatasetReference& r : datasetReferences(*m_doc, n)) {
                const bool there = std::any_of(references.begin(), references.end(),
                                               [&](const DatasetReference& o) {
                                                   return o.where == r.where && o.what == r.what;
                                               });
                if (!there)
                    references.push_back(std::move(r));
            }
    m_usedIn = listUses(*m_doc, references, m_usages);
}

QStringList PartsPane::listUses(const Document& doc,
                                const std::vector<DatasetReference>& references, QListWidget* to) {
    QStringList widgets;
    for (const DatasetReference& r : references) {
        QListWidgetItem* item = nullptr;
        if (!r.where.startsWith(QLatin1Char('/'))) {
            // ("dataset d", "variable b")
            item = new QListWidgetItem(QStringLiteral("%1 (%2)").arg(r.where, r.what), to);
            item->setData(TargetRole, r.where.section(QLatin1Char(' '), 1));
        } else {
            QString path = r.where;
            while (path.lastIndexOf(QLatin1Char('/')) > 0) {
                path.truncate(path.lastIndexOf(QLatin1Char('/')));
                if (doc.findWidget(path))
                    break;
            }
            const bool widget = doc.findWidget(path) != nullptr;
            const bool styles = r.where.startsWith(QLatin1String("/StyleSheet/"));
            item = new QListWidgetItem(QStringLiteral("%1 — %2").arg(
                                           widget   ? path.section(QLatin1Char('/'), -1)
                                           : styles ? tr("Default styles")
                                                    : tr("Document"),
                                           r.what),
                                       to);
            // (what is no widget cannot be shown on a page)
            if (widget) {
                item->setData(NameRole, path);
                if (!widgets.contains(path))
                    widgets << path;
            }
        }
        item->setToolTip(r.where);
    }
    return widgets;
}

void PartsPane::addInsertButton(QLineEdit* edit) {
    // (a menu of the names there are, in the box itself)
    QAction* a = edit->addAction(style()->standardIcon(QStyle::SP_ArrowDown),
                                 QLineEdit::TrailingPosition);
    a->setToolTip(tr("Insert a dataset or a variable"));
    connect(a, &QAction::triggered, this, [this, edit] {
        QMenu menu(edit);
        QStringList all;
        for (const auto& [name, entry] : m_doc->datasets())
            all << name;
        all += m_doc->partNames();
        all.removeAll(m_current);
        all.sort();
        for (const QString& name : std::as_const(all))
            menu.addAction(name, edit, [edit, name] {
                QString written = partReference(name);
                if (!partNameProblem(name).isEmpty())
                    written = QLatin1Char('`') + name + QLatin1Char('`');
                edit->insert(written);
                edit->setFocus();
            });
        if (all.isEmpty())
            menu.addAction(tr("(there is none yet)"))->setEnabled(false);
        menu.exec(edit->mapToGlobal(QPoint(0, edit->height())));
    });
}

} // namespace feusz::app
