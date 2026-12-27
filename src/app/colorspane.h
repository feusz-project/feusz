// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz) The Colors mode: the document's named colors (Veusz' custom
// colors) and its color maps, with those there are without it to look at and
// copy.
//
// In the list a color is "color NAME" and a map "map NAME", as one name can
// be both; those of every document "built-in color NAME" and "built-in map
// NAME".
#pragma once

#include "partspane.h"

#include <QHash>

namespace feusz::app {

class PaletteEditor;

class ColorsPane final : public PartsPane {
    Q_OBJECT

public:
    explicit ColorsPane(Document* doc, QWidget* parent = nullptr);
    ~ColorsPane() override;

    // the one shown: the name of a color or a map (empty: the other)
    QString currentColor() const;
    QString currentMap() const;
    bool selectColor(const QString& name) { return select(QStringLiteral("color ") + name); }
    bool selectMap(const QString& name) { return select(QStringLiteral("map ") + name); }
    // A new map, a copy of `from`; its name
    QString addMap(const QString& from = QStringLiteral("viridis"));
    // The maps of a file (.gpl, .json) added; empty, or the problem
    QString importFile(const QString& filename);

protected:
    QList<Row> rows() const override;
    void load(const QString& key) override;
    QString create() override;
    void copy(const QString& key, const QString& copy) override;
    void remove(const QString& key) override;
    void rename(const QString& from, const QString& to) override;
    QString shownName(const QString& key) const override;
    QString renamedKey(const QString& from, const QString& to) const override;
    QString copyKey(const QString& key) const override;
    bool canChange(const QString& key) const override;
    std::vector<DatasetReference> uses(const QString& key) const override;
    QStringList inputsOf(const QString&) const override { return {}; }
    void selectTaken(const QString& name) override;

private:
    void setColor(const QString& name, const QString& value);
    void commit();
    void chooseColor();
    void fillLibrary(QMenu* menu);
    QIcon mapIcon(const QString& name) const;

    QLineEdit* m_value;
    QPushButton *m_choose, *m_replace;
    QLabel *m_swatch, *m_note;
    PaletteEditor* m_editor;
    QString m_renamed; // (what the last one renamed got: it may be another)
    mutable QHash<QString, QIcon> m_icons; // (of the maps of every document)
};

} // namespace feusz::app
