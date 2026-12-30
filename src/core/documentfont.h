// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz) One font for the whole document. Texts have the font of the default
// styles (StyleSheet/Font/font) unless they, or the default style of their
// kind, name another.
#pragma once

#include <QString>
#include <QStringList>

#include <memory>

namespace feusz {

class Document;
class Operation;

inline constexpr QLatin1String kDocumentFont{"/StyleSheet/Font/font"};

struct DocumentFonts {
    QString font;       // of the default styles
    QStringList own;    // the paths of the settings that name a font themselves
    QStringList bound;  // ... those that a binding sets: they stay
    QStringList labels; // the paths of the texts with "\font{...}" in them: they stay
};
DocumentFonts documentFonts(const Document& doc);

// `font` in the default styles, and `own` back to it: one step to undo.
// nullptr if this changes nothing
std::unique_ptr<Operation> documentFontOperation(const Document& doc, const QString& font);

} // namespace feusz
