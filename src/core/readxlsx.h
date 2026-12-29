// SPDX-License-Identifier: GPL-3.0-or-later
// Reading Excel workbooks (.xlsx, .xlsm: ECMA-376 SpreadsheetML), which
// Veusz does not. The values saved in the file are used: formulas are not
// calculated. (Not .xls, .xlsb or password-protected files.)
#pragma once

#include "core/zipfile.h"

#include <QHash>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <vector>

namespace feusz {

class XlsxFile {
public:
    // Reads the list of sheets. Throws feusz::Error if the file is not a
    // workbook.
    explicit XlsxFile(const QString& filename);

    // the names of the sheets of cells, in the workbook's order
    QStringList sheets() const;

    // The cells of sheet `name` (the first if empty) as texts, as a CSV
    // file would have them: numbers with all their digits, dates as
    // "YYYY-MM-DDThh:mm:ss", errors such as #N/A as "None" (missing).
    // The rows are as long as they have cells. At most `maxRows` (>= 0).
    std::vector<QStringList> read(const QString& name, int maxRows = -1);

private:
    QByteArray member(const QString& name) const;
    void readStrings();
    void readStyles();

    std::unique_ptr<ZipFile> m_zip;
    struct Sheet {
        QString name, member;
    };
    std::vector<Sheet> m_sheets;
    QString m_stringsAt, m_stylesAt;
    bool m_date1904 = false;
    std::optional<QStringList> m_strings;
    std::optional<std::vector<bool>> m_isDate; // (of each cell style)
};

// Whether a number with the cell number format `code` is a date (a time of
// day alone is not: it is a number, the part of the day)
bool xlsxDateFormat(const QString& code);

// The date and time Excel shows for `serial` as "YYYY-MM-DDThh:mm:ss" (and
// .zzz); empty if it has none
QString xlsxDate(double serial, bool date1904);

} // namespace feusz
