// SPDX-License-Identifier: GPL-3.0-or-later
// Feusz without its window (Veusz veusz_main.py): documents exported from
// the command line (--export), and what drawing needs set up once.
#pragma once

#include "core/vszreader.h"
#include "render/export.h"

#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace feusz::app {

// What the main window sets up before anything is drawn: expressions in
// the embedded Python, Qt's colours for plugins, colour maps and the
// actions of widgets (fits). Done once; later calls do nothing.
void installDrawing();

// Veusz CommandInterface.Export()'s arguments after the file name, as
// --export-option gives them: page, dpi, antialias, quality, backcolor
// (and color, pdfdpi, svgdpi, svgtextastext)
struct BatchExport {
    std::vector<int> pages{0}; // counted from 0
    double dpi = 100;          // bitmaps
    bool antialias = true;
    bool strict = false;
    bool document = false; // in the PNG or SVG file (ExportOptions::document)
    int quality = 85; // JPEG
    // (Feusz, not an option of Export()) the files the data are from read
    // again first; the values in the document are drawn otherwise
    bool reload = false;
    QString backcolor = QStringLiteral("#ffffff00");
};

// Veusz export(): the --export-option values joined as keyword arguments
// of Export() ("dpi=300", "page=[0, 1]"), read as literals (never run as
// Python). nullopt, with the problem in `error`, for anything else:
// positional or unknown arguments, values of the wrong type, and
// color=False (Feusz writes no greyscale files).
std::optional<BatchExport> parseExportOptions(const QStringList& options, QString& error);

// Export() of the console and of tools plugins, for registerExportCommand():
// the same arguments after the file name, which may have %PAGE% and such for
// one file each. Gives the warnings; throws feusz::Error.
QStringList exportCommand(Document& doc, const std::vector<ScriptArg>& args);

// Veusz export(): `document` loaded and its pages exported to `output`
// (several pages: PDF only; the name is used as given). A document that
// is a Python program runs only with `unsafeMode` (Veusz --unsafe-mode)
// or from a trusted folder (plan §6); `unsafeMode` also trusts its
// expressions. Returns an empty string on success, otherwise the problem.
QString exportDocument(const QString& document, const QString& output, const BatchExport& how,
                       bool unsafeMode);

// The user's plugins for this run: those switched on in the preferences and
// `files`, or none. One that ran when Feusz ended last time is switched off.
// None is run now. Returns the problems, for the user.
QStringList usePlugins(const QStringList& files, bool none);

} // namespace feusz::app
