// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Documents as command scripts, which Veusz' way of loading reads, and saving
// them to files (as text: core/fszwriter.h). Commands are what is copied to
// the clipboard and shown to the user.
//
// The order is that of Veusz' Document.saveToFile(): a header,
// SetCompatLevel(), the data commands, then the widget tree as
// Add/To/Set/SetToReference commands (Veusz Widget.getSaveText()).

#include "core/fszwriter.h"

#include <QString>
#include <QStringList>

namespace feusz {

class Document;
class SettingsGroup;
class Widget;

// (Feusz) Who is to read the settings written. For Veusz (style sheets,
// .vst), what Veusz cannot read (Feusz' own settings and values) is written
// as comment lines starting with kFeuszCommentPrefix ("#feusz: "): Veusz
// skips them, Feusz restores them (restoreFeuszStatements()).
enum class Dialect { Feusz, Veusz };

// Veusz Settings.saveText(): commands restoring non-default settings of
// `group`, with setting paths prefixed by `rootname`.
QString settingsSaveText(const SettingsGroup& group, const QString& rootname = {},
                         bool saveAll = false, Dialect dialect = Dialect::Feusz);

// Veusz Widget.getSaveText(): settings of `widget` followed by its
// children (Add ... autoadd=False, To(name), ..., To('..')).
QString widgetSaveText(const Widget& widget, bool saveAll = false);

// The data part of a saved document: datasets, preserved statements,
// dataset tags and custom definitions (Veusz saveToFile order).
// Linked files are written relative to `saveDir`, the directory of the
// saved file, if given. With `LinkedData::Embedded`, the datasets read
// from files are written as their values instead (Veusz returnCopy()),
// so the text needs no file (plan §7.5: a plot copied to Word).
QString dataSaveText(const Document& doc, const QString& saveDir = {},
                     LinkedData linked = LinkedData::Linked);

// (Feusz, plan §7.6) The commands making the document's variables and
// functions, but those an operation makes
QString partsSaveText(const Document& doc);

// Veusz Evaluate.saveCustomDefinitions(): AddCustom() commands for the
// custom definitions (imports, definitions, colors, colormaps, palettes)
QString customsSaveText(const Document& doc);

// Veusz exportStyleSheet(): every setting of the document's stylesheet
// (Set('StyleSheet/...') commands), and a file of them (.vst), which Veusz
// can read
QString styleSheetSaveText(const Document& doc, Dialect dialect = Dialect::Feusz);
QString styleSheetFileText(const Document& doc);

// How to save: as the name's extension says, or as given
enum class SaveFormat { ByName, Text, Hdf5 };

// Whether Feusz opens a file of this name but does not save it (.vsz, .vszh5)
bool isVeuszFileName(const QString& filename);

// Atomically save as text or as HDF5 (.fszh5). Throws Error
// without replacing the original file on failure, and for a name of Veusz'
// (isVeuszFileName()).
void saveDocumentFile(const Document& doc, const QString& filename,
                      SaveFormat format = SaveFormat::ByName);

// The commands making all of the document
QString documentCommandText(const Document& doc, const QString& saveDir = {},
                            LinkedData linked = LinkedData::Linked);

} // namespace feusz
