// SPDX-License-Identifier: GPL-3.0-or-later
#include "definitionsdialog.h"

#include "recentfilesbutton.h"

#include "core/document.h"
#include "core/error.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace feusz::app {

namespace {

using Kind = DefinitionItem::Kind;
constexpr int ItemRole = Qt::UserRole;

} // namespace

QString DefinitionsDialog::filter() {
    return tr("Documents (*.fsz *.vsz *.fszh5 *.vszh5 *.png *.svg);;All files (*)");
}

DefinitionsDialog::DefinitionsDialog(Document* doc, QList<Kind> kinds, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_kinds(std::move(kinds)) {
    setObjectName(QStringLiteral("DefinitionsDialog"));
    setWindowTitle(tr("Import definitions"));
    resize(620, 460);

    m_name = new QLabel(this);
    m_name->setTextFormat(Qt::PlainText);
    auto* browse = new QPushButton(tr("&Browse…"), this);
    m_recent = new RecentFilesButton(QStringLiteral("customdialog_recent"), this);
    auto* top = new QHBoxLayout;
    top->addWidget(m_name, 1);
    top->addWidget(browse);
    top->addWidget(m_recent);

    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("DefinitionList"));
    m_list->setHeaderLabels({tr("Name"), tr("Definition"), tr("In this document")});
    m_list->setUniformRowHeights(true);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    connect(m_list, &QTreeWidget::itemChanged, this, &DefinitionsDialog::itemChanged);

    m_there = new QComboBox(this);
    m_there->setObjectName(QStringLiteral("DefinitionsThere"));
    m_there->addItem(tr("Keep those of this document"), int(IfThere::Keep));
    m_there->addItem(tr("Replace them"), int(IfThere::Replace));
    m_there->addItem(tr("Take the new ones under other names"), int(IfThere::Rename));
    m_there->setItemData(1, tr("Datasets, and what operations make, are not replaced: the new ones "
                               "get other names"), Qt::ToolTipRole);
    connect(m_there, &QComboBox::currentIndexChanged, this, &DefinitionsDialog::update);
    m_thereText = new QLabel(this);
    m_thereText->setBuddy(m_there);
    auto* there = new QHBoxLayout;
    there->addWidget(m_thereText);
    there->addWidget(m_there, 1);

    m_warnings = new QLabel(this);
    m_warnings->setObjectName(QStringLiteral("DefinitionsWarnings"));
    m_warnings->setTextFormat(Qt::PlainText);
    m_warnings->setWordWrap(true);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_ok = buttons->addButton(tr("&Import"), QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_warnings);
    layout->addLayout(there);
    layout->addWidget(buttons);

    const auto show = [this](const QString& f) {
        if (f.isEmpty())
            return;
        if (const QString e = open(f); !e.isEmpty())
            QMessageBox::warning(this, tr("Error - Feusz"),
                                 tr("Unable to load '%1'\n\n%2").arg(f, e));
    };
    connect(browse, &QPushButton::clicked, this, [this, show] {
        show(QFileDialog::getOpenFileName(this, tr("Import definitions"), {}, filter()));
    });
    connect(m_recent, &RecentFilesButton::fileChosen, this, show);
    update();
}

DefinitionsDialog::~DefinitionsDialog() = default;

QString DefinitionsDialog::open(const QString& filename) {
    try {
        m_file = readDefinitionFile(filename);
    } catch (const Error& e) {
        return e.message();
    }
    m_recent->addFile(filename);
    m_name->setText(tr("From %1").arg(QFileInfo(filename).fileName()));
    m_name->setToolTip(filename);
    m_items = definitionsOf(*m_file.contents);
    m_rows.assign(m_items.size(), nullptr);
    {
        const QScopedValueRollback<bool> updating(m_updating, true);
        m_list->clear();
        for (const auto& [kind, text] :
             {std::pair{Kind::Variable, tr("Variables")}, std::pair{Kind::Function, tr("Functions")},
              std::pair{Kind::Import, tr("From Python modules")},
              std::pair{Kind::Color, tr("Named colors")},
              std::pair{Kind::ColorMap, tr("Color maps")}}) {
            QTreeWidgetItem* group = nullptr;
            for (size_t i = 0; i < m_items.size(); ++i) {
                const DefinitionItem& d = m_items[i];
                if (d.kind != kind)
                    continue;
                if (!group) {
                    group = new QTreeWidgetItem(m_list, {text});
                    group->setFlags(group->flags() | Qt::ItemIsUserCheckable |
                                    Qt::ItemIsAutoTristate);
                    group->setExpanded(true);
                }
                auto* row = new QTreeWidgetItem(group, {d.name, d.value});
                row->setFlags((row->flags() | Qt::ItemIsUserCheckable | Qt::ItemNeverHasChildren) &
                              ~Qt::ItemIsDropEnabled);
                row->setCheckState(0, Qt::Unchecked);
                row->setData(0, ItemRole, qulonglong(i));
                row->setToolTip(1, d.value);
                m_rows[i] = row;
            }
        }
        for (size_t i = 0; i < m_items.size(); ++i)
            if (m_kinds.contains(m_items[i].kind))
                setChecked(i, true);
    }
    // (a file may have many)
    constexpr qsizetype kMost = 5;
    QStringList told = m_file.warnings.mid(0, kMost);
    if (m_file.warnings.size() > kMost)
        told << QStringLiteral("…");
    m_warnings->setText(told.isEmpty()
                            ? QString()
                            : tr("Left out, as the file is read and never run:") +
                                  QLatin1Char('\n') + told.join(QLatin1Char('\n')));
    if (m_items.empty())
        m_warnings->setText(tr("There are no variables, functions or colors in this file.") +
                            (told.isEmpty() ? QString() : QLatin1Char('\n') + m_warnings->text()));
    update();
    return {};
}

void DefinitionsDialog::setChecked(size_t item, bool on) {
    QTreeWidgetItem* row = m_rows[item];
    row->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
    if (!on)
        return;
    // (with what it uses)
    for (const size_t used : m_items[item].uses)
        if (m_rows[used]->checkState(0) != Qt::Checked)
            setChecked(used, true);
}

void DefinitionsDialog::itemChanged(QTreeWidgetItem* item) {
    if (m_updating)
        return;
    {
        const QScopedValueRollback<bool> updating(m_updating, true);
        // (a heading changes its own, which are told of one by one)
        if (const QVariant i = item->data(0, ItemRole); i.isValid())
            setChecked(size_t(i.toULongLong()), item->checkState(0) == Qt::Checked);
        else
            for (int n = 0; n < item->childCount(); ++n)
                if (item->child(n)->checkState(0) == Qt::Checked)
                    setChecked(size_t(item->child(n)->data(0, ItemRole).toULongLong()), true);
    }
    update();
}

std::vector<size_t> DefinitionsDialog::chosen() const {
    std::vector<size_t> out;
    for (size_t i = 0; i < m_rows.size(); ++i)
        if (m_rows[i]->checkState(0) == Qt::Checked)
            out.push_back(i);
    return out;
}

void DefinitionsDialog::update() {
    const QScopedValueRollback<bool> updating(m_updating, true);
    const auto there = IfThere(m_there->currentData().toInt());
    int clashes = 0, take = 0;
    for (size_t i = 0; i < m_items.size(); ++i) {
        const bool used = hasDefinition(*m_doc, m_items[i]);
        const bool on = m_rows[i]->checkState(0) == Qt::Checked;
        const bool import = m_items[i].kind == Kind::Import;
        m_rows[i]->setText(2, used ? tr("there already") : QString());
        clashes += used && on && !import;
        take += on && !(used && (import || there == IfThere::Keep));
    }
    m_thereText->setText(tr("%n name(s) used in this document already:", nullptr, clashes));
    m_thereText->setVisible(clashes > 0);
    m_there->setVisible(clashes > 0);
    m_warnings->setVisible(!m_warnings->text().isEmpty());
    m_ok->setEnabled(take > 0);
}

QString DefinitionsDialog::take() {
    const std::vector<size_t> items = chosen();
    try {
        m_taken = takeDefinitions(*m_doc, *m_file.contents, items,
                                  IfThere(m_there->currentData().toInt()));
    } catch (const Error& e) {
        return e.message();
    }
    for (const size_t i : items)
        if (m_kinds.contains(m_items[i].kind) && m_first.isEmpty())
            m_first = m_items[i].name;
    return {};
}

void DefinitionsDialog::accept() {
    if (const QString e = take(); !e.isEmpty()) {
        QMessageBox::warning(this, tr("Error - Feusz"), e);
        // (names were changed for it: read again)
        open(m_name->toolTip());
        return;
    }
    QDialog::accept();
}

} // namespace feusz::app
