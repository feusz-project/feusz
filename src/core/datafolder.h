// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.9) What the Data mode shows and changes
// of a folder: its conditions, typed as text, where its data come from, and
// what a plot finds in it.
#pragma once

#include "core/parts.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace feusz {

class Document;
class LinkedFile;
class Operation;
class Widget;

// The value that `text` is, as it is typed: "=mean(y)" an expression,
// "298.15 ± 0.5" a number with its error (as "298.15 +/- 0.5"), "298.15" a
// number, "2026-12-25" or "2026-12-25T09:30" a date, "'12" the text 12, and
// anything else a text. The rest (the format) is that of `had`.
Variable typedValue(const QString& text, const Variable& had = {});
// `v` as it can be typed: typedValue(typedText(v)) has its value and error
QString typedText(const Variable& v);
// Value `path` made `text`, one step; a new one, if there is none. Throws
// feusz::Error if it is of an operation or a file, or the name cannot be.
std::unique_ptr<Operation> typedValueOperation(const Document& doc, const QString& path,
                                               const QString& text);

// The values of `folder` by their names in it, in order: its own, and with
// `results` what its operations give ("fit/tau")
QStringList folderValues(const Document& doc, const QString& folder, bool results = false);
// The files that what is in `folder` is linked to, each import once
std::vector<std::shared_ptr<const LinkedFile>> folderSources(const Document& doc,
                                                             const QString& folder);

// What the setting "dataScope" of `w` has to be for `folder` ("" the top):
// relative if it is in the data scope of the parent of `w`
QString dataScopeFor(const Widget& w, const QString& folder);

// What a setting finds now and would find with the names of widget `widget`
// read in `folder`
struct ScopeEffect {
    QString setting; // its path
    QString text;
    QStringList was, now; // paths of what it names
    bool missing = false; // something it finds now is not there
    // what differs in quantity or unit ("run1/y: mV, run2/y: V")
    QStringList differ;
};
std::vector<ScopeEffect> scopeEffects(const Document& doc, const Widget& widget,
                                      const QString& folder);

} // namespace feusz
