// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/readxlsx.h"

#include "core/error.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>

namespace feusz {

namespace {

constexpr int kMaxRows = 1048576, kMaxColumns = 16384; // (Excel's)
// (a sheet with cells at far corners would use up the memory)
constexpr qint64 kMaxCells = 32 * 1024 * 1024;

// attribute `name`, whatever its namespace's prefix (the transitional and
// the strict file format have different namespaces)
QString attribute(const QXmlStreamReader& xml, const char* name) {
    for (const QXmlStreamAttribute& a : xml.attributes())
        if (a.name() == QLatin1String(name))
            return a.value().toString();
    return {};
}

bool isTrue(const QString& v) { return v == QLatin1String("1") || v == QLatin1String("true"); }

void check(const QXmlStreamReader& xml, const QString& member) {
    if (xml.hasError() && xml.error() != QXmlStreamReader::PrematureEndOfDocumentError)
        throw Error(QStringLiteral("The Excel file is damaged (%1, line %2: %3)")
                        .arg(member)
                        .arg(xml.lineNumber())
                        .arg(xml.errorString()));
    if (xml.hasError())
        throw Error(QStringLiteral("The Excel file is damaged (%1 ends too early)").arg(member));
}

// "_x000D_" is a character XML cannot have
QString unescaped(QString s) {
    static const QRegularExpression re(QStringLiteral("_x([0-9A-Fa-f]{4})_"));
    if (!s.contains(QLatin1String("_x")))
        return s;
    QString out;
    qsizetype at = 0;
    for (auto it = re.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        out += s.mid(at, m.capturedStart() - at);
        out += QChar(ushort(m.captured(1).toUShort(nullptr, 16)));
        at = m.capturedEnd();
    }
    return out + s.mid(at);
}

// the text of the string item (<si> or <is>) `xml` is at the start of: its
// runs together, without the readings of Japanese text (<rPh>)
QString stringItem(QXmlStreamReader& xml) {
    QString out;
    int depth = 1;
    while (depth > 0 && !xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            if (xml.name() == QLatin1String("t"))
                out += xml.readElementText(QXmlStreamReader::SkipChildElements);
            else if (xml.name() == QLatin1String("rPh"))
                xml.skipCurrentElement();
            else
                ++depth;
        } else if (xml.isEndElement()) {
            --depth;
        }
    }
    return unescaped(out);
}

// the row and column (from 0) of a cell's name such as "AB12"
std::optional<std::pair<int, int>> cellAt(const QString& ref) {
    int column = 0, row = 0;
    qsizetype i = 0;
    for (; i < ref.size() && ref[i] >= QLatin1Char('A') && ref[i] <= QLatin1Char('Z'); ++i) {
        column = column * 26 + (ref[i].unicode() - 'A' + 1);
        if (column > kMaxColumns)
            return std::nullopt;
    }
    for (; i < ref.size() && ref[i] >= QLatin1Char('0') && ref[i] <= QLatin1Char('9'); ++i) {
        row = row * 10 + (ref[i].unicode() - '0');
        if (row > kMaxRows)
            return std::nullopt;
    }
    if (i != ref.size() || column == 0 || row == 0)
        return std::nullopt;
    return std::pair(row - 1, column - 1);
}

struct Relation {
    QString type, target;
};

// the relations of the part `part`, by their id, their targets as members
QHash<QString, Relation> relations(const QByteArray& bytes, const QString& part,
                                   const QString& member) {
    const QString folder = part.left(part.lastIndexOf(QLatin1Char('/')) + 1);
    QHash<QString, Relation> out;
    QXmlStreamReader xml(bytes);
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement() || xml.name() != QLatin1String("Relationship"))
            continue;
        QString target = attribute(xml, "Target");
        if (attribute(xml, "TargetMode") == QLatin1String("External"))
            continue;
        target = QDir::cleanPath(target.startsWith(QLatin1Char('/')) ? target.mid(1)
                                                                     : folder + target);
        // (the last part of its type tells what it is)
        out.insert(attribute(xml, "Id"),
                   {attribute(xml, "Type").section(QLatin1Char('/'), -1), target});
    }
    check(xml, member);
    return out;
}

QString relationsOf(const QString& part) {
    const qsizetype slash = part.lastIndexOf(QLatin1Char('/')) + 1;
    return part.left(slash) + QStringLiteral("_rels/") + part.mid(slash) +
           QStringLiteral(".rels");
}

} // namespace

bool xlsxDateFormat(const QString& code) {
    // the first section, without texts, escaped characters, spacing, and
    // colours, locales and conditions in brackets ([h] is elapsed time)
    QString s;
    for (qsizetype i = 0; i < code.size(); ++i) {
        const QChar c = code[i];
        if (c == QLatin1Char(';'))
            break;
        if (c == QLatin1Char('"')) {
            i = code.indexOf(QLatin1Char('"'), i + 1);
            if (i < 0)
                break;
        } else if (c == QLatin1Char('[')) {
            const qsizetype end = code.indexOf(QLatin1Char(']'), i);
            if (end < 0)
                break;
            const QString in = code.mid(i + 1, end - i - 1).toLower();
            if (!in.isEmpty() && (in.count(QLatin1Char('h')) == in.size() ||
                                  in.count(QLatin1Char('m')) == in.size() ||
                                  in.count(QLatin1Char('s')) == in.size()))
                return false;
            i = end;
        } else if (c == QLatin1Char('\\') || c == QLatin1Char('_') || c == QLatin1Char('*')) {
            ++i;
        } else {
            s += c.toLower();
        }
    }
    s.remove(QStringLiteral("general"));
    s.remove(QStringLiteral("am/pm"));
    s.remove(QStringLiteral("a/p"));
    if (s.contains(QLatin1Char('y')) || s.contains(QLatin1Char('d')))
        return true;
    // (an "m" with hours or seconds is minutes)
    return s.contains(QLatin1Char('m')) && !s.contains(QLatin1Char('h')) &&
           !s.contains(QLatin1Char('s'));
}

QString xlsxDate(double serial, bool date1904) {
    // (to 9999-12-31)
    if (!std::isfinite(serial) || serial < 0 || serial >= 2958466)
        return {};
    // (Excel has a 29 February 1900, day 60, which there was not)
    const QDate from = date1904 ? QDate(1904, 1, 1)
                       : serial < 60 ? QDate(1899, 12, 31)
                                     : QDate(1899, 12, 30);
    const double day = std::floor(serial);
    const qint64 ms = qint64(std::llround((serial - day) * 86400000.0));
    const QDateTime t =
        QDateTime(from.addDays(qint64(day)), QTime(0, 0), QTimeZone::UTC).addMSecs(ms);
    return t.toString(t.time().msec() ? QStringLiteral("yyyy-MM-ddThh:mm:ss.zzz")
                                      : QStringLiteral("yyyy-MM-ddThh:mm:ss"));
}

XlsxFile::XlsxFile(const QString& filename) {
    QFile f(filename);
    if (!f.open(QIODevice::ReadOnly))
        throw Error(QStringLiteral("Cannot open '%1': %2").arg(filename, f.errorString()));
    QByteArray bytes = f.readAll();
    if (bytes.startsWith("\xd0\xcf\x11\xe0"))
        throw Error(QStringLiteral("This is an Excel file of the old kind (.xls), or one with a "
                                   "password. Save it in Excel as .xlsx without a password"));
    m_zip = std::make_unique<ZipFile>(std::move(bytes),
                                      QStringLiteral("This is not an Excel file (.xlsx)"));
    const auto has = [this](const QString& name) { return m_zip->members().count(name) > 0; };

    QString book = QStringLiteral("xl/workbook.xml");
    const QString root = QStringLiteral("_rels/.rels");
    if (has(root))
        for (const Relation& r : relations(member(root), QString(), root))
            if (r.type == QLatin1String("officeDocument"))
                book = r.target;
    if (!has(book))
        throw Error(QStringLiteral("This is not an Excel file (.xlsx)"));
    const QString relsAt = relationsOf(book);
    const auto rels = has(relsAt) ? relations(member(relsAt), book, relsAt)
                                  : QHash<QString, Relation>();
    for (const Relation& r : rels) {
        if (r.type == QLatin1String("sharedStrings"))
            m_stringsAt = r.target;
        else if (r.type == QLatin1String("styles"))
            m_stylesAt = r.target;
    }

    const QByteArray text = member(book);
    QXmlStreamReader xml(text);
    bool workbook = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        if (xml.name() == QLatin1String("extLst")) {
            // (later versions' own, with elements of the same names)
            xml.skipCurrentElement();
        } else if (xml.name() == QLatin1String("workbook")) {
            workbook = true;
        } else if (xml.name() == QLatin1String("workbookPr")) {
            m_date1904 = isTrue(attribute(xml, "date1904"));
        } else if (xml.name() == QLatin1String("sheet")) {
            const Relation r = rels.value(attribute(xml, "id"));
            // (not sheets of a chart, or of macros)
            if (r.type == QLatin1String("worksheet") && has(r.target))
                m_sheets.push_back({attribute(xml, "name"), r.target});
        }
    }
    check(xml, book);
    if (!workbook)
        throw Error(QStringLiteral("This is not an Excel file (.xlsx)"));
    if (m_sheets.empty())
        throw Error(QStringLiteral("The Excel file has no sheets of cells"));
}

QStringList XlsxFile::sheets() const {
    QStringList out;
    for (const Sheet& s : m_sheets)
        out << s.name;
    return out;
}

QByteArray XlsxFile::member(const QString& name) const {
    GrowthLimit limit(m_zip->fileSize(),
                      QStringLiteral("The sheet is too large for the size of the Excel file"));
    limit.addUnpacked(m_zip->members().at(name).size);
    return m_zip->read(name);
}

void XlsxFile::readStrings() {
    if (m_strings)
        return;
    QStringList out;
    if (m_zip->members().count(m_stringsAt)) {
        const QByteArray bytes = member(m_stringsAt);
        QXmlStreamReader xml(bytes);
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == QLatin1String("si"))
                out << stringItem(xml);
        }
        check(xml, m_stringsAt);
    }
    m_strings = std::move(out);
}

void XlsxFile::readStyles() {
    if (m_isDate)
        return;
    std::vector<bool> out;
    if (m_zip->members().count(m_stylesAt)) {
        // (those Excel does not write; 27-36 and 50-58 are East Asian; the
        // others up to 163 are numbers, texts and times of day)
        const auto builtIn = [](int id) {
            return (id >= 14 && id <= 17) || id == 22 || (id >= 27 && id <= 31) ||
                   (id >= 34 && id <= 36) || (id >= 50 && id <= 58);
        };
        QHash<int, bool> own;
        std::vector<int> formats;
        const QByteArray bytes = member(m_stylesAt);
        QXmlStreamReader xml(bytes);
        bool cells = false;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == QLatin1String("extLst"))
                xml.skipCurrentElement();
            else if (xml.name() == QLatin1String("cellXfs"))
                cells = xml.isStartElement();
            else if (xml.isStartElement() && xml.name() == QLatin1String("numFmt"))
                own.insert(attribute(xml, "numFmtId").toInt(),
                           xlsxDateFormat(attribute(xml, "formatCode")));
            else if (xml.isStartElement() && cells && xml.name() == QLatin1String("xf"))
                formats.push_back(attribute(xml, "numFmtId").toInt());
        }
        check(xml, m_stylesAt);
        for (int id : formats)
            out.push_back(own.contains(id) ? own.value(id) : builtIn(id));
    }
    m_isDate = std::move(out);
}

std::vector<QStringList> XlsxFile::read(const QString& name, int maxRows) {
    const auto sheet = name.isEmpty() ? m_sheets.begin()
                                      : std::find_if(m_sheets.begin(), m_sheets.end(),
                                                     [&](const Sheet& s) { return s.name == name; });
    if (sheet == m_sheets.end())
        throw Error(QStringLiteral("The Excel file has no sheet '%1' (it has: %2)")
                        .arg(name, sheets().join(QStringLiteral(", "))));
    readStrings();
    readStyles();

    std::vector<QStringList> rows;
    qsizetype columns = 0;
    int row = -1, column = -1;
    const QByteArray bytes = member(sheet->member);
    QXmlStreamReader xml(bytes);
    const auto damaged = [&] {
        return Error(QStringLiteral("The Excel file is damaged (%1, line %2)")
                         .arg(sheet->member)
                         .arg(xml.lineNumber()));
    };
    // (blank cells are not kept: nor are the rows and columns after the last)
    const auto put = [&](const QString& value) {
        if (value.isEmpty())
            return;
        if (size_t(row) >= rows.size())
            rows.resize(size_t(row) + 1);
        QStringList& r = rows[size_t(row)];
        while (r.size() <= column)
            r << QString();
        r[column] = value;
        columns = std::max(columns, r.size());
        if (qint64(rows.size()) * columns > kMaxCells)
            throw Error(QStringLiteral("The sheet '%1' has cells too far apart: %2 rows by %3 "
                                       "columns")
                            .arg(sheet->name)
                            .arg(rows.size())
                            .arg(columns));
    };
    bool past = false; // (the rows wanted)
    while (!past && !xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
            continue;
        if (xml.name() == QLatin1String("extLst")) {
            xml.skipCurrentElement();
        } else if (xml.name() == QLatin1String("row")) {
            const QString r = attribute(xml, "r");
            // (from 1; 0 if it is no number)
            const int number = r.isEmpty() ? row + 2 : r.toInt();
            if (number < 1 || number > kMaxRows)
                throw damaged();
            row = number - 1;
            column = -1;
            past = maxRows >= 0 && row >= maxRows;
        } else if (xml.name() == QLatin1String("c")) {
            // (once: there may be millions)
            const QXmlStreamAttributes attributes = xml.attributes();
            QString ref, type;
            int style = 0;
            for (const QXmlStreamAttribute& a : attributes) {
                if (a.name() == QLatin1String("r"))
                    ref = a.value().toString();
                else if (a.name() == QLatin1String("t"))
                    type = a.value().toString();
                else if (a.name() == QLatin1String("s"))
                    style = a.value().toInt();
            }
            if (ref.isEmpty()) {
                ++column;
            } else {
                const auto at = cellAt(ref);
                if (!at)
                    throw damaged();
                std::tie(row, column) = *at;
            }
            if (row < 0 || column >= kMaxColumns)
                throw damaged();
            QString value;
            while (xml.readNextStartElement()) {
                if (xml.name() == QLatin1String("v"))
                    value = xml.readElementText(QXmlStreamReader::SkipChildElements);
                else if (xml.name() == QLatin1String("is"))
                    value = stringItem(xml);
                else
                    xml.skipCurrentElement(); // (<f>, the formula)
            }
            if (type == QLatin1String("s")) {
                bool ok = false;
                const qsizetype n = value.toInt(&ok);
                if (!value.isEmpty() && (!ok || n < 0 || n >= m_strings->size()))
                    throw damaged();
                put(value.isEmpty() ? QString() : m_strings->at(n));
            } else if (type == QLatin1String("inlineStr")) {
                put(value);
            } else if (type == QLatin1String("str")) {
                put(unescaped(value));
            } else if (type == QLatin1String("e")) {
                put(QStringLiteral("None"));
            } else if (type == QLatin1String("b") || type == QLatin1String("d")) {
                put(value);
            } else if (!value.trimmed().isEmpty()) {
                bool ok = false;
                const double v = QLocale::c().toDouble(value.trimmed(), &ok);
                if (!ok)
                    throw damaged();
                QString text;
                if (style >= 0 && size_t(style) < m_isDate->size() && (*m_isDate)[size_t(style)])
                    text = xlsxDate(v, m_date1904);
                put(text.isEmpty() ? QString::number(v, 'g', QLocale::FloatingPointShortest)
                                   : text);
            }
        }
    }
    if (!past)
        check(xml, sheet->member);
    return rows;
}

} // namespace feusz
