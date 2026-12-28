// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/plugin_spec.md) The Plugins tab of the preferences: the
// user's plugins, which of them are switched on, and what is wrong with
// those that cannot be used.
#pragma once

#include "core/expression.h"
#include "core/importplugins.h"

#include <QStringList>
#include <QWidget>

#include <map>

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace feusz::app {

class PluginsPage : public QWidget {
    Q_OBJECT

public:
    explicit PluginsPage(QWidget* parent = nullptr);

    // One added from elsewhere: a Python file, or a folder with __init__.py
    void addPlugin(const QString& file);
    // What is ticked is kept in the preferences, and used
    void accept();

protected:
    // (their files are read when the page is first shown, by Python)
    void showEvent(QShowEvent* event) override;

private:
    void fill();
    QTreeWidgetItem* addRow(const QString& file);
    // Shows the plugin as it is; with `run` its file is run first, in the
    // background. Whether that was not cancelled
    bool check(QTreeWidgetItem* item, ExpressionEvaluator::PluginRun run);
    void showState(QTreeWidgetItem* item);
    void showDetails();
    void toggled(QTreeWidgetItem* item);

    QTreeWidget* m_list;
    QLabel* m_details;
    QWidget* m_commandRow;
    QLineEdit* m_command;
    QPushButton* m_remove;
    QPushButton* m_reload;
    bool m_filled = false;
    std::map<QTreeWidgetItem*, UserPlugin> m_plugins;
};

} // namespace feusz::app
