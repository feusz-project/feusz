// SPDX-License-Identifier: GPL-3.0-or-later
#include "showfile.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>

namespace feusz::app {

QStringList filesToShow(const QStringList& files, QStringList* missing) {
    QStringList out, folders;
    for (const QString& f : files) {
        const QFileInfo info(f);
        if (!info.exists()) {
            if (missing)
                *missing << f;
            continue;
        }
        if (folders.contains(info.absolutePath()))
            continue;
        folders << info.absolutePath();
        out << info.absoluteFilePath();
    }
    return out;
}

bool showInFileManager(const QString& file) {
#if defined(Q_OS_WIN)
    // (by its path: a program of this name beside a document must not run.
    // Explorer has its own rules for quotes, not those of QProcess)
    QProcess explorer;
    explorer.setProgram(QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows")))
                            .filePath(QStringLiteral("explorer.exe")));
    explorer.setNativeArguments(
        QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(file)));
    return explorer.startDetached();
#elif defined(Q_OS_MACOS)
    return QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), file});
#else
    return QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
#endif
}

} // namespace feusz::app
