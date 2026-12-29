// SPDX-License-Identifier: GPL-3.0-or-later
#include "stylesheetdialog.h"

#include "recentfilesbutton.h"

#include "core/document.h"
#include "core/error.h"
#include "core/linkedfile.h"
#include "core/setting.h"
#include "core/vszreader.h"
#include "core/vszwriter.h"
#include "core/widget.h"
#include "icons.h"
#include "insertgroups.h"
#include "propertyeditor.h"
#include "translation.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace feusz::app {

StylesheetDialog::StylesheetDialog(Document* doc, QWidget* parent) : QDialog(parent), m_doc(doc) {
    setObjectName(QStringLiteral("StylesheetDialog"));
    setWindowTitle(tr("Edit default styles"));
    resize(760, 620);

    // Veusz fillStyleList(): the stylesheet's groups
    m_styles = new QListWidget(this);
    m_styles->setObjectName(QStringLiteral("StylesList"));
    m_styles->setMinimumWidth(100);
    fillStyles();

    m_properties = new PropertyEditor(m_doc, PropertyEditor::Mode::Properties, this);
    m_properties->setObjectName(QStringLiteral("StyleProperties"));
    // Veusz: a TabbedFormatting, as for a widget
    m_formatting = new FormattingTabs(m_doc, this);
    m_formatting->setObjectName(QStringLiteral("StyleFormatting"));
    auto* propertiesBox = new QGroupBox(tr("Properties"), this);
    (new QVBoxLayout(propertiesBox))->addWidget(m_properties);
    auto* formattingBox = new QGroupBox(tr("Formatting"), this);
    (new QVBoxLayout(formattingBox))->addWidget(m_formatting);
    auto* settings = new QSplitter(Qt::Vertical, this);
    settings->addWidget(propertiesBox);
    settings->addWidget(formattingBox);
    // (halves: the tabs ask for less than they need)
    settings->setStretchFactor(0, 1);
    settings->setStretchFactor(1, 1);
    settings->setSizes({1000, 1000});
    auto* split = new QSplitter(this);
    split->addWidget(m_styles);
    split->addWidget(settings);
    split->setStretchFactor(1, 1);

    connect(m_styles, &QListWidget::currentRowChanged, this, &StylesheetDialog::showStyle);
    m_styles->setCurrentRow(1); // (after the first heading)

    auto* save = new QPushButton(tr("Save…"), this);
    save->setToolTip(tr("Save the default styles to a file, for other documents"));
    auto* load = new QPushButton(tr("Load…"), this);
    load->setToolTip(tr("Use the default styles of a file: any .fsz or .fszh5 document, or a "
                       "stylesheet of Veusz"));
    auto* recent = new RecentFilesButton(QStringLiteral("stylesheetdialog_recent"), this);
    connect(save, &QPushButton::clicked, this, [this, recent] {
        QString f = QFileDialog::getSaveFileName(this, tr("Save stylesheet"), {},
                                                       tr("Default styles (*.fsz)"));
        if (f.isEmpty())
            return;
        if (QFileInfo(f).suffix().isEmpty())
            f += QStringLiteral(".fsz");
        if (const QString e = saveTo(f); !e.isEmpty())
            QMessageBox::critical(this, tr("Error - Feusz"),
                                  tr("Unable to save '%1'\n\n%2").arg(f, e));
        else
            recent->addFile(f);
    });
    const auto loadFile = [this, recent](const QString& f) {
        QString warning;
        if (const QString e = loadFrom(f, &warning); !e.isEmpty()) {
            QMessageBox::critical(this, tr("Error - Feusz"),
                                  tr("Unable to load '%1'\n\n%2").arg(f, e));
            return;
        }
        recent->addFile(f);
        if (!warning.isEmpty())
            QMessageBox::information(this, tr("Load stylesheet"),
                                     tr("%1 was loaded with the following limitations:\n\n%2")
                                         .arg(QFileInfo(f).fileName(), warning));
    };
    connect(load, &QPushButton::clicked, this, [this, loadFile] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Load stylesheet"), {},
                                                       styleFileFilter());
        if (!f.isEmpty())
            loadFile(f);
    });
    // Veusz recentButton: the files last saved or loaded here
    connect(recent, &RecentFilesButton::fileChosen, this, loadFile);
    // (Veusz: the close button is not a default, it would take the
    // enter key from the editors)
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setAutoDefault(false);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(save);
    bottom->addWidget(load);
    bottom->addWidget(recent);
    bottom->addStretch();
    bottom->addWidget(buttons);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(split, 1);
    layout->addLayout(bottom);
}

StylesheetDialog::~StylesheetDialog() = default;

QString StylesheetDialog::styleFileFilter() {
    return tr("Documents with default styles (*.fsz *.fszh5);;Veusz stylesheet (*.vst)");
}

void StylesheetDialog::fillStyles() {
    // (Veusz lists them by name; here as the Insert menu groups them)
    QList<const SettingsGroup*> styles;
    for (const auto& node : m_doc->root()->settings().children())
        if (node->isGroup() && node->name() == QLatin1String("StyleSheet"))
            for (const auto& style : static_cast<const SettingsGroup*>(node.get())->children())
                if (style->isGroup())
                    styles << static_cast<const SettingsGroup*>(style.get());

    const auto add = [this, &styles](const QString& heading, const QStringList& names) {
        bool first = true;
        for (const QString& name : names) {
            const auto at = std::find_if(styles.begin(), styles.end(),
                                         [&](const SettingsGroup* g) { return g->name() == name; });
            if (at == styles.end())
                continue;
            const SettingsGroup* g = *at;
            styles.erase(at);
            if (std::exchange(first, false)) {
                auto* h = new QListWidgetItem(heading, m_styles);
                h->setFlags(Qt::NoItemFlags);
                QFont f = m_styles->font();
                f.setBold(true);
                h->setFont(f);
            }
            auto* item = new QListWidgetItem(
                g->usertext().isEmpty() ? g->name() : specText(g->usertext()), m_styles);
            item->setData(Qt::UserRole, g->name());
            // Veusz StylesheetDialog: each with its group's icon
            if (!g->pixmap().isEmpty())
                item->setIcon(icon(g->pixmap()));
        }
    };
    add(tr("General"), {QStringLiteral("Line"), QStringLiteral("Font"), QStringLiteral("document"),
                        QStringLiteral("page")});
    for (const InsertGroup& group : insertGroups()) {
        QStringList names;
        for (const auto& part : group.parts)
            names += part.types;
        // (no Insert command of its own: an operation adds it)
        if (const qsizetype i = names.indexOf(QLatin1String("function")); i >= 0)
            names.insert(i, QStringLiteral("fit"));
        add(insertText(group.title), names);
    }
    // (none is left out, whatever the menu has)
    QStringList rest;
    for (const SettingsGroup* g : std::as_const(styles))
        rest << g->name();
    add(tr("Other"), rest);
}

void StylesheetDialog::showStyle() {
    // Veusz slotStyleItemChanged()
    const QListWidgetItem* item = m_styles->currentItem();
    if (!item)
        return;
    const QString group = QStringLiteral("StyleSheet/") + item->data(Qt::UserRole).toString();
    const QString root = m_doc->root()->path();
    m_properties->setGroup(root, group);
    m_formatting->setGroup(root, group);
}

QString StylesheetDialog::saveTo(const QString& filename) const {
    try {
        saveStyleFile(*m_doc, filename);
    } catch (const Error& e) {
        return e.message();
    }
    return {};
}

QString StylesheetDialog::loadFrom(const QString& filename, QString* warning) {
    try {
        const QString w = loadStyleFile(*m_doc, filename, tr("load stylesheet"));
        if (warning)
            *warning = w;
    } catch (const Error& e) {
        return e.message();
    }
    return {};
}

} // namespace feusz::app
