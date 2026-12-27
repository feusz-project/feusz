// SPDX-License-Identifier: GPL-3.0-or-later
// The document embedded in an SVG file (dev_log/svg_embedding.md): an element
// of Feusz' own namespace in a <metadata> of the root <svg>,
//
//   <feusz:document version="1" generator="Feusz" encoding="base64" sha256="…">
//    <feusz:part>…</feusz:part>…
//   </feusz:document>
//
// The Base64 of the document's UTF-8 is made as a whole, then cut into parts
// at a multiple of four characters; white space in it does not count. The hash
// is that of the UTF-8, and finds damage (not who made it). Such a document is
// opened like one in a PNG file (pngembed.h), under the trust model.
#pragma once

#include "core/pngembed.h"

class QIODevice;
class QXmlStreamWriter;

namespace feusz {

// Names the format for good: files with another could not be read. (No page
// need be there. What changes in it is told by `version`.)
inline constexpr char kSvgDocumentNamespace[] = "https://github.com/feusz/feusz/ns/document";

// Whether this is an XML file with the root <svg>, whatever comes before it.
// `file` is read from its start, and only if it starts like XML.
bool isSvg(QIODevice& file);
bool isSvg(const QByteArray& bytes);

// Writes the <metadata> with `document`: to be a child of the root
void writeSvgDocument(QXmlStreamWriter& w, const QString& document);

EmbeddedDocument documentFromSvg(const QByteArray& svg);

} // namespace feusz
