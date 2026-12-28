// SPDX-License-Identifier: GPL-3.0-or-later
// Which plugin ran when Feusz ended (dev_log/plugin_spec.md): a plugin's
// code can end the program, or never return so that it is killed. While it
// runs a file has its name; one left by a program that is gone tells it.
#pragma once

#include <QString>
#include <QStringList>

namespace feusz {

// Where the marks are kept. Nothing is marked before it is set (as in
// Python programs using Feusz, which are the user's to run).
void setPluginMarkDir(const QString& dir);

// The plugin in the file `plugin` runs while this is there
class PluginMark {
public:
    explicit PluginMark(const QString& plugin);
    ~PluginMark();
    PluginMark(const PluginMark&) = delete;
    PluginMark& operator=(const PluginMark&) = delete;

private:
    QString m_file;
};

// Those of this program are removed: it ends as it should
void clearPluginMarks();

// The plugins that ran when programs that are gone ended, each once. Their
// marks are removed.
QStringList takeLeftPluginMarks();

} // namespace feusz
