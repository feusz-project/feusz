// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.5) Work on several folders at once.
//
// A rule is an operation (Analysis::each) done in each folder beside it that
// its pattern matches: "fit_runs" with each "run*" and into "fit" makes the
// operations "run1/fit", "run2/fit" and so on (Analysis::rule), whose names are
// read in their own folders. Document keeps them as the rule says, in the
// undo step of the change that calls for it: a new "run6" is fitted too.
//
// The operation "Collect" makes columns of the values of such folders, with a
// row for each.
#pragma once

#include "core/analysis.h"

#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace feusz {

inline constexpr QLatin1String kCollectKind{"Collect"};

// Patterns as typed ("run*, extra") one by one
QStringList folderPatterns(const QString& typed);
// Why these cannot be the patterns of a rule (empty: they can)
QString patternProblem(const QStringList& patterns);
// The folders that `patterns` match among those in folder `base`, as paths and
// in the order of the document. "*" and "?" stand for letters but "/"; a
// pattern with a "/" looks in the folders of those. What rules made does not
// count, and folders of operations are none.
QStringList matchingFolders(const Document& doc, const QString& base, const QStringList& patterns);

// A folder that a rule works in
struct RuleMember {
    QString folder;
    QString path;    // of the operation there
    QString problem; // why it is not made (another thing has the name); else empty
};
// ... of a rule `rule` with these, whether it is there or not
std::vector<RuleMember> ruleMembers(const Document& doc, const QString& rule,
                                    const QStringList& each, const QString& into);
std::vector<RuleMember> ruleMembers(const Document& doc, const QString& rule);

// The folders beside `folder` whose names begin as its does, up to the digits at
// the end, and it ("run1": run1, run2, run10)
QStringList similarFolders(const Document& doc, const QString& folder);
// A text that matches `folders`, all in one folder, and no other there:
// "run*", or their names
QString patternFor(const Document& doc, const QStringList& folders);
// What operation `name` uses of its own folder and `folder` does not have
QStringList missingInputs(const Document& doc, const QString& name, const QString& folder);

// Rule `rule` made of the operation `name`, which becomes the one it makes in
// its folder and keeps its results. Throws feusz::Error if it cannot be.
std::unique_ptr<Operation> ruleFromOperation(const Document& doc, const QString& name,
                                             const QString& rule, const QStringList& each);
// `settings` of a rule as its folders read them: a name none of them has, but a
// folder around them, as the path of that (data_structure.md §5.3)
void qualifyRule(const Document& doc, const QString& name, Analysis& rule);
// Throws feusz::Error if `rule` cannot be a rule named `name`
void checkRule(const Document& doc, const QString& name, const Analysis& rule);

// Makes what the rules of `doc` make as they and the folders are now, and the
// columns of collections by their values. What it did, applied; or nullptr
std::unique_ptr<Operation> syncRules(Document& doc);

// The operation "Collect"
AnalysisKind collectKind();
// The unit and quantity of a column it makes, from the values in it
struct DataAttributes;
DataAttributes collectedAttributes(const Document& doc, const Analysis& a, const QString& name,
                                   const QString& output);

} // namespace feusz
