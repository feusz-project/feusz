// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/importunits.h"

#include <QRegularExpression>

namespace feusz {

namespace {

bool hasMarkup(const QString& text) {
    static const QRegularExpression re(QStringLiteral(R"(\\[A-Za-z]|[\^_]\{)"));
    return re.match(text).hasMatch();
}

QString escaped(const QString& text) {
    static const QRegularExpression re(QStringLiteral(R"(([\\{}_^$]))"));
    QString out = text;
    return out.replace(re, QStringLiteral(R"(\\1)"));
}

} // namespace

QString plainAsLabel(const QString& text) {
    const QString t = text.simplified();
    return literalLabel(hasMarkup(t) ? t : escaped(t));
}

QString unitAsLabel(const QString& text) {
    QString t = text.simplified();
    static const QRegularExpression round(QStringLiteral(R"(^\(([^()]*)\)$)"));
    static const QRegularExpression square(QStringLiteral(R"(^\[([^\[\]]*)\]$)"));
    for (const QRegularExpression& re : {round, square})
        if (const auto m = re.match(t); m.hasMatch())
            t = m.captured(1).trimmed();
    for (const char* none : {"1", "-", "--", "none", "dimensionless", "unitless"})
        if (t.compare(QLatin1String(none), Qt::CaseInsensitive) == 0)
            return {};
    if (hasMarkup(t))
        return literalLabel(t);
    // "**2", "^-1", "**(1/2)"; and without a sign for it "s-1" and, only
    // after lengths and times ("CO2" is no power), "m2"
    static const QRegularExpression power(QStringLiteral(
        R"((?:\*\*|\^)\s*(?:\(\s*([+-]?\d+(?:[./]\d+)?)\s*\)|([+-]?\d+(?:\.\d+)?)))"
        R"(|(?<![\w.])([A-Za-zµμΩ°]+)(-\d+)(?![\w.-]))"
        R"(|(?<![\w.])([kcdmunpfµμ]?m|s)(\d)(?![\w.]))"));
    QString out;
    qsizetype at = 0;
    for (auto it = power.globalMatch(t); it.hasNext();) {
        const auto m = it.next();
        out += escaped(t.mid(at, m.capturedStart() - at));
        const QString base = m.captured(3) + m.captured(5);
        const QString exponent =
            m.captured(1) + m.captured(2) + m.captured(4) + m.captured(6);
        out += base + QStringLiteral("^{%1}").arg(exponent);
        at = m.capturedEnd();
    }
    return literalLabel(out + escaped(t.mid(at)));
}

DataAttributes attributesOfFile(const QString& quantity, const QString& unit) {
    DataAttributes a;
    a.quantity = plainAsLabel(quantity);
    a.unit = unitAsLabel(unit);
    return a;
}

bool sameUnit(const QString& a, const QString& b) {
    static const QRegularExpression how(QStringLiteral(R"([\s\\{}^_*·.()]|\bitalic\b)"));
    return QString(a).remove(how) == QString(b).remove(how);
}

std::optional<HeaderUnit> splitHeader(const QString& header) {
    static const QRegularExpression re(
        QStringLiteral(R"(^(.*\S)\s*(?:\(([^()]+)\)|\[([^\[\]]+)\])$|^(.*\S)\s+/\s+(\S.*)$)"));
    const auto m = re.match(header.trimmed());
    if (!m.hasMatch())
        return std::nullopt;
    HeaderUnit out{m.captured(1) + m.captured(4),
                   (m.captured(2) + m.captured(3) + m.captured(5)).trimmed()};
    for (const char* error : {"+", "-", "+-"})
        if (out.unit == QLatin1String(error))
            return std::nullopt;
    return out;
}

} // namespace feusz
