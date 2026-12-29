// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.7) Reading the subset of Python's
// syntax that documents are written in: assignments of literals, nested lists
// and dicts, and calls such as Column([1, 2], unit='s'). Nothing is run.
#pragma once

#include "core/dataset.h"
#include "core/vszreader.h"

#include <QString>
#include <QStringList>
#include <QVariant>

#include <utility>
#include <vector>

namespace feusz {

struct PyNode {
    enum class Kind {
        Literal, // number, text, True, None, nan, or a list or tuple of literals
        Numbers, // a long list of numbers
        List,    // a list (or tuple) of other nodes
        Dict,    // in the order given
        Call,    // name(items..., members...)
    };
    Kind kind = Kind::Literal;
    int line = 0;
    QVariant literal;
    Column numbers;
    bool tuple = false;
    QString name; // of a call; of a number that is not in a list, how it is written
    std::vector<PyNode> items;
    std::vector<std::pair<QString, PyNode>> members; // of a dict; keyword arguments

    bool isCall(const char* called) const {
        return kind == Kind::Call && name == QLatin1String(called);
    }
    bool isNone() const { return kind == Kind::Literal && (!literal.isValid() || literal.isNull()); }
    const PyNode* member(const char* key) const;
    // Whether it is made of literals only (dicts too), and as a value of
    // core/pyrepr.h
    bool isValue() const;
    QVariant value() const;
};

// The assignments of `text`, "name = value", in order. Throws
// ScriptSyntaxError with the line for anything else, for a name or a key that
// is there twice, and for nesting that no document needs.
std::vector<std::pair<QString, PyNode>> parsePyAssignments(const QString& text);

} // namespace feusz
