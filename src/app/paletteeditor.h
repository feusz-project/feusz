// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, colour design §1.3.4) A document's color maps made from stops
// blended in a colour space: their editor, with a preview as people with
// colour vision deficiencies see them, files of other programs and the user's
// library; and where maps and named colors are used (the Colors mode,
// colorspane.h).
#pragma once

#include "render/palette.h"

#include <QWidget>

#include <optional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTableWidget;

namespace feusz {
class Document;
} // namespace feusz

namespace feusz::app {

// --- the color maps of a document

// Adds a map to the document under a name not yet used (from `name`);
// returns that name
QString addPalette(Document& doc, const QString& name, const render::PaletteDef& def);
// The definition of any map (render::paletteNames())
render::PaletteDef paletteDefinition(const Document& doc, const QString& name);
// Adds the maps of a file (importPalettes()), `added` their names; empty, or
// the problem
QString importPaletteFile(Document& doc, const QString& filename, QStringList* added = nullptr);
// `from` given another name (from `to`), with the settings that name it;
// returns that name
QString renamePalette(Document& doc, const QString& from, const QString& to);
void removePalette(Document& doc, const QString& name);

// The folder of the user's library (one JSON file per map)
QString paletteLibraryDir();
// The library's maps, (name, file) by name
std::vector<std::pair<QString, QString>> libraryPalettes();
// Map `name` of the document saved there; empty, or the problem
QString savePaletteToLibrary(const Document& doc, const QString& name);

// --- the settings that name one, by their paths

QStringList paletteUses(const Document& doc, const QString& name);
QStringList colorUses(const Document& doc, const QString& name);
// Named color `from` given name `to`, with these. Throws feusz::Error if that
// is used already.
void renameColor(Document& doc, const QString& from, const QString& to);

// A small picture of a color, for a list or a button
QIcon colorSwatch(const QColor& c, int width = 16);
QIcon paletteSwatch(const render::PaletteDef& def);

class PaletteEditor : public QWidget {
    Q_OBJECT

public:
    explicit PaletteEditor(Document* doc, QWidget* parent = nullptr);
    ~PaletteEditor() override;

    // The map shown, one of the document's to edit or another only to see;
    // empty: none
    const QString& current() const { return m_current; }
    void setCurrent(const QString& name);
    // How it looks, and as whom: to be put elsewhere
    QWidget* previewWidget() const { return m_previewArea; }

private:
    void showCurrent();
    void updatePreview();
    // The map being edited, written to the document (one undo step)
    void commit(const render::PaletteDef& def);
    render::PaletteDef editedDef() const;

    Document* m_doc;
    QString m_current;
    render::PaletteDef m_def;
    std::optional<render::PaletteDef> m_listed; // (what the table was filled with)
    bool m_updating = false;
    QComboBox* m_kind;
    QComboBox* m_space;
    QTableWidget* m_stops;
    QDoubleSpinBox* m_start;
    QDoubleSpinBox* m_end;
    QWidget* m_previewArea;
    QComboBox* m_vision;
    QLabel* m_preview;
};

} // namespace feusz::app
