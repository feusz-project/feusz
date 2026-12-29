// SPDX-License-Identifier: GPL-3.0-or-later
// Showing a file in the file manager (Veusz findFileBrowser(), after 4.2.1)
#pragma once

#include <QStringList>

namespace feusz::app {

// Of `files`, those to show: the first of each folder, without the others
// (one window a folder). `missing` gets the files which are not there.
QStringList filesToShow(const QStringList& files, QStringList* missing = nullptr);

// Opens the file manager with `file` selected (elsewhere than on Windows and
// macOS: its folder). Returns whether it was started.
bool showInFileManager(const QString& file);

} // namespace feusz::app
