// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/svgembed.h"

#include <algorithm>

#include <QBuffer>
#include <QCryptographicHash>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace feusz {

namespace {

constexpr int kVersion = 1;
constexpr qsizetype kLine = 76;
// About 1 MB of text a part, as libxml2 refuses a text of many MB unless told
// not to
constexpr qsizetype kPart = kLine * 13800;
static_assert(kLine % 4 == 0);
// Characters an entity may stand for: those of editors are namespaces. (With
// Qt's 4096, a small file could give a very long text)
constexpr int kEntityLimit = 256;

const QString kSvgNamespace = QStringLiteral("http://www.w3.org/2000/svg");

bool isSvgElement(const QXmlStreamReader& r, QLatin1String name) {
    return r.name() == name && (r.namespaceUri() == kSvgNamespace || r.namespaceUri().isEmpty());
}

bool isOurs(const QXmlStreamReader& r, QLatin1String name) {
    return r.name() == name && r.namespaceUri() == QLatin1String(kSvgDocumentNamespace);
}

QByteArray withoutSpace(const QString& text) {
    QByteArray out;
    out.reserve(text.size());
    for (const QChar c : text)
        if (c != u' ' && c != u'\n' && c != u'\r' && c != u'\t')
            out.append(c.unicode() < 128 ? char(c.unicode()) : '?'); // (no Base64)
    return out;
}

// The element the reader is at the start of, read to its end
void readDocument(QXmlStreamReader& r, EmbeddedDocument& out) {
    const QXmlStreamAttributes a = r.attributes();
    const auto value = [&](const char* name) { return a.value(QLatin1String(name)).toString(); };
    bool number = false;
    const int version = value("version").toInt(&number);
    const QString damaged = QStringLiteral("The document in the image is damaged");
    if (!number || version < 1)
        out.error = damaged;
    else if (version > kVersion)
        out.error = QStringLiteral("The document in the image was saved by a newer Feusz");
    else if (value("encoding") != QLatin1String("base64"))
        out.error = QStringLiteral("The document in the image is encoded as '%1', which this "
                                   "version of Feusz does not read")
                        .arg(value("encoding"));
    if (!out.error.isEmpty()) {
        r.skipCurrentElement();
        return;
    }
    const QByteArray hash = value("sha256").toLatin1();
    QByteArray text;
    while (r.readNextStartElement()) {
        if (isOurs(r, QLatin1String("part")))
            text += withoutSpace(r.readElementText());
        else
            r.skipCurrentElement();
    }
    if (r.hasError()) {
        out.error = damaged;
        return;
    }
    const auto bytes = QByteArray::fromBase64Encoding(text, QByteArray::AbortOnBase64DecodingErrors);
    if (!bytes)
        out.error = damaged;
    else if (QCryptographicHash::hash(*bytes, QCryptographicHash::Sha256).toHex() != hash)
        out.error = QStringLiteral("The document in the image has been changed or damaged "
                                   "(its hash does not match)");
    else
        out.text = QString::fromUtf8(*bytes);
}

} // namespace

bool isSvg(QIODevice& file) {
    file.seek(0);
    // (commands are told from it by their first character)
    const QByteArray mark = file.peek(3);
    if (mark == "\xef\xbb\xbf")
        file.skip(3);
    if (!mark.startsWith("\xff\xfe") && !mark.startsWith("\xfe\xff")) { // (no UTF-16)
        char c = 0;
        do {
            if (!file.getChar(&c))
                return false;
        } while (c == ' ' || c == '\t' || c == '\r' || c == '\n');
        if (c != '<')
            return false;
    }
    file.seek(0);
    QXmlStreamReader r(&file);
    r.setEntityExpansionLimit(kEntityLimit);
    return r.readNextStartElement() && isSvgElement(r, QLatin1String("svg"));
}

bool isSvg(const QByteArray& bytes) {
    QBuffer buffer;
    buffer.setData(bytes);
    return buffer.open(QIODevice::ReadOnly) && isSvg(buffer);
}

void writeSvgDocument(QXmlStreamWriter& w, const QString& document) {
    const QString ns = QLatin1String(kSvgDocumentNamespace);
    const QByteArray utf8 = document.toUtf8();
    const QByteArray text = utf8.toBase64();
    w.writeStartElement(QStringLiteral("metadata"));
    w.writeNamespace(ns, QStringLiteral("feusz"));
    w.writeStartElement(ns, QStringLiteral("document"));
    w.writeAttribute(QStringLiteral("version"), QString::number(kVersion));
    w.writeAttribute(QStringLiteral("generator"), QStringLiteral("Feusz"));
    w.writeAttribute(QStringLiteral("encoding"), QStringLiteral("base64"));
    w.writeAttribute(
        QStringLiteral("sha256"),
        QString::fromLatin1(QCryptographicHash::hash(utf8, QCryptographicHash::Sha256).toHex()));
    for (qsizetype part = 0; part < text.size(); part += kPart) {
        const qsizetype end = std::min(part + kPart, text.size());
        QString lines = QStringLiteral("\n");
        for (qsizetype at = part; at < end; at += kLine)
            lines += QLatin1String(text.constData() + at, std::min(kLine, end - at)) +
                     QLatin1Char('\n');
        w.writeTextElement(ns, QStringLiteral("part"), lines);
    }
    w.writeEndElement();
    w.writeEndElement();
}

EmbeddedDocument documentFromSvg(const QByteArray& svg) {
    EmbeddedDocument out;
    QXmlStreamReader r(svg);
    r.setEntityExpansionLimit(kEntityLimit);
    if (r.readNextStartElement() && isSvgElement(r, QLatin1String("svg")))
        // (only of the root: one within is that of a picture put into this one)
        while (r.readNextStartElement()) {
            if (!isSvgElement(r, QLatin1String("metadata"))) {
                r.skipCurrentElement();
                continue;
            }
            while (r.readNextStartElement()) {
                if (!isOurs(r, QLatin1String("document"))) {
                    r.skipCurrentElement();
                    continue;
                }
                if (out.found) {
                    out.text.clear();
                    out.error = QStringLiteral("The image holds several Feusz documents");
                    return out;
                }
                out.found = true;
                readDocument(r, out);
            }
        }
    // (what is wrong after the document does not matter: its hash is right)
    if (!out.found)
        out.error = r.hasError()
                        ? QStringLiteral("The image cannot be read (line %1: %2)")
                              .arg(r.lineNumber())
                              .arg(r.errorString())
                        : QStringLiteral("The image holds no Feusz document");
    return out;
}

} // namespace feusz
