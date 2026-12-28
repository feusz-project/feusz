// SPDX-License-Identifier: GPL-3.0-or-later
// The user's plugins in the window (dev_log/plugin_spec.md): which there
// are, which are switched on, and their readers as they were when they were
// last loaded, so that menus, dialogs and dropped files need no Python.
#pragma once

#include "core/importplugins.h"

#include <QObject>
#include <QStringList>

#include <map>
#include <vector>

namespace feusz::app {

class UserPlugins : public QObject {
    Q_OBJECT

public:
    static UserPlugins& instance();

    // At the start of the program: those switched on in the preferences and,
    // for this run, `files`; or `none` at all
    void start(const QStringList& files, bool none);
    bool isOff() const { return m_none; }

    // The folder whose files and folders are offered (it may not be there)
    static QString folder();
    // Every one there is: those of the folder, those added from elsewhere
    // and those of this run
    QStringList files() const;
    QStringList enabled() const;
    bool isForThisRun(const QString& file) const;
    // Kept in the preferences, and used from now on
    void setEnabled(const QStringList& enabled, const QStringList& added);

    // Those in use as they were when last loaded
    std::vector<UserPlugin> plugins() const;
    // The reader named so, and the file of its plugin; null if not in use
    const ImportPluginInfo* reader(const QString& name, QString* file = nullptr) const;
    // What operation `name` is called; empty if it is not one in use
    QString operationTitle(const QString& name) const;
    // What was found when loading the plugin (it is kept for the next start)
    void update(const UserPlugin& plugin);
    // Loads those not loaded since they changed, on a thread
    void refresh();

    // Tells whether the file, or one of the folder, changed
    static QString stamp(const QString& file);
    static bool same(const QString& a, const QString& b);

signals:
    // others are in use, or the readers of one are others
    void changed();

private:
    struct Known {
        UserPlugin plugin;
        QString stamp; // empty: to be loaded again
    };
    UserPlugins() = default;
    void use();
    void load() const;
    void save() const;
    Known* known(const QString& file) const;

    QStringList m_run;
    bool m_none = false;
    bool m_refreshing = false;
    mutable bool m_loaded = false;
    mutable std::vector<Known> m_known;
};

} // namespace feusz::app
