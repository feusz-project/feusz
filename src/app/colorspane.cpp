// SPDX-License-Identifier: GPL-3.0-or-later
#include "colorspane.h"

#include "paletteeditor.h"
#include "teardown.h"

#include "core/document.h"
#include "core/error.h"
#include "core/operations.h"
#include "core/widget.h"
#include "render/colormap.h"
#include "render/palette.h"
#include "render/style.h"

#include <QColorDialog>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace feusz::app {

namespace {

const QString kColor = QStringLiteral("color "), kMap = QStringLiteral("map ");
const QString kOwn = QStringLiteral("built-in "); // (before one of these)

QString colorValue(const Document& doc, const QString& name) {
    QString out;
    for (const auto& [n, value] : doc.customs(CustomKind::Color))
        if (n == name)
            out = value.toString(); // (of two the last counts)
    return out;
}

bool hasColor(const Document& doc, const QString& name) {
    const CustomList& list = doc.customs(CustomKind::Color);
    return std::any_of(list.begin(), list.end(), [&](const auto& c) { return c.first == name; });
}

bool hasMap(const Document& doc, const QString& name) {
    const CustomList& list = doc.customs(CustomKind::Colormap);
    return std::any_of(list.begin(), list.end(), [&](const auto& c) { return c.first == name; });
}

} // namespace

ColorsPane::ColorsPane(Document* doc, QWidget* parent) : PartsPane(doc, parent) {
    setObjectName(QStringLiteral("ColorsPane"));
    setEmptyText(tr("A named color can be chosen wherever a color can, and what uses it follows "
                    "it. A color map gives colors to values, such as those of an image, or to "
                    "several plots.\n\n“New” makes one; “Built-in” has those there are, to copy."));
    list()->setIconSize(QSize(40, 12));
    collapseAtFirst(tr("Built-in colors"));
    collapseAtFirst(tr("Built-in color maps"));
    nameEdit()->setToolTip(tr("The name it is chosen by"));

    QAction* color = newMenu()->addAction(tr("Named color"), this, [this] { addNew(); });
    color->setObjectName(QStringLiteral("NewColor"));
    QAction* map = newMenu()->addAction(tr("Color map"), this, [this] { addMap(); });
    map->setObjectName(QStringLiteral("NewColorMap"));

    m_value = new QLineEdit(this);
    m_value->setObjectName(QStringLiteral("ColorValue"));
    m_value->setPlaceholderText(tr("#RRGGBB, #RRGGBBAA or a name"));
    editorForm()->addRow(tr("Color"), m_value);
    m_choose = new QPushButton(tr("Choose…"), this);
    m_choose->setObjectName(QStringLiteral("ColorChoose"));
    editorForm()->addRow(QString(), m_choose);
    m_replace = new QPushButton(tr("Replace in this document"), this);
    m_replace->setObjectName(QStringLiteral("ColorReplace"));
    m_replace->setToolTip(tr("A color of this document with the same name, used in place of it"));
    editorForm()->addRow(QString(), m_replace);
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("ColorNote"));
    m_note->setWordWrap(true);
    editorLayout()->addWidget(m_note);
    m_editor = new PaletteEditor(document(), this);
    editorLayout()->addWidget(m_editor);

    m_swatch = new QLabel(this);
    m_swatch->setObjectName(QStringLiteral("ColorSwatch"));
    previewLayout()->addWidget(m_swatch);
    previewLayout()->addWidget(m_editor->previewWidget());

    connect(m_value, &QLineEdit::editingFinished, this, &ColorsPane::commit);
    connect(m_choose, &QPushButton::clicked, this, &ColorsPane::chooseColor);
    connect(m_replace, &QPushButton::clicked, this, [this] {
        const QString name = shownName(current());
        const QString value = render::colorName(render::DocColors(*document()).get(name));
        if (attempt([&] { setColor(name, value); }))
            selectColor(name);
    });

    QMenu* more = moreMenu();
    QAction* import = more->addAction(tr("Import color maps…"), this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Import color maps"), {},
                                                       tr("Palettes (*.gpl *.json);;All files (*)"));
        if (f.isEmpty())
            return;
        if (const QString e = importFile(f); !e.isEmpty())
            QMessageBox::warning(this, tr("Error - Feusz"), e);
    });
    import->setObjectName(QStringLiteral("ImportColorMaps"));
    import->setToolTip(tr("A GIMP palette (.gpl), ParaView map or sampled matplotlib RGB or RGBA "
                          "table (.json, values from 0 to 1)"));
    QMenu* library = more->addMenu(tr("From your library"));
    library->setObjectName(QStringLiteral("ColorMapLibrary"));
    connect(library, &QMenu::aboutToShow, this, [this, library] { fillLibrary(library); });
    QAction* keep = more->addAction(tr("Keep this map in your library"), this, [this] {
        if (const QString e = savePaletteToLibrary(*document(), shownName(current())); !e.isEmpty())
            QMessageBox::warning(this, tr("Error - Feusz"), e);
        else
            emit message(tr("“%1” can now be taken into other documents, from your library.")
                             .arg(shownName(current())));
    });
    keep->setObjectName(QStringLiteral("KeepColorMap"));
    keep->setToolTip(tr("For other documents"));
    connect(more, &QMenu::aboutToShow, this, [this, keep] {
        keep->setEnabled(!currentMap().isEmpty());
    });
    addFileActions({DefinitionItem::Kind::Color, DefinitionItem::Kind::ColorMap});
    // (listed once it is shown: the maps are many)
    load({});
}

ColorsPane::~ColorsPane() { disconnectChildren(this); }

QString ColorsPane::currentColor() const {
    return current().startsWith(kColor) ? current().mid(kColor.size()) : QString();
}

QString ColorsPane::currentMap() const {
    return current().startsWith(kMap) ? current().mid(kMap.size()) : QString();
}

QString ColorsPane::shownName(const QString& key) const {
    const QString k = key.startsWith(kOwn) ? key.mid(kOwn.size()) : key;
    return k.section(QLatin1Char(' '), 1);
}

bool ColorsPane::canChange(const QString& key) const { return !key.startsWith(kOwn); }

QIcon ColorsPane::mapIcon(const QString& name) const {
    if (hasMap(*document(), name))
        return paletteSwatch(paletteDefinition(*document(), name));
    auto it = m_icons.find(name);
    if (it == m_icons.end())
        it = m_icons.insert(name, paletteSwatch(paletteDefinition(*document(), name)));
    return *it;
}

QList<PartsPane::Row> ColorsPane::rows() const {
    const Document& doc = *document();
    const render::DocColors colors(doc);
    QList<Row> out;
    QStringList seen;
    const auto row = [&](const QString& key, const QString& group, const QString& value,
                         const QIcon& icon) {
        Row r{key, value};
        r.label = shownName(key);
        r.group = group;
        r.editable = canChange(key);
        r.icon = icon;
        out << r;
    };
    for (const auto& [name, value] : doc.customs(CustomKind::Color)) {
        if (seen.contains(name))
            continue;
        seen << name;
        const QColor c = colors.get(name);
        row(kColor + name, tr("Named colors"), colorValue(doc, name), colorSwatch(c, 40));
        if (!c.isValid())
            out.last().problem = tr("“%1” is not a color").arg(colorValue(doc, name));
    }
    seen.clear();
    for (const auto& [name, value] : doc.customs(CustomKind::Colormap)) {
        if (seen.contains(name))
            continue;
        seen << name;
        const render::PaletteDef def = paletteDefinition(doc, name);
        const int n = int(def.stops.size());
        row(kMap + name, tr("Color maps"),
            def.discrete ? tr("%1 steps").arg(n) : tr("%1 stops").arg(n),
            paletteSwatch(def));
    }
    for (const QString& name : colors.names())
        if (name != QLatin1String("auto") && !hasColor(doc, name))
            row(kOwn + kColor + name, tr("Built-in colors"),
                render::colorName(colors.get(name)), colorSwatch(colors.get(name), 40));
    for (const QString& name : render::paletteNames(doc))
        if (!hasMap(doc, name))
            row(kOwn + kMap + name, tr("Built-in color maps"), {}, mapIcon(name));
    return out;
}

void ColorsPane::load(const QString& key) {
    const Document& doc = *document();
    const bool own = canChange(key);
    const QString kind = own ? key : key.mid(kOwn.size());
    const bool color = kind.startsWith(kColor), map = kind.startsWith(kMap);
    const QString name = shownName(key);
    editorForm()->setRowVisible(m_value, color);
    editorForm()->setRowVisible(m_choose, color && own);
    editorForm()->setRowVisible(m_replace, color && !own);
    m_editor->setVisible(map);
    m_editor->previewWidget()->setVisible(map);
    m_swatch->setVisible(color);
    m_editor->setCurrent(map ? name : QString());
    m_editor->setEnabled(map && own);
    QString note;
    if (color) {
        const QColor c = render::DocColors(doc).get(name);
        if (!m_value->hasFocus() || !m_value->isModified())
            m_value->setText(own ? colorValue(doc, name) : render::colorName(c));
        m_value->setReadOnly(!own);
        m_swatch->setPixmap(colorSwatch(c).pixmap(16, 12).scaled(192, 72));
        if (own && !c.isValid())
            showProblem(tr("“%1” is not a color").arg(colorValue(doc, name)));
        if (name.startsWith(QLatin1String("theme")))
            note = tr("An automatic color (auto): theme1, theme2, … are those of the document's "
                      "color theme, in the order the plots take them.");
        else if (own)
            note = tr("It is an RGB value, such as #102030, with a transparency #10203080, or the "
                      "name of another color.");
    } else if (map && !own) {
        note = tr("Every document has it. “Duplicate” makes a copy to change.");
    }
    m_note->setText(note);
    m_note->setVisible(!note.isEmpty());
}

void ColorsPane::setColor(const QString& name, const QString& value) {
    CustomList list = document()->customs(CustomKind::Color);
    bool there = false;
    for (auto& c : list)
        if (c.first == name) {
            c.second = value;
            there = true;
        }
    if (!there)
        list.emplace_back(name, value);
    document()->applyOperation(
        std::make_unique<OperationCustomsSet>(CustomKind::Color, std::move(list)));
}

void ColorsPane::commit() {
    const QString name = currentColor(), value = m_value->text().trimmed();
    if (name.isEmpty() || !m_value->isModified())
        return;
    m_value->setModified(false);
    if (value == colorValue(*document(), name))
        return;
    if (!attempt([&] {
            if (!render::DocColors(*document()).get(value).isValid())
                throw Error(QStringLiteral("'%1' is not a color").arg(value));
            setColor(name, value);
        }))
        m_value->setText(colorValue(*document(), name));
}

void ColorsPane::chooseColor() {
    const QString name = currentColor();
    const QColor c = QColorDialog::getColor(render::DocColors(*document()).get(name), this,
                                            tr("Color of “%1”").arg(name),
                                            QColorDialog::ShowAlphaChannel);
    // (the document may have changed meanwhile)
    if (c.isValid() && hasColor(*document(), name))
        attempt([&] { setColor(name, render::colorName(c)); });
}

QString ColorsPane::create() {
    const render::DocColors colors(*document());
    QString name = QStringLiteral("color1");
    for (int i = 2; colors.names().contains(name); ++i)
        name = QStringLiteral("color%1").arg(i);
    setColor(name, QStringLiteral("#3366cc"));
    return kColor + name;
}

QString ColorsPane::addMap(const QString& from) {
    const QString key = addMade([&] {
        return kMap + addPalette(*document(), from, paletteDefinition(*document(), from));
    });
    return shownName(key);
}

QString ColorsPane::copyKey(const QString& key) const {
    const QString name = shownName(key);
    const bool map = (canChange(key) ? key : key.mid(kOwn.size())).startsWith(kMap);
    const QStringList taken =
        map ? render::paletteNames(*document()) : render::DocColors(*document()).names();
    for (int i = 2;; ++i)
        if (const QString n = QStringLiteral("%1_%2").arg(name).arg(i); !taken.contains(n))
            return (map ? kMap : kColor) + n;
}

void ColorsPane::copy(const QString& key, const QString& copy) {
    const QString name = shownName(key), to = shownName(copy);
    if (copy.startsWith(kMap))
        addPalette(*document(), to, paletteDefinition(*document(), name));
    else
        setColor(to, canChange(key)
                         ? colorValue(*document(), name)
                         : render::colorName(render::DocColors(*document()).get(name)));
}

void ColorsPane::remove(const QString& key) {
    const QString name = shownName(key);
    if (key.startsWith(kMap)) {
        removePalette(*document(), name);
        return;
    }
    CustomList list = document()->customs(CustomKind::Color);
    std::erase_if(list, [&](const auto& c) { return c.first == name; });
    document()->applyOperation(
        std::make_unique<OperationCustomsSet>(CustomKind::Color, std::move(list)));
}

void ColorsPane::rename(const QString& from, const QString& to) {
    if (from.startsWith(kMap)) {
        m_renamed = kMap + renamePalette(*document(), shownName(from), to);
    } else {
        renameColor(*document(), shownName(from), to);
        m_renamed = kColor + to.trimmed();
    }
}

QString ColorsPane::renamedKey(const QString&, const QString&) const { return m_renamed; }

std::vector<DatasetReference> ColorsPane::uses(const QString& key) const {
    std::vector<DatasetReference> out;
    const QString name = shownName(key);
    const bool map = (canChange(key) ? key : key.mid(kOwn.size())).startsWith(kMap);
    for (const QString& path : map ? paletteUses(*document(), name) : colorUses(*document(), name)) {
        QString widget = path;
        do {
            widget.truncate(widget.lastIndexOf(QLatin1Char('/')));
        } while (!widget.isEmpty() && !document()->findWidget(widget));
        // ("PlotLine/color": a widget has several)
        const QLatin1String styles("/StyleSheet/");
        out.push_back({path, path.startsWith(styles) ? path.mid(styles.size())
                                                     : path.mid(widget.size() + 1)});
    }
    return out;
}

void ColorsPane::selectTaken(const QString& name) {
    if (!selectColor(name))
        selectMap(name);
}

QString ColorsPane::importFile(const QString& filename) {
    QStringList added;
    QString problem;
    attempt([&] {
        document()->applyBatch(QStringLiteral("import color maps"),
                               [&] { problem = importPaletteFile(*document(), filename, &added); });
    });
    if (!added.isEmpty())
        selectMap(added.last());
    return problem;
}

void ColorsPane::fillLibrary(QMenu* menu) {
    menu->clear();
    const auto maps = libraryPalettes();
    if (maps.empty())
        menu->addAction(tr("(none kept yet)"))->setEnabled(false);
    for (const auto& [name, file] : maps)
        menu->addAction(name, this, [this, f = file] {
            if (const QString e = importFile(f); !e.isEmpty())
                QMessageBox::warning(this, tr("Error - Feusz"), e);
        });
    menu->addSeparator();
    menu->addAction(tr("Open its folder"), this, [] {
        QDir().mkpath(paletteLibraryDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(paletteLibraryDir()));
    });
}

} // namespace feusz::app
