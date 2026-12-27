// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz) The variables, functions, imports, named colors and color maps of
// one document taken into another. A file is read as commands and never run:
// only those that make these are looked at, whatever else is in it. What
// Veusz wrote (AddCustom()) comes as variables and functions where it can be
// one.
#pragma once

#include "core/vszwriter.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace feusz {

class Document;

struct DefinitionFile {
    std::unique_ptr<Document> contents; // (only these)
    QStringList warnings;               // what was left out, and why
};
// (.fsz, .vsz, .fszh5, .vszh5, or an exported PNG or SVG with its document.)
// Throws feusz::Error if it cannot be read.
DefinitionFile readDefinitionFile(const QString& filename);
DefinitionFile readDefinitions(const QString& commands);

struct DefinitionItem {
    enum class Kind { Variable, Function, Import, Color, ColorMap };
    Kind kind = Kind::Variable;
    QString name;  // (a module's, for an import)
    QString value; // what it is, in a line
    // written as Veusz does, as it can be no variable or function
    bool written = false;
    // the others it uses, by their places in the list
    std::vector<size_t> uses = {};
};
std::vector<DefinitionItem> definitionsOf(const Document& doc);

// Whether `doc` has something of that name already (an import: the same one,
// which is then not taken again)
bool hasDefinition(const Document& doc, const DefinitionItem& item);

// What to do with those whose names are used already
enum class IfThere { Keep, Replace, Rename };
// The chosen `items` (places in definitionsOf(from)) taken into `doc`, in one
// undo step; gives how many. What refers to one that gets another name follows
// it, and what cannot be replaced (a dataset, or what an operation makes) gets
// one too. `from` is changed. Throws feusz::Error, and `doc` is then as it was.
int takeDefinitions(Document& doc, Document& from, const std::vector<size_t>& items,
                    IfThere there);

// The commands that make those of `doc`, as a file
QString definitionsFileText(const Document& doc, Dialect dialect);

} // namespace feusz
