// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/pyliteral.h"

#include "core/pyrepr.h"

#include <QSet>

#include <algorithm>
#include <limits>

namespace feusz {

namespace {

constexpr int kDeepest = 100;
// (settings have short lists, whose whole numbers stay whole numbers)
constexpr size_t kLongList = 64;

class Parser {
public:
    explicit Parser(const QString& text) : m_text(text) {}

    std::vector<std::pair<QString, PyNode>> assignments() {
        std::vector<std::pair<QString, PyNode>> out;
        QSet<QString> seen;
        if (m_text.startsWith(QChar(0xfeff)))
            ++m_at;
        for (skip(true); m_at < m_text.size(); skip(true)) {
            const int line = m_line;
            const QString name = word();
            if (name.isEmpty())
                fail(QStringLiteral("a name such as \"data\" is expected"));
            skip(false);
            if (peek() != QLatin1Char('=') || peek(1) == QLatin1Char('='))
                fail(QStringLiteral("only assignments, \"%1 = ...\", are read").arg(name));
            ++m_at;
            skip(false);
            if (seen.contains(name))
                fail(QStringLiteral("'%1' is given twice").arg(name), line);
            seen.insert(name);
            out.emplace_back(name, value(0));
            skip(false);
            if (m_at < m_text.size() && peek() != QLatin1Char('\n'))
                fail(QStringLiteral("only a value can follow \"=\", nothing that is calculated"));
        }
        return out;
    }

private:
    [[noreturn]] void fail(const QString& why, int line = 0) const {
        throw ScriptSyntaxError(why, line ? line : m_line);
    }
    QChar peek(qsizetype ahead = 0) const {
        return m_at + ahead < m_text.size() ? m_text[m_at + ahead] : QChar();
    }
    // white space and comments; line ends only within brackets or between
    // assignments
    void skip(bool lines) {
        for (; m_at < m_text.size(); ++m_at) {
            const QChar c = m_text[m_at];
            if (c == QLatin1Char('\n')) {
                if (!lines)
                    return;
                ++m_line;
            } else if (c == QLatin1Char('#')) {
                while (m_at + 1 < m_text.size() && m_text[m_at + 1] != QLatin1Char('\n'))
                    ++m_at;
            } else if (c == QLatin1Char('\\') && peek(1) == QLatin1Char('\n')) {
                ++m_at;
                ++m_line;
            } else if (c != QLatin1Char(' ') && c != QLatin1Char('\t') && c != QLatin1Char('\r')) {
                return;
            }
        }
    }
    static bool wordChar(QChar c, bool first) {
        return c == QLatin1Char('_') || (c >= QLatin1Char('a') && c <= QLatin1Char('z')) ||
               (c >= QLatin1Char('A') && c <= QLatin1Char('Z')) ||
               (!first && c >= QLatin1Char('0') && c <= QLatin1Char('9'));
    }
    QString word() {
        const qsizetype from = m_at;
        while (m_at < m_text.size() && wordChar(m_text[m_at], m_at == from))
            ++m_at;
        return m_text.mid(from, m_at - from);
    }

    // `d` if it is a number at m_at; whole: written without a point
    bool number(double& d, qlonglong& n, bool& whole) {
        qsizetype i = m_at;
        if (peek() == QLatin1Char('-') || peek() == QLatin1Char('+'))
            ++i;
        const bool minus = peek() == QLatin1Char('-');
        const QStringView rest = QStringView(m_text).mid(i, 4);
        for (const auto& [name, v] : {std::pair{"nan", std::numeric_limits<double>::quiet_NaN()},
                                      std::pair{"inf", std::numeric_limits<double>::infinity()}})
            if (rest.startsWith(QLatin1String(name)) &&
                !(rest.size() == 4 && wordChar(rest[3], false))) {
                d = minus ? -v : v;
                whole = false;
                m_at = i + 3;
                return true;
            }
        const auto digits = [&] {
            const qsizetype from = i;
            while (i < m_text.size() && m_text[i] >= QLatin1Char('0') &&
                   m_text[i] <= QLatin1Char('9'))
                ++i;
            return i > from;
        };
        whole = digits();
        bool any = whole;
        if (i < m_text.size() && m_text[i] == QLatin1Char('.')) {
            ++i;
            whole = false;
            any = digits() || any;
        }
        if (!any)
            return false;
        if (i < m_text.size() && (m_text[i] == QLatin1Char('e') || m_text[i] == QLatin1Char('E'))) {
            const qsizetype before = i++;
            if (i < m_text.size() && (m_text[i] == QLatin1Char('-') || m_text[i] == QLatin1Char('+')))
                ++i;
            if (digits())
                whole = false;
            else
                i = before;
        }
        if (i < m_text.size() && wordChar(m_text[i], false))
            fail(QStringLiteral("'%1' is not a number").arg(m_text.mid(m_at, i + 1 - m_at)));
        const QStringView text = QStringView(m_text).mid(m_at, i - m_at);
        d = text.toDouble();
        if (whole) {
            bool ok = false;
            n = text.toLongLong(&ok);
            whole = ok && !(n == 0 && minus);
        }
        m_at = i;
        return true;
    }

    QString string() {
        const QChar quote = m_text[m_at];
        const bool three = peek(1) == quote && peek(2) == quote;
        m_at += three ? 3 : 1;
        QString out;
        const auto code = [&](int size) {
            bool ok = false;
            const char32_t u = m_text.mid(m_at + 1, size).toUInt(&ok, 16);
            if (!ok || m_text.mid(m_at + 1, size).size() != size || u > 0x10ffff)
                fail(QStringLiteral("a text has a character code that is not one"));
            m_at += size;
            out += QChar::fromUcs4(u);
        };
        for (;; ++m_at) {
            if (m_at >= m_text.size())
                fail(QStringLiteral("a text has no end"));
            const QChar c = m_text[m_at];
            if (c == quote && (!three || (peek(1) == quote && peek(2) == quote))) {
                m_at += three ? 3 : 1;
                return out;
            }
            if (c == QLatin1Char('\n')) {
                if (!three)
                    fail(QStringLiteral("a text has no end on its line"));
                ++m_line;
            }
            if (c != QLatin1Char('\\')) {
                out += c;
                continue;
            }
            ++m_at;
            const QChar e = peek();
            switch (e.unicode()) {
            case 'n': out += QLatin1Char('\n'); break;
            case 't': out += QLatin1Char('\t'); break;
            case 'r': out += QLatin1Char('\r'); break;
            case 'a': out += QChar(7); break;
            case 'b': out += QChar(8); break;
            case 'f': out += QChar(12); break;
            case 'v': out += QChar(11); break;
            case '0': out += QChar(0); break;
            case 'x': code(2); break;
            case 'u': code(4); break;
            case 'U': code(8); break;
            case '\\': case '\'': case '"': out += e; break;
            case '\n': ++m_line; break;
            default: out += QLatin1Char('\\'); out += e;
            }
        }
    }

    // the values up to `close`
    void sequence(PyNode& node, QChar close, int depth) {
        bool plain = true, numbers = true, comma = false;
        std::vector<PyNode> items;
        for (skip(true); peek() != close; skip(true)) {
            double d = 0;
            qlonglong n = 0;
            bool whole = false;
            const int line = m_line;
            if (numbers && number(d, n, whole)) {
                node.numbers.push_back(d);
                // (as they are, until the list is long)
                if (node.numbers.size() <= kLongList) {
                    PyNode one;
                    one.line = line;
                    one.literal = whole ? QVariant(n) : QVariant(d);
                    items.push_back(std::move(one));
                }
            } else {
                if (numbers && node.numbers.size() > kLongList)
                    for (size_t i = kLongList; i < node.numbers.size(); ++i) {
                        PyNode one;
                        one.literal = node.numbers[i];
                        items.push_back(std::move(one));
                    }
                numbers = false;
                items.push_back(value(depth + 1));
                plain = plain && items.back().kind == PyNode::Kind::Literal;
            }
            skip(true);
            comma = peek() == QLatin1Char(',');
            if (comma)
                ++m_at;
            else if (peek() != close)
                fail(m_at < m_text.size() ? QStringLiteral("\",\" or \"%1\" is expected").arg(close)
                                          : QStringLiteral("\"%1\" is missing").arg(close));
        }
        ++m_at;
        if (node.tuple && items.size() == 1 && !comma) { // "(1)"
            node = std::move(items.front());
            return;
        }
        if (numbers && node.numbers.size() > kLongList) {
            node.kind = PyNode::Kind::Numbers;
            return;
        }
        node.numbers.clear();
        if (!plain) {
            node.kind = PyNode::Kind::List;
            node.items = std::move(items);
            return;
        }
        QVariantList all;
        for (const PyNode& i : items)
            all << i.literal;
        node.literal = node.tuple ? QVariant::fromValue(PyTuple{all}) : QVariant(all);
    }

    // (each kind on its own: what is nested takes little of the stack)
    PyNode value(int depth) {
        if (depth > kDeepest)
            fail(QStringLiteral("lists and dicts are nested too deeply"));
        PyNode node;
        node.line = m_line;
        const QChar c = peek();
        if (c == QLatin1Char('[') || c == QLatin1Char('(')) {
            ++m_at;
            node.tuple = c == QLatin1Char('(');
            sequence(node, node.tuple ? QLatin1Char(')') : QLatin1Char(']'), depth);
        } else if (c == QLatin1Char('{')) {
            ++m_at;
            node.kind = PyNode::Kind::Dict;
            for (skip(true); peek() != QLatin1Char('}'); skip(true)) {
                addKey(node);
                node.members.back().second = value(depth + 1);
                endItem(QLatin1Char('}'));
            }
            ++m_at;
            checkTwice(node);
        } else if (!scalar(node)) {
            node.kind = PyNode::Kind::Call;
            for (skip(true); peek() != QLatin1Char(')'); skip(true)) {
                if (addArgument(node))
                    node.members.back().second = value(depth + 1);
                else
                    node.items.push_back(value(depth + 1));
                endItem(QLatin1Char(')'));
            }
            ++m_at;
            if (node.name == QLatin1String("set"))
                makeSet(node);
        }
        return node;
    }

    void endItem(QChar close) {
        skip(true);
        if (peek() == QLatin1Char(','))
            ++m_at;
        else if (peek() != close)
            fail(m_at < m_text.size() ? QStringLiteral("\",\" or \"%1\" is expected").arg(close)
                                      : QStringLiteral("\"%1\" is missing").arg(close));
    }

    // "'key': ", whose value is next
    void addKey(PyNode& node) {
        if (peek() != QLatin1Char('\'') && peek() != QLatin1Char('"'))
            fail(m_at < m_text.size() ? QStringLiteral("a name in quotes or \"}\" is expected")
                                      : QStringLiteral("\"}\" is missing"));
        const int line = m_line;
        const QString key = string();
        skip(true);
        if (peek() != QLatin1Char(':'))
            fail(QStringLiteral("\":\" is expected after '%1'").arg(key));
        ++m_at;
        skip(true);
        node.members.emplace_back(key, PyNode());
        node.members.back().second.line = line;
    }
    // (Python takes the last one without a word: data would be lost)
    void checkTwice(const PyNode& node) const {
        QSet<QString> seen;
        for (const auto& [key, item] : node.members) {
            if (seen.contains(key))
                fail(QStringLiteral("'%1' is there twice").arg(key), item.line);
            seen.insert(key);
        }
    }

    // "name=" of an argument, whose value is next; false: it has none
    bool addArgument(PyNode& node) {
        const qsizetype before = m_at;
        const QString key = word();
        skip(false);
        if (key.isEmpty() || peek() != QLatin1Char('=') || peek(1) == QLatin1Char('=')) {
            m_at = before;
            if (!node.members.empty())
                fail(QStringLiteral("%1(): a value without a name follows one with a name")
                         .arg(node.name));
            return false;
        }
        ++m_at;
        if (node.member(key.toLatin1().constData()))
            fail(QStringLiteral("%1(): '%2' is given twice").arg(node.name, key));
        skip(true);
        node.members.emplace_back(key, PyNode());
        return true;
    }

    static void makeSet(PyNode& node) {
        if (!node.members.empty() || node.items.size() > 1)
            return;
        QVariantList items;
        if (!node.items.empty() &&
            !(node.items[0].isValue() && pySequence(node.items[0].value(), &items)))
            return;
        PyNode set;
        set.line = node.line;
        set.literal = QVariant::fromValue(PySet{items});
        node = std::move(set);
    }

    // A text, a number, True, False or None; false: a call, of which the name
    // and "(" are read
    bool scalar(PyNode& node) {
        const QChar c = peek();
        if (c == QLatin1Char('\'') || c == QLatin1Char('"')) {
            node.literal = string();
            return true;
        }
        double d = 0;
        qlonglong n = 0;
        bool whole = false;
        const qsizetype from = m_at;
        if (number(d, n, whole)) {
            node.literal = whole ? QVariant(n) : QVariant(d);
            node.name = m_text.mid(from, m_at - from);
            return true;
        }
        const QString name = word();
        if (name.isEmpty())
            fail(m_at < m_text.size() ? QStringLiteral("a value is expected, not \"%1\"").arg(c)
                                      : QStringLiteral("a value is missing"));
        if (name == QLatin1String("None"))
            return true;
        if (name == QLatin1String("True") || name == QLatin1String("False")) {
            node.literal = name == QLatin1String("True");
            return true;
        }
        skip(false);
        if (peek() != QLatin1Char('('))
            fail(QStringLiteral("'%1' has no meaning here").arg(name));
        ++m_at;
        node.name = name;
        return false;
    }

    const QString& m_text;
    qsizetype m_at = 0;
    int m_line = 1;
};

} // namespace

const PyNode* PyNode::member(const char* key) const {
    for (const auto& [own, node] : members)
        if (own == QLatin1String(key))
            return &node;
    return nullptr;
}

bool PyNode::isValue() const {
    if (kind == Kind::Call)
        return false;
    return std::all_of(items.begin(), items.end(), [](const PyNode& n) { return n.isValue(); }) &&
           std::all_of(members.begin(), members.end(),
                       [](const auto& m) { return m.second.isValue(); });
}

QVariant PyNode::value() const {
    if (kind == Kind::Literal)
        return literal;
    if (kind == Kind::Dict) {
        QVariantMap out;
        for (const auto& [key, node] : members)
            out[key] = node.value();
        return out;
    }
    QVariantList out;
    for (double d : numbers)
        out << d;
    for (const PyNode& i : items)
        out << i.value();
    return tuple ? QVariant::fromValue(PyTuple{out}) : QVariant(out);
}

std::vector<std::pair<QString, PyNode>> parsePyAssignments(const QString& text) {
    return Parser(text).assignments();
}

} // namespace feusz
