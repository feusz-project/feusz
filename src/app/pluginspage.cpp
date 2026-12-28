// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginspage.h"

#include "backgroundwork.h"
#include "userplugins.h"

#include "core/preferences.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <atomic>
#include <utility>

namespace feusz::app {

namespace {
enum Column { Name, Version, Status };
constexpr int kFile = Qt::UserRole;
} // namespace

PluginsPage::PluginsPage(QWidget* parent) : QWidget(parent) {
    auto* about = new QLabel(
        tr("Plugins are Python programs that read other kinds of files. One that is switched on "
           "can do anything that you can do on this computer: switch on only those you trust."),
        this);
    about->setWordWrap(true);
    auto* off = new QLabel(tr("No plugin is used now, as Feusz was started with --no-plugins."),
                           this);
    off->setObjectName(QStringLiteral("PluginsOff"));
    off->setWordWrap(true);
    off->setVisible(UserPlugins::instance().isOff());
    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("PluginList"));
    m_list->setHeaderLabels({tr("Plugin"), tr("Version"), tr("State")});
    m_list->setRootIsDecorated(false);
    m_list->setMinimumHeight(8 * m_list->fontMetrics().height());
    m_details = new QLabel(this);
    m_details->setObjectName(QStringLiteral("PluginDetails"));
    m_details->setWordWrap(true);
    m_details->setTextFormat(Qt::PlainText);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_details->setMinimumHeight(5 * m_details->fontMetrics().lineSpacing());
    // what installs a library that is missing
    m_commandRow = new QWidget(this);
    m_command = new QLineEdit(m_commandRow);
    m_command->setObjectName(QStringLiteral("PluginCommand"));
    m_command->setReadOnly(true);
    m_command->setToolTip(tr("Run this in a terminal with any Python that has pip, then press "
                             "Reload"));
    auto* copy = new QPushButton(tr("Copy Command"), m_commandRow);
    auto* cl = new QHBoxLayout(m_commandRow);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->addWidget(m_command, 1);
    cl->addWidget(copy);
    m_commandRow->hide();

    auto* addFile = new QPushButton(tr("Add File…"), this);
    addFile->setObjectName(QStringLiteral("AddPluginFile"));
    auto* addFolder = new QPushButton(tr("Add Folder…"), this);
    addFolder->setToolTip(tr("Add a plugin of several files: a folder with a file __init__.py"));
    m_remove = new QPushButton(tr("Remove"), this);
    m_remove->setObjectName(QStringLiteral("RemovePlugin"));
    m_remove->setToolTip(tr("Take a plugin added from elsewhere off this list. Its file stays"));
    m_reload = new QPushButton(tr("Reload"), this);
    m_reload->setObjectName(QStringLiteral("ReloadPlugin"));
    m_reload->setToolTip(tr("Run the plugin's file again, for instance after installing a "
                            "library. A change of the file itself is noticed without this"));
    auto* open = new QPushButton(tr("Open Plugin Folder"), this);
    open->setToolTip(tr("Files and folders put there are listed here"));
    auto* buttons = new QVBoxLayout;
    for (QPushButton* b : {addFile, addFolder, m_remove, m_reload, open})
        buttons->addWidget(b);
    buttons->addStretch();
    auto* row = new QHBoxLayout;
    row->addWidget(m_list, 1);
    row->addLayout(buttons);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(about);
    layout->addWidget(off);
    layout->addLayout(row, 1);
    layout->addWidget(m_details);
    layout->addWidget(m_commandRow);

    connect(copy, &QPushButton::clicked, this,
            [this] { QGuiApplication::clipboard()->setText(m_command->text()); });
    connect(addFile, &QPushButton::clicked, this, [this] {
        addPlugin(
            QFileDialog::getOpenFileName(this, tr("Add a plugin"), {}, tr("Python files (*.py)")));
    });
    connect(addFolder, &QPushButton::clicked, this,
            [this] { addPlugin(QFileDialog::getExistingDirectory(this, tr("Add a plugin"))); });
    connect(open, &QPushButton::clicked, this, [] {
        QDir().mkpath(UserPlugins::folder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(UserPlugins::folder()));
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        if (QTreeWidgetItem* item = m_list->currentItem()) {
            m_plugins.erase(item);
            delete item;
        }
        showDetails();
    });
    connect(m_reload, &QPushButton::clicked, this, [this] {
        if (QTreeWidgetItem* item = m_list->currentItem())
            check(item, ExpressionEvaluator::PluginRun::Again);
    });
    connect(m_list, &QTreeWidget::currentItemChanged, this, &PluginsPage::showDetails);
    connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (column == Name)
            toggled(item);
    });
    showDetails();
}

void PluginsPage::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    fill();
}

void PluginsPage::fill() {
    if (std::exchange(m_filled, true))
        return;
    for (const QString& f : UserPlugins::instance().files())
        addRow(f);
    m_list->resizeColumnToContents(Name);
    m_list->setCurrentItem(m_list->topLevelItem(0));
    showDetails();
}

QTreeWidgetItem* PluginsPage::addRow(const QString& file) {
    const UserPlugins& all = UserPlugins::instance();
    QTreeWidgetItem* item = nullptr;
    {
        const QSignalBlocker block(m_list);
        const bool run = all.isForThisRun(file);
        bool on = run;
        // (what is kept is shown, also when none is used)
        for (const QString& f :
             Preferences::instance().value(QStringLiteral("plugins_enabled")).toStringList())
            on = on || UserPlugins::same(f, file);
        item = new QTreeWidgetItem(m_list);
        item->setData(Name, kFile, file);
        item->setToolTip(Name, QDir::toNativeSeparators(file));
        item->setCheckState(Name, on ? Qt::Checked : Qt::Unchecked);
        if (run)
            item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
    }
    check(item, ExpressionEvaluator::PluginRun::No);
    return item;
}

void PluginsPage::addPlugin(const QString& file) {
    if (file.isEmpty())
        return;
    fill();
    for (int i = 0; i < m_list->topLevelItemCount(); ++i)
        if (UserPlugins::same(m_list->topLevelItem(i)->data(Name, kFile).toString(), file)) {
            m_list->setCurrentItem(m_list->topLevelItem(i));
            return;
        }
    m_list->setCurrentItem(addRow(QFileInfo(file).absoluteFilePath()));
    m_list->resizeColumnToContents(Name);
}

bool PluginsPage::check(QTreeWidgetItem* item, ExpressionEvaluator::PluginRun run) {
    const QString file = item->data(Name, kFile).toString();
    UserPlugin found;
    found.path = file;
    found.problem = tr("this build of Feusz has no Python");
    bool done = true;
    if (ExpressionEvaluator* e = expressionEvaluator()) {
        if (run == ExpressionEvaluator::PluginRun::No)
            found = e->userPlugin(file, run);
        else
            done = runInBackground(
                window(), tr("Loading %1…").arg(QFileInfo(file).fileName()), 0,
                [&](const std::atomic<bool>&, std::atomic<int>&) {
                    found = e->userPlugin(file, run);
                });
    }
    if (!done)
        return false;
    if (run != ExpressionEvaluator::PluginRun::No)
        UserPlugins::instance().update(found);
    m_plugins[item] = found;
    showState(item);
    return true;
}

void PluginsPage::showState(QTreeWidgetItem* item) {
    const UserPlugin& p = m_plugins[item];
    const bool on = item->checkState(Name) == Qt::Checked;
    const QSignalBlocker block(m_list);
    item->setText(Name, p.name.isEmpty() ? QFileInfo(p.path).fileName() : p.name);
    item->setText(Version, p.version);
    item->setText(Status, !p.problem.isEmpty() ? tr("Cannot be used")
                          : !on                ? tr("Off")
                          : UserPlugins::instance().isForThisRun(p.path) ? tr("On for this run")
                                                                          : tr("On"));
    m_list->viewport()->update();
    showDetails();
}

void PluginsPage::showDetails() {
    const QTreeWidgetItem* item = m_list->currentItem();
    const auto found = m_plugins.find(m_list->currentItem());
    const bool there = item && found != m_plugins.end();
    m_reload->setEnabled(there && item->checkState(Name) == Qt::Checked);
    // (those of the folder and of this run are always listed)
    m_remove->setEnabled(there && !UserPlugins::instance().isForThisRun(found->second.path) &&
                         !UserPlugins::same(QFileInfo(found->second.path).path(),
                                            UserPlugins::folder()));
    m_commandRow->setVisible(there && !found->second.command.isEmpty());
    if (!there) {
        m_details->setText(m_list->topLevelItemCount()
                               ? QString()
                               : tr("There are no plugins. Add a file, or put it in the folder of "
                                    "plugins."));
        return;
    }
    const UserPlugin& p = found->second;
    QStringList lines{QDir::toNativeSeparators(p.path)};
    if (!p.id.isEmpty())
        lines << tr("Id: %1").arg(p.id);
    if (!p.command.isEmpty())
        lines << tr("This plugin cannot be used: %1. Install that with this command:")
                     .arg(p.problem.section(QStringLiteral(". Install with"), 0, 0));
    else if (!p.problem.isEmpty())
        lines << tr("Problem: %1").arg(p.problem);
    for (const ImportPluginInfo& r : p.readers)
        lines << tr("Reads: %1 %2").arg(r.title, r.extensions.join(QLatin1Char(' '))).trimmed();
    for (const UserPlugin::Operation& o : p.operations)
        lines << tr("Calculates: %1").arg(o.title);
    m_command->setText(p.command);
    m_command->setCursorPosition(0);
    m_details->setText(lines.join(QLatin1Char('\n')));
}

void PluginsPage::toggled(QTreeWidgetItem* item) {
    m_list->setCurrentItem(item);
    if (item->checkState(Name) != Qt::Checked || UserPlugins::instance().isOff()) {
        showState(item);
        return;
    }
    // (loaded at once, so that what is wrong is seen here)
    if (!check(item, ExpressionEvaluator::PluginRun::IfNeeded)) {
        const QSignalBlocker block(m_list);
        item->setCheckState(Name, Qt::Unchecked);
        m_list->viewport()->update();
    }
}

void PluginsPage::accept() {
    if (!m_filled)
        return;
    QStringList enabled, added;
    const UserPlugins& all = UserPlugins::instance();
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        const QTreeWidgetItem* item = m_list->topLevelItem(i);
        const QString file = item->data(Name, kFile).toString();
        if (all.isForThisRun(file))
            continue;
        if (item->checkState(Name) == Qt::Checked)
            enabled << file;
        if (!UserPlugins::same(QFileInfo(file).path(), UserPlugins::folder()))
            added << file;
    }
    UserPlugins::instance().setEnabled(enabled, added);
}

} // namespace feusz::app
