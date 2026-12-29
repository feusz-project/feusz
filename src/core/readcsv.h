// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Reading CSV files as Veusz does (veusz/dataimport/readcsv.py), with
// Python's csv module (excel dialect) for splitting the text.

#include "core/dataset.h"
#include "core/importunits.h"

#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <vector>

namespace feusz {

struct CsvOptions {
    bool readRows = false;  // data are in rows rather than columns
    QString delimiter = QStringLiteral(",");
    bool skipWhitespace = false; // ignore spaces after a delimiter
    QString textDelimiter = QStringLiteral("\"");
    int headerIgnore = 0; // lines ignored after each header
    int rowsIgnore = 0;   // lines ignored at the top
    bool blanksAreData = false;
    QString numericLocale = QStringLiteral("en_US");
    QString dateFormat = QStringLiteral("YYYY-MM-DD|T|hh:mm:ss");
    QString headerMode = QStringLiteral("multi"); // "multi", "1st" or "none"
    QString prefix, suffix;
    // (Feusz, dataset hierarchy H5) the column whose values split the
    // rows into folders: "x" is "<value>/x" (after the prefix's folders);
    // the column itself is left out. "" for none.
    QString splitColumn;
    // (Feusz, #543) what the rows after a header are, in order: "quantity",
    // "unit" or "comment" (left out). headerIgnore counts those after them.
    QStringList headerRows;
    bool splitHeaders = false; // "Time (s)" is the name "Time" with the unit "s"
};

// "unit, comment" as headerRows. Throws feusz::Error for another word.
QStringList headerRowsOf(const QString& text);

// Python csv.reader() (excel dialect, not strict) over `text`, which has
// '\n' line endings. Throws feusz::Error for malformed input.
std::vector<QStringList> parsePythonCsv(const QString& text, QChar delimiter, QChar quote,
                                        bool skipInitialSpace);

// Veusz ReadCSV: datasets by name. Throws feusz::Error for invalid
// options or input. (Feusz) `order`: gets the names in the order of the columns;
// `attributes`: the quantities and units that the file tells
std::map<QString, std::shared_ptr<const Dataset>> readCsv(const QString& text,
                                                          const CsvOptions& options,
                                                          QStringList* order = nullptr,
                                                          ImportedAttributes* attributes = nullptr);

// (Feusz) ... from the rows of a table already split into cells, by the
// same rules (the options of how a text is split are not used)
std::map<QString, std::shared_ptr<const Dataset>> readRows(const std::vector<QStringList>& rows,
                                                           const CsvOptions& options,
                                                           QStringList* order = nullptr,
                                                          ImportedAttributes* attributes = nullptr);

} // namespace feusz
