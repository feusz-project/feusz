// SPDX-License-Identifier: GPL-3.0-or-later
#include "datapane.h"

#include "databrowser.h"
#include "icons.h"
#include "partspane.h"
#include "teardown.h"
#include "uicolors.h"

#include "core/analysis.h"
#include "core/commandinterface.h"
#include "core/datafolder.h"
#include "core/datapath.h"
#include "core/dataset.h"
#include "core/datasetedit.h"
#include "core/datasetrename.h"
#include "core/datatree.h"
#include "core/dates.h"
#include "core/derived.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/linkedfile.h"
#include "core/operations.h"
#include "core/rules.h"
#include "core/rowaxis.h"
#include "core/widget.h"
#include "render/axistitle.h"

#include <QAction>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDropEvent>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

namespace feusz::app {

namespace {

using Kind = DataNode::Kind;

constexpr int kPath = Qt::UserRole;      // of a row of the tree, a cell: what it is of
constexpr int kKind = Qt::UserRole + 1;  // of a row of the tree: DataNode::Kind
constexpr int kField = Qt::UserRole + 2; // of a cell: what of it (Field)
constexpr int kTyped = Qt::UserRole + 3; // of a cell: its text to edit
constexpr int kMade = Qt::UserRole + 4;  // of a row of the tree: made by an operation

enum Field { NoField, NameField, ValueField, UnitField, QuantityField };

// (more would take long to compare, and nobody reads them)
constexpr int kMostCompared = 500;

QString pathText(const QString& path) {
    return path.isEmpty() ? DataPane::tr("Document") : path;
}

// The tree, where things are dragged into folders and to other places
class Tree final : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;
    // (what, the folder, before which thing of it: empty, the last)
    std::function<void(const QStringList&, const QString&, const QString&)> m_dropped;

protected:
    void dropEvent(QDropEvent* e) override {
        if (e->source() != this || !m_dropped) {
            e->ignore();
            return;
        }
        // (the rows stay: the document changes, and the tree is made again)
        e->setDropAction(Qt::CopyAction);
        e->accept();
        QTreeWidgetItem* at = itemAt(e->position().toPoint());
        QString folder, before;
        const auto isFolder = [](const QTreeWidgetItem* i) {
            return Kind(i->data(0, kKind).toInt()) == Kind::Folder;
        };
        if (at) {
            const QString path = at->data(0, kPath).toString();
            const auto where = dropIndicatorPosition();
            if (where == OnItem || !at->parent()) {
                folder = isFolder(at) ? path : datapath::folderOf(path);
            } else {
                folder = datapath::folderOf(path);
                const QTreeWidgetItem* next =
                    where == AboveItem ? at : at->parent()->child(at->parent()->indexOfChild(at) + 1);
                before = next ? next->data(0, kPath).toString() : QString();
                if (!next)
                    before = QStringLiteral("/"); // (after the last)
            }
        }
        QStringList paths;
        for (const QTreeWidgetItem* i : selectedItems())
            if (i->parent() && !i->data(0, kMade).toBool())
                paths << i->data(0, kPath).toString();
        const auto f = m_dropped;
        QMetaObject::invokeMethod(
            this, [f, paths, folder, before] { f(paths, folder, before); }, Qt::QueuedConnection);
    }
};

// Cells typed as text: Enter goes down, Tab to the right, as in a sheet
class CellDelegate final : public QStyledItemDelegate {
public:
    using Commit = std::function<void(int, int, const QString&, int, int)>;
    CellDelegate(QTableWidget* table, Commit commit)
        : QStyledItemDelegate(table), m_commit(std::move(commit)) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&,
                          const QModelIndex& index) const override {
        auto* e = new QLineEdit(parent);
        e->setObjectName(QStringLiteral("CellEditor"));
        e->setFrame(false);
        e->setProperty("row", index.row());
        e->setProperty("column", index.column());
        return e;
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        if (auto* e = qobject_cast<QLineEdit*>(editor); e && !e->isModified())
            e->setText(index.data(kTyped).toString());
    }
    void setModelData(QWidget* editor, QAbstractItemModel*,
                      const QModelIndex& index) const override {
        if (auto* e = qobject_cast<QLineEdit*>(editor); e && !e->property("done").toBool()) {
            e->setProperty("done", true);
            m_commit(index.row(), index.column(), e->text(), 0, 0);
        }
    }
    bool eventFilter(QObject* object, QEvent* event) override {
        auto* e = qobject_cast<QLineEdit*>(object);
        if (e && event->type() == QEvent::KeyPress) {
            int down = 0, right = 0;
            const auto* k = static_cast<QKeyEvent*>(event);
            switch (k->key()) {
            case Qt::Key_Return:
            case Qt::Key_Enter:
                down = k->modifiers() & Qt::ShiftModifier ? -1 : 1;
                break;
            case Qt::Key_Tab:
                right = 1;
                break;
            case Qt::Key_Backtab:
                right = -1;
                break;
            default:
                return QStyledItemDelegate::eventFilter(object, event);
            }
            if (!e->property("done").toBool()) {
                e->setProperty("done", true);
                const int row = e->property("row").toInt(), column = e->property("column").toInt();
                const QString text = e->text();
                emit closeEditor(e, NoHint);
                m_commit(row, column, text, down, right);
            }
            return true;
        }
        return QStyledItemDelegate::eventFilter(object, event);
    }

private:
    Commit m_commit;
};

QTableWidgetItem* cellItem(const QString& text, const QString& path = {}, Field field = NoField,
                           const QString& typed = {}) {
    auto* i = new QTableWidgetItem(text);
    i->setData(kPath, path);
    i->setData(kField, int(field));
    i->setData(kTyped, field == NoField ? text : typed);
    i->setToolTip(text);
    Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (field != NoField)
        flags |= Qt::ItemIsEditable;
    i->setFlags(flags);
    return i;
}

void fitTable(QTableWidget* t) {
    t->resizeColumnsToContents();
    for (int c = 0; c < t->columnCount(); ++c)
        t->setColumnWidth(c, std::clamp(t->columnWidth(c) + 12, 70, 320));
    int height = t->horizontalHeader()->sizeHint().height() + 2 * t->frameWidth() + 2;
    for (int r = 0; r < t->rowCount(); ++r)
        height += t->rowHeight(r);
    int width = 0;
    for (int c = 0; c < t->columnCount(); ++c)
        width += t->columnWidth(c);
    // (room for the bar that a wide table needs)
    if (width > t->width())
        height += t->style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    t->setFixedHeight(height);
}

QString firstValues(const Dataset& ds) {
    constexpr qsizetype kMost = 5;
    QStringList out;
    const qsizetype n = std::min(kMost, ds.size());
    if (const auto* d = dynamic_cast<const Dataset1D*>(&ds)) {
        for (qsizetype i = 0; i < n; ++i)
            out << QString::number(d->data()[size_t(i)], 'g', 5);
    } else if (const auto* t = dynamic_cast<const DatasetText*>(&ds)) {
        for (qsizetype i = 0; i < n; ++i)
            out << t->data()[i];
    } else if (const auto* date = dynamic_cast<const DatasetDateTime*>(&ds)) {
        for (qsizetype i = 0; i < n; ++i)
            out << dateFloatToString(date->data()[size_t(i)]);
    } else {
        return {};
    }
    return out.join(QStringLiteral(", ")) + (ds.size() > kMost ? QStringLiteral(", …") : QString());
}

QString sizeOf(const Dataset& ds) {
    if (const auto* d2 = dynamic_cast<const Dataset2D*>(&ds))
        return QStringLiteral("%1×%2").arg(d2->rowCount()).arg(d2->columnCount());
    if (const auto* nd = dynamic_cast<const DatasetND*>(&ds)) {
        QStringList dims;
        for (qsizetype d : nd->shape())
            dims << QString::number(d);
        return dims.join(QStringLiteral("×"));
    }
    return QString::number(ds.size());
}

QString functionText(const Function& f) {
    const QString over = f.over.join(QStringLiteral(", "));
    return QStringLiteral("(%1) = %2").arg(over, f.exprs.join(QStringLiteral(", ")));
}

// what operation `name` gives, if it has calculated it
QString summaryText(const Document& doc, const QString& name, const QString& between) {
    const auto result = doc.analysisResult(name);
    return result && result->ok
               ? analysisSummary(doc, name).replace(QLatin1String("\\\\"), between)
               : QString();
}

struct ValueText {
    QString text, problem;
};
ValueText valueText(const Document& doc, const QString& path, bool unit) {
    const Variable* v = doc.variable(path);
    if (!v)
        return {};
    const auto value = doc.variableValue(path);
    if (!value->ok)
        return {{}, value->problem()};
    // (a number as it was typed, unless it has a format)
    double number = 0;
    const bool plain = v->kind == Variable::Kind::Number && v->from.isEmpty() &&
                       v->format.isEmpty() && plainNumber(v->value, &number) &&
                       (v->error.trimmed().isEmpty() || plainNumber(v->error, &number));
    const QString u = unit ? doc.dataAttributes(path).unit : QString();
    return {(plain ? typedText(*v) : variableText(*value, v->kind, v->format)) + (u.isEmpty() ? QString() : QLatin1Char(' ') + u),
            {}};
}

void markProblem(QTableWidgetItem* item, const QString& problem) {
    if (problem.isEmpty())
        return;
    item->setText(problem);
    item->setToolTip(problem);
    item->setForeground(errorTextColor());
}

QLabel* boldLabel(const QString& text, QWidget* parent, double larger = 1) {
    auto* l = new QLabel(text, parent);
    QFont f = l->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * larger);
    l->setFont(f);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

// The widgets that read their data in `folder` by a setting of their own
QStringList widgetsIn(const Document& doc, const QString& folder) {
    QStringList out;
    const std::function<void(const Widget&)> visit = [&](const Widget& w) {
        const Setting* s = w.settings().setting(QStringLiteral("dataScope"));
        if (s && !s->value().toString().trimmed().isEmpty() && effectiveDataScope(w) == folder)
            out << (w.isRoot() ? QStringLiteral("/") : w.path());
        for (const auto& c : w.children())
            visit(*c);
    };
    visit(*doc.root());
    return out;
}

} // namespace

DataPane::DataPane(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc) {
    setObjectName(QStringLiteral("DataTreePane"));
    // (its size must not make the page's place wider while it is not shown)
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_split = new QSplitter(Qt::Horizontal, this);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(m_split);

    // the tree
    auto* left = new QWidget(m_split);
    auto* ll = new QVBoxLayout(left);
    ll->setContentsMargins(4, 4, 4, 4);
    auto* top = new QHBoxLayout;
    m_new = new QToolButton(left);
    m_new->setObjectName(QStringLiteral("NewData"));
    m_new->setText(tr("New"));
    m_new->setPopupMode(QToolButton::InstantPopup);
    auto* newMenu = new QMenu(m_new);
    const auto action = [this](QMenu* menu, const char* name, const QString& text, auto fn) {
        QAction* a = menu->addAction(text, this, fn);
        a->setObjectName(QLatin1String(name));
        return a;
    };
    action(newMenu, "NewFolder", tr("Folder"), [this] { newFolder(); });
    action(newMenu, "NewValue", tr("Value"), [this] { newValue(); });
    newMenu->addSeparator();
    action(newMenu, "ImportHere", tr("Import into this folder…"),
           [this] { emit importRequested(folder()); });
    m_new->setMenu(newMenu);
    m_filter = new QLineEdit(left);
    m_filter->setObjectName(QStringLiteral("DataTreeFilter"));
    m_filter->setPlaceholderText(tr("Filter"));
    m_filter->setClearButtonEnabled(true);
    top->addWidget(m_new);
    top->addWidget(m_filter, 1);
    ll->addLayout(top);
    auto* tree = new Tree(left);
    m_tree = tree;
    m_tree->setObjectName(QStringLiteral("DataTree"));
    m_tree->setHeaderLabels({tr("Name"), tr("Contents")});
    m_tree->setUniformRowHeights(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed);
    m_tree->setDragEnabled(true);
    m_tree->setAcceptDrops(true);
    m_tree->setDropIndicatorShown(true);
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->header()->setStretchLastSection(true);
    tree->m_dropped = [this](const QStringList& paths, const QString& to, const QString& before) {
        QStringList moved;
        for (const QString& p : paths)
            if (datapath::folderOf(p) != to)
                moved << p;
        if (!moved.isEmpty()) {
            moveInto(moved, to);
        } else if (!before.isEmpty()) {
            for (const QString& p : paths)
                putBefore(p, before == QLatin1String("/") ? QString() : before);
        }
    };
    ll->addWidget(m_tree, 1);

    // the page
    m_scroll = new QScrollArea(m_split);
    m_scroll->setObjectName(QStringLiteral("FolderPage"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* page = new QWidget(m_scroll);
    auto* pl = new QVBoxLayout(page);
    m_title = boldLabel({}, page, 1.4);
    m_title->setObjectName(QStringLiteral("FolderTitle"));
    m_title->setWordWrap(true);
    pl->addWidget(m_title);
    m_about = new QLabel(page);
    m_about->setObjectName(QStringLiteral("FolderAbout"));
    m_about->setWordWrap(true);
    pl->addWidget(m_about);
    auto* buttons = new QHBoxLayout;
    const auto button = [&](const char* name, const QString& text, const QString& tip, auto fn) {
        auto* b = new QPushButton(text, page);
        b->setObjectName(QLatin1String(name));
        b->setToolTip(tip);
        buttons->addWidget(b);
        connect(b, &QPushButton::clicked, this, fn);
        return b;
    };
    m_graph = button("PutOnGraph", tr("Put on a graph…"),
                     tr("Add its data to a graph like those there, or show it in their place"),
                     [this] { emit putOnGraphRequested(folder()); });
    m_sheet = button("OpenSheet", tr("Open in Sheets"), tr("Its columns in the spreadsheet"),
                     [this] { emit sheetRequested(folder()); });
    m_import = button("ImportInto", tr("Import…"), tr("Read a file into this folder"),
                      [this] { emit importRequested(folder()); });
    buttons->addStretch(1);
    pl->addLayout(buttons);

    m_sourcesTitle = boldLabel(tr("Read from"), page);
    pl->addWidget(m_sourcesTitle);
    m_sources = new QVBoxLayout;
    pl->addLayout(m_sources);
    const auto section = [&](QTableWidget*& table, const char* name, const QString& title,
                             const QStringList& headers) {
        table = makeTable(name, headers);
        pl->addWidget(makeHeading(title, table));
        pl->addWidget(table);
    };
    section(m_compared, "ComparedFolders", tr("Folders"), {});
    m_collect = new QPushButton(tr("Collect into columns"), page);
    m_collect->setObjectName(QStringLiteral("CollectValues"));
    m_collect->setToolTip(tr("Datasets of these values, with a row for each folder, that can be "
                             "plotted and fitted. They follow the folders"));
    connect(m_collect, &QPushButton::clicked, this, &DataPane::collect);
    pl->addWidget(m_collect, 0, Qt::AlignLeft);
    section(m_conditions, "FolderValues", tr("Values"), {tr("Name"), tr("Value"), tr("Unit")});
    m_newValue = new QPushButton(tr("New value"), page);
    m_newValue->setObjectName(QStringLiteral("AddValue"));
    m_newValue->setToolTip(tr("A condition or another single value: a number (298.15 ± 0.5), a "
                              "date, a text, or an expression after “=”"));
    connect(m_newValue, &QPushButton::clicked, this, &DataPane::newValue);
    pl->addWidget(m_newValue, 0, Qt::AlignLeft);
    section(m_columns, "FolderColumns", tr("Columns and grids"),
            {tr("Name"), tr("Quantity"), tr("Unit"), tr("Rows"), tr("First values")});
    section(m_functions, "FolderFunctions", tr("Functions"), {tr("Name"), tr("Expression")});
    section(m_results, "FolderResults", tr("Operations"),
            {tr("Name"), tr("Kind"), tr("Results")});
    pl->addStretch(1);
    m_scroll->setWidget(page);

    // the details
    auto* sideScroll = new QScrollArea(m_split);
    sideScroll->setWidgetResizable(true);
    sideScroll->setFrameShape(QFrame::NoFrame);
    sideScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* side = m_side = new QWidget(sideScroll);
    side->setObjectName(QStringLiteral("DataDetails"));
    auto* sl = new QVBoxLayout(side);
    m_thingTitle = boldLabel({}, side, 1.2);
    m_thingTitle->setObjectName(QStringLiteral("ThingTitle"));
    m_thingTitle->setWordWrap(true);
    sl->addWidget(m_thingTitle);
    m_thingKind = new QLabel(side);
    m_thingKind->setObjectName(QStringLiteral("ThingKind"));
    m_thingKind->setWordWrap(true);
    sl->addWidget(m_thingKind);
    m_open = new QPushButton(side);
    m_open->setObjectName(QStringLiteral("OpenThing"));
    connect(m_open, &QPushButton::clicked, this, [this] { open(m_thing); });
    sl->addWidget(m_open, 0, Qt::AlignLeft);
    m_form = new QFormLayout;
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    const auto field = [&](const char* name, const QString& text) {
        auto* e = new QLineEdit(side);
        e->setObjectName(QLatin1String(name));
        m_form->addRow(text, e);
        return e;
    };
    m_name = field("ThingName", tr("Name"));
    m_worth = new QLabel(side);
    m_worth->setObjectName(QStringLiteral("ThingValue"));
    m_worth->setWordWrap(true);
    m_worth->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_form->addRow(tr("Value"), m_worth);
    m_quantity = field("ThingQuantity", tr("Quantity"));
    m_quantity->setPlaceholderText(tr("what is measured, such as Time"));
    m_unit = field("ThingUnit", tr("Unit"));
    m_unit->setPlaceholderText(tr("such as s"));
    m_rows = new QComboBox(side);
    m_rows->setObjectName(QStringLiteral("ThingRows"));
    m_rows->setEditable(true);
    m_rows->setInsertPolicy(QComboBox::NoInsert);
    m_rows->setToolTip(tr("Columns with the same rows are sorted, and get and lose rows, together. "
                          "Choose a column that has the same rows."));
    m_rows->lineEdit()->setPlaceholderText(tr("its own"));
    m_form->addRow(tr("Rows of"), m_rows);
    m_rowsWith = new QLabel(side);
    m_rowsWith->setObjectName(QStringLiteral("ThingRowsWith"));
    m_rowsWith->setWordWrap(true);
    m_form->addRow(m_rowsWith);
    m_written = new QLabel(side);
    m_written->setObjectName(QStringLiteral("ThingWritten"));
    m_written->setWordWrap(true);
    m_written->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_form->addRow(tr("Written"), m_written);
    sl->addLayout(m_form);
    m_inputsTitle = boldLabel(tr("Uses"), side);
    sl->addWidget(m_inputsTitle);
    m_inputs = new QListWidget(side);
    m_inputs->setObjectName(QStringLiteral("ThingInputs"));
    sl->addWidget(m_inputs);
    m_usesTitle = boldLabel({}, side);
    sl->addWidget(m_usesTitle);
    m_uses = new QListWidget(side);
    m_uses->setObjectName(QStringLiteral("ThingUses"));
    sl->addWidget(m_uses);
    sl->addStretch(1);
    sideScroll->setWidget(side);

    m_split->addWidget(left);
    m_split->addWidget(m_scroll);
    m_split->addWidget(sideScroll);
    m_split->setStretchFactor(0, 2);
    m_split->setStretchFactor(1, 5);
    m_split->setStretchFactor(2, 2);
    m_split->setSizes({230, 520, 240});
    m_split->setChildrenCollapsible(false);
    left->setMinimumWidth(150);
    m_scroll->setMinimumWidth(220);
    sideScroll->setMinimumWidth(180);

    // (keys of the tree)
    const auto key = [this](const char* name, const QString& text, const QKeySequence& k, auto fn) {
        auto* a = new QAction(text, m_tree);
        a->setObjectName(QLatin1String(name));
        a->setShortcut(k);
        a->setShortcutContext(Qt::WidgetShortcut);
        connect(a, &QAction::triggered, this, fn);
        m_tree->addAction(a);
    };
    key("TreeDelete", tr("Delete"), QKeySequence::Delete, [this] { deleteSelected(); });
    // (macOS has another key for it in its views: Return)
    key("TreeRename", tr("Rename"), QKeySequence(Qt::Key_F2), [this] {
        if (QTreeWidgetItem* i = m_tree->currentItem())
            m_tree->editItem(i, 0);
    });
    key("TreeDuplicate", tr("Duplicate"), QKeySequence(tr("Ctrl+D")),
        [this] { duplicateSelected(); });
    key("TreeUp", tr("Move up"), QKeySequence(tr("Alt+Up")), [this] { moveBy(-1); });
    key("TreeDown", tr("Move down"), QKeySequence(tr("Alt+Down")), [this] { moveBy(1); });

    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] {
        if (m_updating)
            return;
        const QStringList chosen = selected();
        m_thing = chosen.size() == 1 ? chosen.first() : QString();
        rebuildPage();
        emit shown();
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* i) {
        if (Kind(i->data(0, kKind).toInt()) != Kind::Folder)
            open(i->data(0, kPath).toString());
    });
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* i) {
        if (!m_updating)
            m_collapsed.insert(i->data(0, kPath).toString());
    });
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* i) {
        if (!m_updating)
            m_collapsed.remove(i->data(0, kPath).toString());
    });
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* i, int column) {
        if (m_updating || column != 0)
            return;
        const QString path = i->data(0, kPath).toString(), text = i->text(0);
        // (once the editor is done: the tree is made again)
        QMetaObject::invokeMethod(
            this,
            [this, path, text] {
                if (!rename(path, text))
                    refresh(); // (the old name back)
            },
            Qt::QueuedConnection);
    });
    connect(m_tree, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const std::unique_ptr<QMenu> menu(createMenu());
        menu->exec(m_tree->viewport()->mapToGlobal(pos));
    });
    connect(m_filter, &QLineEdit::textChanged, this, [this] { rebuildTree(); });

    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        if (m_name->isModified()) {
            m_name->setModified(false);
            if (!rename(m_thing, m_name->text()))
                updateDetails();
        }
    });
    const auto attribute = [this](QLineEdit* e, QString DataAttributes::* member) {
        connect(e, &QLineEdit::editingFinished, this, [this, e, member] {
            if (!e->isModified())
                return;
            e->setModified(false);
            DataAttributes a = m_doc->dataAttributes(m_thing);
            if (a.*member == e->text().trimmed())
                return;
            a.*member = e->text().trimmed();
            if (!apply([&] { return dataAttributesOperation(*m_doc, {{m_thing, a}}); }))
                updateDetails();
        });
    };
    attribute(m_quantity, &DataAttributes::quantity);
    attribute(m_unit, &DataAttributes::unit);
    attribute(m_rows->lineEdit(), &DataAttributes::rows);
    connect(m_rows, &QComboBox::activated, this, [this] {
        // (the rows of another: by the axis it has, or one for both)
        const QString other = m_rows->currentData().toString();
        if (other.isEmpty())
            return;
        m_rows->lineEdit()->setModified(false);
        const QString own = datapath::folderOf(m_thing);
        apply([&] {
            std::map<QString, DataAttributes> now;
            QString axis = rowAxis(*m_doc, other);
            if (axis.isEmpty()) {
                axis = datapath::joined(datapath::folderOf(other),
                                        freeRowAxis(*m_doc, datapath::folderOf(other)));
                DataAttributes a = m_doc->dataAttributes(other);
                a.rows = datapath::leafOf(axis);
                now[other] = a;
            }
            DataAttributes a = m_doc->dataAttributes(m_thing);
            a.rows = datapath::folderOf(axis) == own ? datapath::leafOf(axis)
                                                     : datapath::reference(axis, own);
            now[m_thing] = a;
            return dataAttributesOperation(*m_doc, now);
        });
        updateDetails();
    });
    const auto go = [this](QListWidgetItem* i) {
        if (const QString path = PartsPane::usedPath(i); !path.isEmpty())
            emit widgetRequested(path);
        else if (const QString name = PartsPane::usedName(i); !name.isEmpty())
            select({name});
    };
    connect(m_inputs, &QListWidget::itemClicked, this, go);
    connect(m_uses, &QListWidget::itemClicked, this, go);
    connect(m_doc, &Document::changed, this, &DataPane::documentChanged);
    connect(m_doc, &Document::trustChanged, this, &DataPane::documentChanged);
}

DataPane::~DataPane() { disconnectChildren(this); }

QTableWidget* DataPane::makeTable(const char* name, const QStringList& headers) {
    auto* t = new QTableWidget(0, int(headers.size()), this);
    t->setObjectName(QLatin1String(name));
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->hide();
    t->horizontalHeader()->setHighlightSections(false);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    t->setSelectionMode(QAbstractItemView::ContiguousSelection);
    t->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                       QAbstractItemView::AnyKeyPressed);
    t->setItemDelegate(new CellDelegate(
        t, [this, t](int row, int column, const QString& text, int down, int right) {
            // (once the editor is done: the page is made again)
            QMetaObject::invokeMethod(
                this,
                [this, t, row, column, text, down, right] {
                    commitCell(t, row, column, text, down, right);
                },
                Qt::QueuedConnection);
        }));
    // the thing of the row, in the details
    connect(t, &QTableWidget::currentCellChanged, this, [this, t](int row, int column) {
        if (m_updating || row < 0)
            return;
        const QTableWidgetItem* i = t->item(row, column);
        if (i && !i->data(kPath).toString().isEmpty())
            showThing(i->data(kPath).toString());
    });
    connect(t, &QTableWidget::cellDoubleClicked, this, [this, t](int row, int column) {
        const QTableWidgetItem* i = t->item(row, column);
        if (!i || (i->flags() & Qt::ItemIsEditable))
            return;
        const QString path = i->data(kPath).toString();
        if (t == m_compared && isDataFolder(*m_doc, path) && !m_doc->analysis(path))
            select({path});
        else
            open(path);
    });
    // (macOS has another key for it in its views: Return)
    auto* edit = new QAction(tr("Edit"), t);
    edit->setObjectName(QStringLiteral("CellEdit"));
    edit->setShortcut(QKeySequence(Qt::Key_F2));
    edit->setShortcutContext(Qt::WidgetShortcut);
    t->addAction(edit);
    connect(edit, &QAction::triggered, this, [t] {
        if (QTableWidgetItem* i = t->currentItem(); i && (i->flags() & Qt::ItemIsEditable))
            t->editItem(i);
    });
    // values of all rows chosen, as in a sheet
    auto* clear = new QAction(tr("Clear"), t);
    clear->setShortcut(QKeySequence::Delete);
    clear->setShortcutContext(Qt::WidgetShortcut);
    t->addAction(clear);
    connect(clear, &QAction::triggered, this, [this, t] {
        QStringList values;
        for (const QTableWidgetItem* i : t->selectedItems())
            if (const QString p = i->data(kPath).toString();
                i->data(kField).toInt() == ValueField && m_doc->variable(p))
                values << p;
        if (!values.isEmpty())
            apply([&] { return removeDataOperation(*m_doc, values); });
    });
    return t;
}

QLabel* DataPane::makeHeading(const QString& text, QTableWidget* of) {
    auto* l = boldLabel(text, this);
    m_headings.push_back({of, l});
    return l;
}

QStringList DataPane::selected() const {
    QStringList out;
    for (QTreeWidgetItemIterator it(m_tree, QTreeWidgetItemIterator::Selected); *it; ++it)
        out << (*it)->data(0, kPath).toString();
    return out;
}

QStringList DataPane::chosenFolders() const {
    QStringList out;
    for (QTreeWidgetItemIterator it(m_tree, QTreeWidgetItemIterator::Selected); *it; ++it)
        if (Kind((*it)->data(0, kKind).toInt()) == Kind::Folder)
            out << (*it)->data(0, kPath).toString();
    return out;
}

QStringList DataPane::chosenOwn() const {
    QStringList out;
    for (QTreeWidgetItemIterator it(m_tree, QTreeWidgetItemIterator::Selected); *it; ++it) {
        const QString p = (*it)->data(0, kPath).toString();
        const bool inside = std::any_of(out.begin(), out.end(),
                                        [&](const QString& o) { return datapath::isWithin(p, o); });
        if (!p.isEmpty() && !(*it)->data(0, kMade).toBool() && !inside)
            out << p;
    }
    return out;
}

bool DataPane::select(const QStringList& paths) {
    if (m_dirty)
        rebuildTree();
    std::map<QString, QTreeWidgetItem*> items;
    const auto find = [&] {
        items.clear();
        for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
            items[(*it)->data(0, kPath).toString()] = *it;
    };
    find();
    if (!m_filter->text().isEmpty() &&
        std::any_of(paths.begin(), paths.end(), [&](const QString& p) { return !items.count(p); })) {
        m_filter->clear(); // (it may hide them)
        find();
    }
    QTreeWidgetItem* first = nullptr;
    {
        const QScopedValueRollback<bool> updating(m_updating, true);
        m_tree->clearSelection();
        for (const QString& p : paths)
            if (const auto it = items.find(p); it != items.end()) {
                for (QTreeWidgetItem* up = it->second->parent(); up; up = up->parent()) {
                    up->setExpanded(true);
                    m_collapsed.remove(up->data(0, kPath).toString());
                }
                if (!first) {
                    first = it->second;
                    m_tree->setCurrentItem(first, 0, QItemSelectionModel::NoUpdate);
                }
                it->second->setSelected(true);
            }
    }
    if (first)
        m_tree->scrollToItem(first);
    m_thing = first && paths.size() == 1 ? paths.first() : QString();
    rebuildPage();
    emit shown();
    return first;
}

QString DataPane::folder() const {
    const QStringList folders = chosenFolders();
    if (!folders.isEmpty())
        return folders.first();
    const QStringList chosen = selected();
    if (chosen.isEmpty())
        return {};
    // (that of an operation, for what it makes)
    QString f = datapath::folderOf(chosen.first());
    while (!f.isEmpty() && m_doc->analysis(f))
        f = datapath::folderOf(f);
    return f;
}

void DataPane::showThing(const QString& path) {
    m_thing = path;
    updateDetails();
}

bool DataPane::typing() const {
    for (const auto& [table, label] : m_headings)
        if (const auto* e = table->findChild<QLineEdit*>(QStringLiteral("CellEditor"));
            e && e->isVisible() && !e->property("done").toBool())
            return true;
    return false;
}

void DataPane::documentChanged() {
    // (values are computed to be shown: not for a mode that is not)
    m_dirty = true;
    if (isVisible())
        refresh();
}

void DataPane::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (m_dirty)
        refresh();
}

void DataPane::refresh() {
    if (typing()) // (what is being typed stays: made again as it is done)
        return;
    rebuildTree();
    rebuildPage();
}

void DataPane::rebuildTree() {
    m_dirty = false;
    const QStringList chosen = selected();
    const QScopedValueRollback<bool> updating(m_updating, true);
    const int scrolled = m_tree->verticalScrollBar()->value();
    const bool first = m_tree->topLevelItemCount() == 0;
    const QString current =
        m_tree->currentItem() ? m_tree->currentItem()->data(0, kPath).toString() : QString();
    m_tree->clear();
    const QString filter = m_filter->text().trimmed();
    const QIcon folderIcon = style()->standardIcon(QStyle::SP_DirIcon);
    const QBrush dim(palette().color(QPalette::Disabled, QPalette::Text));
    const auto add = [&](QTreeWidgetItem* parent, const QString& path, Kind kind) {
        auto* i = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
        i->setText(0, path.isEmpty() ? tr("Document") : datapath::leafOf(path));
        i->setData(0, kPath, path);
        i->setData(0, kKind, int(kind));
        i->setToolTip(0, path);
        i->setForeground(1, dim);
        return i;
    };
    QTreeWidgetItem* root = add(nullptr, {}, Kind::Folder);
    root->setIcon(0, folderIcon);
    root->setExpanded(true);
    std::map<QString, QTreeWidgetItem*> parents{{QString(), root}};
    const std::set<QString> used = referencedDatasets(*m_doc);
    for (const DataNode& n : dataDescendants(*m_doc, {})) {
        QTreeWidgetItem* i = add(parents.at(datapath::folderOf(n.path)), n.path, n.kind);
        const Analysis* byRule = m_doc->analysis(n.path);
        const bool made = !madeBy(*m_doc, n.path).isEmpty() || (byRule && !byRule->rule.isEmpty());
        i->setData(0, kMade, made);
        Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (!made)
            flags |= Qt::ItemIsEditable | Qt::ItemIsDragEnabled;
        if (n.kind == Kind::Folder && !made)
            flags |= Qt::ItemIsDropEnabled;
        i->setFlags(flags);
        QString text;
        switch (n.kind) {
        case Kind::Folder:
            i->setIcon(0, folderIcon);
            break;
        case Kind::Operation: {
            i->setIcon(0, icon(QStringLiteral("feusz-mode-analysis")));
            const Analysis* op = m_doc->analysis(n.path);
            text = op->kind;
            if (op->isRule()) {
                text = tr("Rule: %1 in %2").arg(op->kind, op->each.join(QStringLiteral(", ")));
                break;
            }
            const auto result = m_doc->analysisResult(n.path);
            if (result && !result->ok && !result->waits) {
                text = result->problem();
                i->setForeground(1, errorTextColor());
            }
            break;
        }
        case Kind::Function:
            i->setIcon(0, icon(QStringLiteral("feusz-mode-functions")));
            text = functionText(*m_doc->function(n.path));
            break;
        case Kind::Value: {
            i->setIcon(0, icon(QStringLiteral("feusz-mode-variables")));
            const ValueText v = valueText(*m_doc, n.path, true);
            text = v.problem.isEmpty() ? v.text : v.problem;
            if (!v.problem.isEmpty())
                i->setForeground(1, errorTextColor());
            break;
        }
        case Kind::Dataset: {
            const DatasetAppearance look = datasetAppearance(*m_doc, n.path, &used);
            i->setIcon(0, DataBrowser::iconOf(look, palette().color(QPalette::Text)));
            const DataAttributes a = m_doc->dataAttributes(n.path);
            const auto ds = m_doc->evaluated(n.path);
            text = ds && ds->dimensions() == 1 ? tr("%n row(s)", nullptr, int(ds->size()))
                   : ds                        ? sizeOf(*ds)
                                               : QString();
            if (const QString t = render::withUnit(*m_doc, a.quantity, a.unit); !t.isEmpty())
                text = t + QStringLiteral(", ") + text;
            break;
        }
        }
        i->setText(1, text.simplified());
        i->setToolTip(1, text);
        if (made) {
            QFont f = i->font(0);
            f.setItalic(true);
            i->setFont(0, f);
        }
        if (n.isFolder())
            parents[n.path] = i;
    }
    // (the folders of what is found stay)
    if (!filter.isEmpty()) {
        const std::function<bool(QTreeWidgetItem*)> keep = [&](QTreeWidgetItem* i) {
            bool any = i->text(0).contains(filter, Qt::CaseInsensitive) ||
                       i->text(1).contains(filter, Qt::CaseInsensitive);
            for (int c = 0; c < i->childCount(); ++c)
                any = keep(i->child(c)) || any;
            i->setHidden(!any && i != root);
            return any;
        };
        keep(root);
    }
    for (const auto& [path, i] : parents)
        i->setExpanded(!filter.isEmpty() || (!m_collapsed.contains(path) &&
                                             !(first && m_doc->analysis(path))));
    if (first)
        for (const auto& [path, i] : parents)
            if (m_doc->analysis(path))
                m_collapsed.insert(path);
    bool any = false;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        const QString p = (*it)->data(0, kPath).toString();
        if (p == current)
            m_tree->setCurrentItem(*it, 0, QItemSelectionModel::NoUpdate);
        if (chosen.contains(p)) {
            (*it)->setSelected(true);
            any = true;
        }
    }
    if (!any)
        root->setSelected(true);
    m_tree->resizeColumnToContents(0);
    m_tree->setColumnWidth(0, std::min(m_tree->columnWidth(0), 260));
    m_tree->verticalScrollBar()->setValue(scrolled);
    if (!m_thing.isEmpty() && !dataPathTaken(*m_doc, m_thing))
        m_thing.clear();
}

void DataPane::rebuildPage() {
    // (the cell in use, to be there again)
    QTableWidget* focused = nullptr;
    int row = -1, column = -1;
    for (const auto& [table, label] : m_headings)
        if (table->hasFocus()) {
            focused = table;
            row = table->currentRow();
            column = table->currentColumn();
        }
    {
        const QScopedValueRollback<bool> updating(m_updating, true);
        const int scrolled = m_scroll->verticalScrollBar()->value();
        for (const auto& [table, label] : m_headings)
            table->setRowCount(0);
        const QStringList folders = chosenFolders();
        const bool several = folders.size() > 1;
        if (several) {
            QString base = datapath::folderOf(folders.first());
            for (const QString& f : folders)
                while (!datapath::isWithin(f, base))
                    base = datapath::folderOf(base);
            m_title->setText(tr("%n folder(s)", nullptr, int(folders.size())));
            m_about->setText(tr("Compared by their values and results. An empty cell can be typed "
                                "in, and makes the value."));
            fillCompared(folders, base);
        } else {
            fillFolder(folder());
        }
        fillSources(several ? folders : QStringList{folder()});
        for (QPushButton* b : {m_graph, m_import, m_newValue})
            b->setVisible(!several);
        const QString at = folder();
        bool columns = false;
        for (const DataNode& n : dataChildren(*m_doc, at))
            columns = columns || n.kind == Kind::Dataset;
        m_sheet->setVisible(!several && columns);
        m_graph->setEnabled(!at.isEmpty());
        for (const auto& [table, label] : m_headings) {
            const bool any = table->rowCount() > 0;
            table->setVisible(any);
            label->setVisible(any);
            if (any)
                fitTable(table);
        }
        m_collect->setVisible(m_compared->rowCount() > 0 && !m_comparedValues.isEmpty());
        if (focused && row >= 0 && focused->rowCount() > 0)
            focused->setCurrentCell(std::min(row, focused->rowCount() - 1),
                                    std::min(column, focused->columnCount() - 1));
        m_scroll->widget()->layout()->activate();
        m_scroll->verticalScrollBar()->setValue(scrolled);
    }
    updateDetails();
}

void DataPane::fillFolder(const QString& folder) {
    m_title->setText(pathText(folder));
    int counts[5] = {};
    QStringList folders;
    const auto name = [this](QTableWidget* t, int row, const QString& path) {
        const bool made = !madeBy(*m_doc, path).isEmpty();
        t->setItem(row, 0,
                   cellItem(datapath::leafOf(path), path, made ? NoField : NameField,
                            datapath::leafOf(path)));
    };
    for (const DataNode& n : dataChildren(*m_doc, folder)) {
        ++counts[int(n.kind)];
        const QString& p = n.path;
        const DataAttributes a = m_doc->dataAttributes(p);
        const auto row = [&](QTableWidget* t) {
            const int r = t->rowCount();
            t->insertRow(r);
            name(t, r, p);
            return r;
        };
        switch (n.kind) {
        case Kind::Folder:
            folders << p;
            break;
        case Kind::Value: {
            const int r = row(m_conditions);
            const Variable* v = m_doc->variable(p);
            const ValueText now = valueText(*m_doc, p, false);
            const bool own = v->from.isEmpty() && !v->link;
            auto* cell = cellItem(now.text, p, own ? ValueField : NoField, typedText(*v));
            if (const QString typed = typedText(*v); own && typed.startsWith(QLatin1Char('=')))
                cell->setToolTip(typed);
            if (v->link)
                cell->setToolTip(tr("Read from %1").arg(QFileInfo(v->link->filename()).fileName()));
            markProblem(cell, now.problem);
            m_conditions->setItem(r, 1, cell);
            m_conditions->setItem(r, 2, cellItem(a.unit, p, UnitField, a.unit));
            break;
        }
        case Kind::Dataset: {
            const int r = row(m_columns);
            const auto ds = m_doc->evaluated(p);
            m_columns->setItem(r, 1, cellItem(a.quantity, p, QuantityField, a.quantity));
            m_columns->setItem(r, 2, cellItem(a.unit, p, UnitField, a.unit));
            m_columns->setItem(r, 3, cellItem(ds ? sizeOf(*ds) : QString(), p));
            auto* values = cellItem(ds ? firstValues(*ds) : QString(), p);
            if (const QString& why = m_doc->datasets().at(p).missing; !why.isEmpty())
                markProblem(values, tr("Missing: %1").arg(why));
            else if (const DatasetAppearance look = datasetAppearance(*m_doc, p); look.broken)
                markProblem(values, m_doc->evaluationLog(p).join(QStringLiteral("; ")).simplified());
            m_columns->setItem(r, 4, values);
            break;
        }
        case Kind::Function: {
            const int r = row(m_functions);
            m_functions->setItem(r, 1, cellItem(functionText(*m_doc->function(p)), p));
            break;
        }
        case Kind::Operation: {
            const int r = row(m_results);
            const Analysis* op = m_doc->analysis(p);
            m_results->setItem(r, 1, cellItem(op->kind, p));
            if (op->isRule()) {
                m_results->setItem(
                    r, 2, cellItem(tr("Rule: makes “%1” in %2")
                                       .arg(op->into, op->each.join(QStringLiteral(", "))),
                                   p));
                break;
            }
            const auto result = m_doc->analysisResult(p);
            QString told = summaryText(*m_doc, p, QStringLiteral(", "));
            const bool stale = op->manual ? m_doc->outOfDate(p) : m_doc->waitsForRun(p);
            if (stale)
                told = (result && result->ok ? tr("(as calculated before the last change) ")
                                             : tr("not calculated yet")) +
                       (result && result->ok ? told : QString());
            auto* cell = cellItem(told, p);
            if (result && !result->ok && !result->waits && !stale)
                markProblem(cell, result->problem().simplified());
            m_results->setItem(r, 2, cell);
            break;
        }
        }
    }
    if (!folders.isEmpty())
        fillCompared(folders, folder);
    QStringList about;
    const auto count = [&](Kind k, const QString& text) {
        if (counts[int(k)])
            about << text;
    };
    count(Kind::Folder, tr("%n folder(s)", nullptr, counts[int(Kind::Folder)]));
    count(Kind::Dataset, tr("%n column(s) or grid(s)", nullptr, counts[int(Kind::Dataset)]));
    count(Kind::Value, tr("%n value(s)", nullptr, counts[int(Kind::Value)]));
    count(Kind::Function, tr("%n function(s)", nullptr, counts[int(Kind::Function)]));
    count(Kind::Operation, tr("%n operation(s)", nullptr, counts[int(Kind::Operation)]));
    m_about->setText(!about.isEmpty() ? about.join(QStringLiteral(", "))
                     : folder.isEmpty()
                         ? tr("There are no data yet. Import a file, or make a folder for a "
                              "measurement and import into it: its columns, its conditions and "
                              "what is calculated from them stay together.")
                         : tr("There is nothing in this folder yet."));
}

void DataPane::fillCompared(const QStringList& given, const QString& base) {
    const QStringList folders = given.mid(0, kMostCompared);
    // the values of any of them, and what their operations give
    QStringList names;
    std::map<QString, QStringList> of;
    std::map<QString, QString> units;
    std::map<QString, bool> result;
    for (const QString& f : folders) {
        of[f] = folderValues(*m_doc, f, true);
        for (const QString& n : of[f]) {
            const QString path = datapath::joined(f, n);
            if (!names.contains(n))
                names << n;
            if (units[n].isEmpty())
                units[n] = m_doc->dataAttributes(path).unit;
            result[n] = result[n] || !madeBy(*m_doc, path).isEmpty();
        }
    }
    // (conditions first)
    std::stable_partition(names.begin(), names.end(), [&](const QString& n) { return !result[n]; });
    QStringList headers{tr("Folder")};
    for (const QString& n : names)
        headers << render::withUnit(*m_doc, n, units[n]);
    m_comparedFolders = given;
    m_comparedValues = names;
    m_compared->setColumnCount(int(headers.size()));
    m_compared->setHorizontalHeaderLabels(headers);
    m_compared->setRowCount(int(folders.size()));
    for (int r = 0; r < folders.size(); ++r) {
        const QString& f = folders[r];
        const QString shown = datapath::reference(f, base);
        m_compared->setItem(r, 0,
                            cellItem(shown.startsWith(QLatin1Char('/')) ? shown.mid(1) : shown, f));
        for (int c = 0; c < names.size(); ++c) {
            const QString path = datapath::joined(f, names[c]);
            const Variable* v = m_doc->variable(path);
            QTableWidgetItem* cell = nullptr;
            if (v) {
                const ValueText now = valueText(*m_doc, path, false);
                const bool own = v->from.isEmpty() && !v->link;
                cell = cellItem(now.text, path, own ? ValueField : NoField, typedText(*v));
                // (one of another unit is not to be compared)
                if (const QString u = m_doc->dataAttributes(path).unit; u != units[names[c]])
                    cell->setText(cell->text() + QLatin1Char(' ') + (u.isEmpty() ? tr("(no unit)") : u));
                markProblem(cell, now.problem);
            } else {
                const bool own = !result[names[c]] && !dataPathTaken(*m_doc, path);
                cell = cellItem(QStringLiteral("–"), path, own ? ValueField : NoField);
                cell->setToolTip(own ? tr("It has no “%1”: type its value").arg(names[c])
                                     : tr("It has no “%1”").arg(names[c]));
                cell->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
            }
            m_compared->setItem(r, c + 1, cell);
        }
    }
}

QString DataPane::collect() {
    const QStringList folders = m_comparedFolders, values = m_comparedValues;
    if (folders.isEmpty() || values.isEmpty())
        return {};
    const QString base = datapath::folderOf(folders.first());
    const QString path = uniqueDataPath(*m_doc, datapath::joined(base, QStringLiteral("summary")));
    try {
        for (const QString& f : folders)
            if (datapath::folderOf(f) != base)
                throw Error(tr("These folders are not in the same folder"));
        CommandInterface(*m_doc).AddOperation(
            path, kCollectKind,
            {{QStringLiteral("folders"), patternFor(*m_doc, folders)},
             {QStringLiteral("values"), values.join(QStringLiteral(", "))}});
    } catch (const Error& e) {
        emit errorMessage(e.message());
        return {};
    }
    emit openRequested(path);
    return path;
}

int DataPane::fileState(const LinkedFile& link) {
    const QFileInfo file(link.filename());
    if (!file.exists())
        return int(LinkedFile::FileState::Missing);
    // (the bytes of large ones are not read for this)
    constexpr qint64 kMost = 64 << 20;
    const QString key = QStringLiteral("%1\n%2\n%3\n%4")
                            .arg(link.filename(), file.lastModified().toString(Qt::ISODateWithMs),
                                 QString::number(file.size()), link.contents().sha256);
    const auto it = m_fileStates.constFind(key);
    if (it != m_fileStates.constEnd())
        return *it;
    const int state = int(link.fileState(file.size() <= kMost));
    m_fileStates.insert(key, state);
    return state;
}

void DataPane::fillSources(const QStringList& folders) {
    while (QLayoutItem* i = m_sources->takeAt(0)) {
        // (a button of it may have been clicked)
        if (i->widget()) {
            i->widget()->hide();
            i->widget()->deleteLater();
        }
        delete i;
    }
    std::vector<std::shared_ptr<const LinkedFile>> links;
    for (const QString& f : folders)
        for (const auto& l : folderSources(*m_doc, f))
            if (std::none_of(links.begin(), links.end(),
                             [&](const auto& o) { return o->sameImport(*l); }))
                links.push_back(l);
    m_sourcesTitle->setVisible(!links.empty());
    constexpr size_t kMost = 8;
    QStringList files;
    for (const auto& l : links)
        if (!files.contains(l->filename()))
            files << l->filename();
    for (size_t n = 0; n < std::min(kMost, links.size()); ++n) {
        const auto& l = links[n];
        auto* row = new QWidget(m_scroll->widget());
        row->setObjectName(QStringLiteral("FolderSource"));
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        QString state;
        const auto has = m_doc->datasets().begin(), end = m_doc->datasets().end();
        const auto none = std::find_if(has, end, [&](const auto& d) {
            return d.second.link == l && !d.second.missing.isEmpty();
        });
        if (none != end)
            state = tr("not read: %1").arg(none->second.missing);
        else if (l->contents().size >= 0 || !QFileInfo::exists(l->filename()))
            switch (LinkedFile::FileState(fileState(*l))) {
            case LinkedFile::FileState::Same:
                break;
            case LinkedFile::FileState::Changed:
                state = tr("changed since it was read");
                break;
            case LinkedFile::FileState::Missing:
                state = tr("not there");
                break;
            }
        auto* label = new QLabel(QFileInfo(l->filename()).fileName() +
                                     (state.isEmpty() ? QString() : QStringLiteral(" — ") + state),
                                 row);
        label->setObjectName(QStringLiteral("SourceText"));
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setToolTip(QDir::toNativeSeparators(l->filename()));
        hl->addWidget(label, 1);
        auto* reload = new QPushButton(tr("Reload"), row);
        reload->setObjectName(QStringLiteral("SourceReload"));
        connect(reload, &QPushButton::clicked, this,
                [this, file = l->filename()] { emit reloadRequested({file}); });
        hl->addWidget(reload);
        m_sources->addWidget(row);
    }
    if (links.size() > 1) {
        auto* all = new QPushButton(tr("Reload all %n file(s)", nullptr, int(files.size())),
                                    m_scroll->widget());
        all->setObjectName(QStringLiteral("SourceReloadAll"));
        connect(all, &QPushButton::clicked, this, [this, files] { emit reloadRequested(files); });
        m_sources->addWidget(all, 0, Qt::AlignLeft);
    }
}

void DataPane::updateDetails() {
    const QScopedValueRollback<bool> updating(m_updating, true);
    // (nothing in particular of several)
    m_side->setVisible(!m_thing.isEmpty() || selected().size() < 2);
    const QString& p = m_thing;
    const QVariantMap entry = dataEntry(*m_doc, p);
    const QString kind = entry.value(QStringLiteral("kind")).toString();
    const bool dataset = m_doc->dataset(p) && !p.isEmpty();
    const bool value = kind == QLatin1String("value");
    const bool isFolder = p.isEmpty() || kind == QLatin1String("folder");
    const QString by = p.isEmpty() ? QString() : madeBy(*m_doc, p);
    m_thingTitle->setText(p.isEmpty() ? tr("Document") : datapath::leafOf(p));
    m_thingTitle->setToolTip(p);
    static const std::map<QString, const char*> kinds{
        {QStringLiteral("folder"), QT_TR_NOOP("Folder")},
        {QStringLiteral("operation"), QT_TR_NOOP("Operation")},
        {QStringLiteral("value"), QT_TR_NOOP("Value")},
        {QStringLiteral("column"), QT_TR_NOOP("Column")},
        {QStringLiteral("grid"), QT_TR_NOOP("2D grid")},
        {QStringLiteral("array"), QT_TR_NOOP("Array")},
        {QStringLiteral("function"), QT_TR_NOOP("Function")}};
    QStringList told;
    if (const auto it = kinds.find(kind); it != kinds.end())
        told << tr(it->second);
    if (!by.isEmpty())
        told << tr("made by the operation %1").arg(by);
    if (dataset)
        if (const DatasetEntry& e = m_doc->datasets().at(p); e.link)
            told << (e.missing.isEmpty() ? tr("read from %1") : tr("missing in %1"))
                        .arg(QFileInfo(e.link->filename()).fileName());
    if (const Variable* v = m_doc->variable(p); v && v->link)
        told << tr("read from %1").arg(QFileInfo(v->link->filename()).fileName());
    if (const QString from = m_doc->dataAttributes(p).copiedFrom; !from.isEmpty())
        told << tr("copied from %1").arg(from);
    m_thingKind->setText(told.join(QStringLiteral(", ")));
    m_open->setVisible(!isFolder);
    m_open->setText(dataset   ? tr("Open in Sheets")
                    : value   ? tr("Open in Variables")
                    : kind == QLatin1String("function") ? tr("Open in Functions")
                                                        : tr("Open in Analysis"));
    const auto put = [](QLineEdit* e, const QString& text) {
        if (!e->hasFocus() || !e->isModified()) {
            e->setText(text);
            e->setModified(false);
        }
    };
    m_form->setRowVisible(m_name, !p.isEmpty());
    put(m_name, datapath::leafOf(p));
    m_name->setReadOnly(!by.isEmpty());
    const DataAttributes a = m_doc->dataAttributes(p);
    m_form->setRowVisible(m_quantity, dataset);
    m_form->setRowVisible(m_unit, dataset || value);
    put(m_quantity, a.quantity);
    put(m_unit, a.unit);
    // its value, or its first
    QString worth;
    if (value) {
        const ValueText v = valueText(*m_doc, p, true);
        worth = v.problem.isEmpty() ? v.text : v.problem;
    } else if (const Function* f = m_doc->function(p)) {
        worth = functionText(*f);
    } else if (m_doc->analysis(p)) {
        worth = summaryText(*m_doc, p, QStringLiteral("\n"));
    }
    m_worth->setText(worth);
    m_form->setRowVisible(m_worth, !worth.isEmpty());
    // the rows it shares
    const bool column = dataset && m_doc->dataset(p)->dimensions() == 1;
    m_form->setRowVisible(m_rows, column && by.isEmpty());
    QStringList with = column ? rowColumns(*m_doc, p) : QStringList();
    with.removeAll(p);
    m_rowsWith->setText(with.isEmpty() ? QString()
                                       : tr("The same rows as %1").arg(with.join(QStringLiteral(", "))));
    m_form->setRowVisible(m_rowsWith, !with.isEmpty());
    const bool rowsTyped = m_rows->lineEdit()->hasFocus() && m_rows->lineEdit()->isModified();
    if (column && !rowsTyped) {
        m_rows->clear();
        for (const DataNode& n : dataChildren(*m_doc, datapath::folderOf(p)))
            if (const auto ds = n.kind == Kind::Dataset ? m_doc->dataset(n.path) : nullptr;
                ds && n.path != p && ds->dimensions() == 1)
                m_rows->addItem(datapath::leafOf(n.path), n.path);
        m_rows->setCurrentIndex(-1);
        m_rows->setEditText(a.rows);
        m_rows->lineEdit()->setModified(false);
    }
    // how it is written, here and elsewhere
    QString written;
    if (!isFolder) {
        const QString in = datapath::folderOf(p);
        const QString here = expressionReference(p, in), top = expressionReference(p, {});
        written = here == top ? here : tr("%1 in its folder, %2 at the top").arg(here, top);
    } else if (!p.isEmpty()) {
        written = tr("/%1 as the data scope of a graph or plot").arg(p);
    }
    m_written->setText(written);
    m_form->setRowVisible(m_written, !written.isEmpty());

    // what it uses, and what uses it
    m_inputs->clear();
    m_uses->clear();
    QStringList inputs;
    if (m_doc->part(p)) {
        inputs = partInputs(*m_doc, p);
    } else if (dataset && by.isEmpty()) {
        const auto ds = m_doc->dataset(p);
        for (const QString& e : datasetExpressions(*ds))
            for (const QString& n : expressionInputs(*m_doc, e, {}, definitionScope(*m_doc, p)))
                if (!inputs.contains(n))
                    inputs << n;
    } else if (!by.isEmpty()) {
        inputs << by;
    }
    for (const QString& n : std::as_const(inputs))
        PartsPane::addUsed(m_inputs, n, {}, n);
    m_inputsTitle->setVisible(!inputs.isEmpty());
    if (isFolder) {
        for (const QString& w : p.isEmpty() ? QStringList() : widgetsIn(*m_doc, p))
            PartsPane::addUsed(m_uses, w, w == QLatin1String("/") ? QString() : w, {});
        m_usesTitle->setText(m_uses->count() ? tr("Shown by") : tr("Not the data scope of any graph"));
        m_usesTitle->setVisible(!p.isEmpty());
    } else {
        std::vector<DatasetReference> all = datasetReferences(*m_doc, p);
        if (m_doc->analysis(p))
            for (const QString& n : analysisOutputs(*m_doc, p))
                for (DatasetReference& r : datasetReferences(*m_doc, n))
                    if (!r.where.contains(p) || r.where.startsWith(QLatin1Char('/')))
                        all.push_back(std::move(r));
        PartsPane::listUses(*m_doc, all, m_uses);
        m_usesTitle->setText(m_uses->count() ? tr("Used in") : tr("Not used yet"));
        m_usesTitle->setVisible(true);
    }
    for (QListWidget* l : {m_inputs, m_uses})
        PartsPane::fitRows(l);
}

void DataPane::open(const QString& path) {
    if (path.isEmpty())
        return;
    // (what an operation makes is in it)
    const QString by = madeBy(*m_doc, path);
    emit openRequested(!by.isEmpty() && !m_doc->dataset(path) ? by : path);
}

bool DataPane::apply(const std::function<std::unique_ptr<Operation>()>& make) {
    try {
        auto op = make();
        if (!op)
            return false;
        m_doc->applyOperation(std::move(op));
        return true;
    } catch (const Error& e) {
        emit errorMessage(e.message());
        return false;
    }
}

void DataPane::typeCell(QTableWidget* table, int row, int column, const QString& text) {
    commitCell(table, row, column, text, 1, 0);
}

void DataPane::commitCell(QTableWidget* table, int row, int column, const QString& text, int down,
                          int right) {
    const QTableWidgetItem* i = table->item(row, column);
    if (!i)
        return;
    const QString path = i->data(kPath).toString();
    const bool same = text == i->data(kTyped).toString();
    const bool dirty = m_dirty;
    if (!same) {
        switch (Field(i->data(kField).toInt())) {
        case NoField:
            break;
        case NameField:
            rename(path, text);
            break;
        case ValueField:
            // (one emptied is no more: a text without anything in it is typed ')
            if (text.trimmed().isEmpty()) {
                if (m_doc->variable(path))
                    apply([&] { return removeDataOperation(*m_doc, {path}); });
            } else {
                // (a new one gets the unit of those it is compared with)
                QString unit;
                if (!m_doc->variable(path))
                    for (int r = 0; r < table->rowCount() && unit.isEmpty(); ++r)
                        if (const QTableWidgetItem* o = table->item(r, column))
                            unit = m_doc->dataAttributes(o->data(kPath).toString()).unit;
                try {
                    m_doc->applyBatch(tr("change value"), [&] {
                        m_doc->applyOperation(typedValueOperation(*m_doc, path, text));
                        if (!unit.isEmpty())
                            m_doc->applyOperation(
                                dataAttributesOperation(*m_doc, {{path, {{}, unit, {}}}}));
                    });
                } catch (const Error& e) {
                    emit errorMessage(e.message());
                }
            }
            break;
        case UnitField:
        case QuantityField: {
            DataAttributes a = m_doc->dataAttributes(path);
            (i->data(kField).toInt() == UnitField ? a.unit : a.quantity) = text.trimmed();
            apply([&] { return dataAttributesOperation(*m_doc, {{path, a}}); });
            break;
        }
        }
    }
    if (dirty || m_dirty)
        refresh();
    // to the next cell, as in a sheet
    if ((down || right) && table->rowCount() > 0) {
        const int r = std::clamp(row + down, 0, table->rowCount() - 1);
        const int c = std::clamp(column + right, 0, table->columnCount() - 1);
        table->setCurrentCell(r, c);
        table->setFocus();
    }
}

QString DataPane::newFolder() {
    const QString path = uniqueDataPath(*m_doc, datapath::joined(folder(), tr("folder")));
    if (!apply([&] { return addFolderOperation(*m_doc, path); }))
        return {};
    select({path});
    if (isVisible() && m_tree->currentItem())
        m_tree->editItem(m_tree->currentItem(), 0);
    return path;
}

QString DataPane::newValue() {
    const QString in = folder();
    const QString path = uniqueDataPath(*m_doc, datapath::joined(in, QStringLiteral("a")));
    if (!apply([&] { return typedValueOperation(*m_doc, path, QStringLiteral("0")); }))
        return {};
    if (m_dirty)
        refresh();
    // its name, then its value, to be typed
    for (int r = 0; r < m_conditions->rowCount(); ++r)
        if (m_conditions->item(r, 0)->data(kPath).toString() == path) {
            m_conditions->setCurrentCell(r, 0);
            if (isVisible()) {
                m_conditions->setFocus();
                m_conditions->editItem(m_conditions->item(r, 0));
            }
        }
    return path;
}

bool DataPane::rename(const QString& path, const QString& name) {
    const QString typed = name.trimmed();
    const auto to = datapath::resolve(typed, datapath::folderOf(path));
    if (path.isEmpty() || !to || typed.contains(QLatin1Char('`')) ||
        !datapath::nameProblem(*to).isEmpty()) {
        if (!path.isEmpty())
            emit errorMessage(tr("“%1” is not a valid name").arg(typed));
        return false;
    }
    if (*to == path)
        return false;
    const QStringList chosen = selected();
    const QString thing = m_thing;
    if (!apply([&] { return moveDataOperation(*m_doc, {{path, *to}}, tr("rename")); }))
        return false;
    // (chosen by its new name)
    const auto now = [&](const QString& p) {
        return p == path                      ? *to
               : datapath::isWithin(p, path) ? *to + p.mid(path.size())
                                              : p;
    };
    QStringList again;
    for (const QString& p : chosen)
        again << now(p);
    select(again);
    if (!thing.isEmpty())
        showThing(now(thing));
    return true;
}

bool DataPane::moveInto(const QStringList& paths, const QString& folder) {
    QStringList moved;
    for (const QString& p : paths)
        moved << (isDataFolder(*m_doc, p) && !m_doc->nameTaken(p) ? p + datapath::kSeparator : p);
    const auto moves = [&] {
        try {
            return movesInto(*m_doc, moved, folder);
        } catch (const Error& e) {
            emit errorMessage(e.message());
            return std::vector<std::pair<QString, QString>>{};
        }
    }();
    if (moves.empty() || !apply([&] { return moveDataOperation(*m_doc, moves, tr("move")); }))
        return false;
    QStringList now;
    for (const auto& m : moves)
        now << datapath::canonical(m.second);
    select(now);
    emit message(tr("%n thing(s) moved to %1", nullptr, int(moves.size())).arg(pathText(folder)));
    return true;
}

bool DataPane::putBefore(const QString& path, const QString& before) {
    if (!apply([&] { return orderDataOperation(*m_doc, path, before); }))
        return false;
    if (m_dirty)
        refresh();
    return true;
}

bool DataPane::moveBy(int places) {
    const QStringList chosen = chosenOwn();
    if (chosen.size() != 1)
        return false;
    const auto all = dataChildren(*m_doc, datapath::folderOf(chosen.first()));
    const auto at = std::find_if(all.begin(), all.end(),
                                 [&](const DataNode& n) { return n.path == chosen.first(); });
    const auto to = at - all.begin() + places;
    if (at == all.end() || to < 0 || to >= std::ssize(all))
        return false;
    const auto before = places < 0 ? to : to + 1;
    return putBefore(chosen.first(),
                     before < std::ssize(all) ? all[size_t(before)].path : QString());
}

void DataPane::duplicateSelected() {
    const QStringList chosen = chosenOwn();
    QStringList made;
    try {
        m_doc->applyBatch(tr("duplicate"), [&] {
            for (const QString& p : chosen) {
                const QString to = uniqueDataPath(*m_doc, p);
                m_doc->applyOperation(copyDataOperation(*m_doc, p, to));
                made << to;
            }
        });
    } catch (const Error& e) {
        emit errorMessage(e.message());
        return;
    }
    if (!made.isEmpty())
        select(made);
}

void DataPane::deleteSelected() {
    const QStringList chosen = chosenOwn();
    if (chosen.isEmpty()) {
        if (!selected().isEmpty() && selected() != QStringList{QString()})
            emit errorMessage(tr("What an operation makes is deleted with it"));
        return;
    }
    // (what else uses it, told rather than asked: undo brings it back)
    std::set<QString> places;
    for (const QString& p : chosen) {
        QStringList names{p};
        for (const DataNode& n : dataDescendants(*m_doc, p))
            if (n.kind != Kind::Folder)
                names << n.path;
        if (names.size() < 200)
            for (const QString& n : std::as_const(names))
                for (const DatasetReference& r : datasetReferences(*m_doc, n))
                    if (const QString from = r.where.section(QLatin1Char(' '), 1);
                        from.isEmpty() || std::none_of(chosen.begin(), chosen.end(), [&](const QString& c) {
                            return from == c || datapath::isWithin(from, c);
                        }))
                        places.insert(r.where);
    }
    const QString in = datapath::folderOf(chosen.first());
    if (!apply([&] { return removeDataOperation(*m_doc, chosen); }))
        return;
    select({isDataFolder(*m_doc, in) ? in : QString()});
    if (!places.empty())
        emit message(tr("Deleted; %n place(s) used it (undo brings it back).", nullptr,
                        int(places.size())));
}

QMenu* DataPane::createMenu() {
    auto* menu = new QMenu(this);
    const auto add = [&](const char* name, const QString& text, auto fn,
                         const QKeySequence& key = {}) {
        QAction* a = menu->addAction(text, this, fn);
        a->setObjectName(QLatin1String(name));
        a->setShortcut(key);
        return a;
    };
    const QStringList own = chosenOwn(), chosen = selected(), folders = chosenFolders();
    const bool one = chosen.size() == 1 && !chosen.first().isEmpty();
    if (one && folders.isEmpty())
        add("MenuOpen", m_open->text(), [this, p = chosen.first()] { open(p); });
    if (folders.size() == 1 && one) {
        add("MenuPutOnGraph", tr("Put on a graph…"),
            [this, f = folders.first()] { emit putOnGraphRequested(f); });
        if (!m_sheet->isHidden())
            add("MenuOpenSheet", tr("Open in Sheets"),
                [this, f = folders.first()] { emit sheetRequested(f); });
    }
    QStringList datasets;
    for (const QString& p : chosen)
        if (m_doc->dataset(p))
            datasets << p;
    if (!datasets.isEmpty())
        add("MenuPlot", tr("Plot…"), [this, datasets] { emit plotRequested(datasets); });
    if (!menu->isEmpty())
        menu->addSeparator();
    add("MenuNewFolder", tr("New folder"), [this] { newFolder(); });
    add("MenuNewValue", tr("New value"), [this] { newValue(); });
    add("MenuImport", tr("Import into this folder…"), [this] { emit importRequested(folder()); });
    if (own.isEmpty())
        return menu;
    menu->addSeparator();
    if (own.size() == 1)
        add("MenuRename", tr("Rename"), [this] {
            if (QTreeWidgetItem* i = m_tree->currentItem())
                m_tree->editItem(i, 0);
        }, QKeySequence(Qt::Key_F2));
    add("MenuDuplicate", tr("Duplicate"), [this] { duplicateSelected(); },
        QKeySequence(tr("Ctrl+D")));
    add("MenuMove", tr("Move to folder…"), [this, own] {
        QStringList to{QStringLiteral("/")};
        for (const DataNode& n : dataDescendants(*m_doc, {}))
            if (n.kind == Kind::Folder &&
                std::none_of(own.begin(), own.end(), [&](const QString& p) {
                    return n.path == p || datapath::isWithin(n.path, p);
                }))
                to << n.path;
        bool ok = false;
        const QString f = QInputDialog::getItem(this, tr("Move"), tr("Folder (/ for the top level):"),
                                                to, 0, true, &ok);
        if (ok)
            moveInto(own, datapath::canonical(f));
    });
    if (own.size() == 1) {
        add("MenuUp", tr("Move up"), [this] { moveBy(-1); }, QKeySequence(tr("Alt+Up")));
        add("MenuDown", tr("Move down"), [this] { moveBy(1); }, QKeySequence(tr("Alt+Down")));
    }
    add("MenuDelete", tr("Delete"), [this] { deleteSelected(); }, QKeySequence::Delete);
    return menu;
}

} // namespace feusz::app
