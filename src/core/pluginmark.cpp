// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/pluginmark.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QUuid>

#include <memory>
#include <mutex>

namespace feusz {

namespace {

struct Marks {
    std::mutex mutex;
    QString dir;
    // held as long as this program runs, once it has marked something
    std::unique_ptr<QLockFile> lock;
    QString base;
    int count = 0;
};

Marks& marks() {
    static Marks m;
    return m;
}

} // namespace

void setPluginMarkDir(const QString& dir) {
    Marks& m = marks();
    const std::lock_guard<std::mutex> guard(m.mutex);
    m.dir = dir;
    m.lock.reset();
    m.base.clear();
}

PluginMark::PluginMark(const QString& plugin) {
    Marks& m = marks();
    const std::lock_guard<std::mutex> guard(m.mutex);
    if (m.dir.isEmpty())
        return;
    if (!m.lock) {
        if (!QDir().mkpath(m.dir))
            return;
        m.base = QDir(m.dir).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
        auto lock = std::make_unique<QLockFile>(m.base + QStringLiteral(".lock"));
        lock->setStaleLockTime(0); // (only if its program is gone)
        if (!lock->tryLock(0))
            return;
        m.lock = std::move(lock);
    }
    const QString name = QStringLiteral("%1.%2.mark").arg(m.base).arg(++m.count);
    QFile f(name);
    // (without a mark the plugin still runs)
    if (f.open(QIODevice::WriteOnly) && f.write(plugin.toUtf8()) >= 0)
        m_file = name;
}

PluginMark::~PluginMark() {
    if (!m_file.isEmpty())
        QFile::remove(m_file);
}

void clearPluginMarks() {
    Marks& m = marks();
    const std::lock_guard<std::mutex> guard(m.mutex);
    if (m.base.isEmpty())
        return;
    const QFileInfo base(m.base);
    for (const QString& name :
         base.dir().entryList({base.fileName() + QStringLiteral(".*.mark")}, QDir::Files))
        base.dir().remove(name);
}

QStringList takeLeftPluginMarks() {
    Marks& m = marks();
    const std::lock_guard<std::mutex> guard(m.mutex);
    QStringList out;
    if (m.dir.isEmpty())
        return out;
    const QDir dir(m.dir);
    for (const QString& lockName : dir.entryList({QStringLiteral("*.lock")}, QDir::Files)) {
        const QString base = dir.filePath(lockName.chopped(5));
        if (base == m.base)
            continue;
        QLockFile lock(base + QStringLiteral(".lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0))
            continue; // (it still runs)
        const QString pattern = lockName.chopped(5) + QStringLiteral(".*.mark");
        for (const QString& name : dir.entryList({pattern}, QDir::Files)) {
            QFile f(dir.filePath(name));
            if (f.open(QIODevice::ReadOnly))
                if (const QString plugin = QString::fromUtf8(f.readAll());
                    !plugin.isEmpty() && !out.contains(plugin))
                    out << plugin;
            f.close();
            f.remove();
        }
    } // (each lock file is removed when it is unlocked)
    return out;
}

} // namespace feusz
