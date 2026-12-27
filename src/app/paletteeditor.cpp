// SPDX-License-Identifier: GPL-3.0-or-later
#include "paletteeditor.h"

#include "teardown.h"

#include "core/document.h"
#include "core/error.h"
#include "core/operations.h"
#include "core/pyrepr.h"
#include "core/setting.h"
#include "core/widget.h"
#include "render/colormap.h"
#include "render/style.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace feusz::app {

using render::PaletteDef;

namespace {

using Kind = CustomKind;

// (a chequer under transparent colours)
void drawChequer(QPainter& painter, int width) {
    painter.fillRect(0, 0, width, 12, Qt::white);
    for (int x = 0; x < width; x += 8)
        painter.fillRect(x, x % 16 ? 6 : 0, 8, 6, Qt::lightGray);
}

QPixmap swatchPixmap(const QColor& c, int width) {
    QPixmap p(width, 12);
    QPainter painter(&p);
    drawChequer(painter, width);
    painter.fillRect(p.rect(), c);
    painter.setPen(Qt::black);
    painter.drawRect(p.rect().adjusted(0, 0, -1, -1));
    return p;
}

// The list of a kind with `name`'s entry replaced (appended if none;
// later duplicates, which would win, dropped)
CustomList replaced(const CustomList& list, const QString& name, const QVariant& value) {
    CustomList out;
    bool done = false;
    for (const auto& c : list) {
        if (c.first != name)
            out.push_back(c);
        else if (!done) {
            out.emplace_back(name, value);
            done = true;
        }
    }
    if (!done)
        out.emplace_back(name, value);
    return out;
}

CustomList without(CustomList list, const QString& name) {
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const auto& c) { return c.first == name; }),
               list.end());
    return list;
}

void evenOut(PaletteDef& def) {
    const size_t n = def.stops.size();
    for (size_t i = 0; i < n; ++i)
        def.stops[i].place = n > 1 ? double(i) / double(n - 1) : 0.;
}

// The colour the preview and the lists show at `f` (0 to 1)
QColor shownColor(const PaletteDef& def, double f) {
    if (def.discrete && !def.stops.empty())
        return def.stops[std::min(size_t(f * double(def.stops.size())), def.stops.size() - 1)].color;
    return def.colorAt(f);
}

} // namespace

QIcon colorSwatch(const QColor& c, int width) { return QIcon(swatchPixmap(c, width)); }

QIcon paletteSwatch(const PaletteDef& def) {
    constexpr int w = 40, h = 12;
    QImage img(w, h, QImage::Format_ARGB32);
    for (int x = 0; x < w; ++x) {
        const QColor c = shownColor(def, (x + 0.5) / w);
        for (int y = 0; y < h; ++y)
            img.setPixelColor(x, y, c);
    }
    QPixmap p(w, h);
    QPainter painter(&p);
    drawChequer(painter, w);
    painter.drawImage(0, 0, img);
    painter.end();
    return QIcon(p);
}

PaletteDef paletteDefinition(const Document& doc, const QString& name) {
    if (auto def = render::documentPaletteDef(doc, name))
        return *def;
    return PaletteDef::fromColorMap(render::colorMap(doc, name, false));
}

QString paletteLibraryDir() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
        .filePath(QStringLiteral("palettes"));
}

std::vector<std::pair<QString, QString>> libraryPalettes() {
    std::vector<std::pair<QString, QString>> out;
    const QDir dir(paletteLibraryDir());
    for (const QString& f : dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        QFile file(dir.filePath(f));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        if (const auto p = PaletteDef::fromJson(file.readAll()))
            out.emplace_back(p->first.isEmpty() ? QFileInfo(f).completeBaseName() : p->first,
                             dir.filePath(f));
    }
    std::sort(out.begin(), out.end());
    return out;
}

PaletteEditor::PaletteEditor(Document* doc, QWidget* parent) : QWidget(parent), m_doc(doc) {
    setObjectName(QStringLiteral("PaletteEditor"));
    auto* page = this;
    m_kind = new QComboBox(page);
    m_kind->setObjectName(QStringLiteral("PaletteKind"));
    m_kind->addItem(tr("Continuous"));
    m_kind->addItem(tr("Discrete (steps)"));
    m_space = new QComboBox(page);
    m_space->setObjectName(QStringLiteral("PaletteSpace"));
    m_space->setToolTip(tr("The colour space colours between the stops are blended in"));
    for (auto [space, text] :
         {std::pair{PaletteDef::Space::SRGB, tr("sRGB (as Veusz)")},
          std::pair{PaletteDef::Space::OKLab, tr("OKLab (even lightness)")},
          std::pair{PaletteDef::Space::OKLCH, tr("OKLCH (round the hues)")},
          std::pair{PaletteDef::Space::OKLCHLong, tr("OKLCH (the long way round)")},
          std::pair{PaletteDef::Space::HSV, tr("HSV")}})
        m_space->addItem(text, int(space));
    m_stops = new QTableWidget(0, 2, page);
    m_stops->setObjectName(QStringLiteral("PaletteStops"));
    m_stops->setHorizontalHeaderLabels({tr("Place"), tr("Color")});
    m_stops->horizontalHeader()->setStretchLastSection(true);
    m_stops->setMinimumHeight(260);
    m_stops->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_stops->setSelectionMode(QAbstractItemView::SingleSelection);
    auto* stopAdd = new QPushButton(tr("Add stop"), page);
    stopAdd->setObjectName(QStringLiteral("StopAdd"));
    auto* stopRemove = new QPushButton(tr("Remove stop"), page);
    stopRemove->setObjectName(QStringLiteral("StopRemove"));
    auto* stopColor = new QPushButton(tr("Color…"), page);
    stopColor->setObjectName(QStringLiteral("StopColor"));
    auto* even = new QPushButton(tr("Even out"), page);
    even->setObjectName(QStringLiteral("StopsEven"));
    even->setToolTip(tr("Space the stops evenly"));
    auto* invert = new QPushButton(tr("Invert"), page);
    invert->setObjectName(QStringLiteral("PaletteInvert"));
    // (two in a row: the editor is narrow)
    auto* stopButtons = new QGridLayout;
    int place = 0;
    for (QPushButton* b : {stopAdd, stopRemove, stopColor, even, invert}) {
        stopButtons->addWidget(b, place / 2, place % 2);
        ++place;
    }
    m_start = new QDoubleSpinBox(page);
    m_start->setObjectName(QStringLiteral("RangeStart"));
    m_end = new QDoubleSpinBox(page);
    m_end->setObjectName(QStringLiteral("RangeEnd"));
    for (QDoubleSpinBox* s : {m_start, m_end}) {
        s->setRange(0, 1);
        s->setSingleStep(0.05);
        s->setDecimals(3);
        s->setKeyboardTracking(false);
    }
    auto* range = new QHBoxLayout;
    range->addWidget(m_start);
    range->addWidget(new QLabel(tr("to"), page));
    range->addWidget(m_end);
    range->addStretch();
    m_previewArea = new QWidget(page);
    m_vision = new QComboBox(page);
    m_vision->setObjectName(QStringLiteral("PreviewVision"));
    m_vision->addItem(tr("Normal vision"), QString());
    m_vision->addItem(tr("Protanopia"), QStringLiteral("protanopia"));
    m_vision->addItem(tr("Deuteranopia"), QStringLiteral("deuteranopia"));
    m_vision->addItem(tr("Tritanopia"), QStringLiteral("tritanopia"));
    m_vision->addItem(tr("Greyscale"), QStringLiteral("greyscale"));
    m_preview = new QLabel(page);
    m_preview->setObjectName(QStringLiteral("PalettePreview"));
    m_preview->setMinimumHeight(48);

    auto* form = new QFormLayout(page);
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(tr("&Kind:"), m_kind);
    form->addRow(tr("&Blending:"), m_space);
    form->addRow(tr("Stops:"), m_stops);
    form->addRow(QString(), stopButtons);
    form->addRow(tr("Series range:"), range);
    auto* seen = new QVBoxLayout(m_previewArea);
    seen->setContentsMargins(0, 0, 0, 0);
    seen->addWidget(m_vision, 0, Qt::AlignLeft);
    seen->addWidget(m_preview);

    // ---- behaviour
    auto edited = [this] {
        if (!m_updating)
            commit(editedDef());
    };
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this, edited] {
        if (m_updating)
            return;
        edited();
        showCurrent(); // (the places and blending only for continuous ones)
    });
    connect(m_space, &QComboBox::currentIndexChanged, this, edited);
    connect(m_start, &QDoubleSpinBox::valueChanged, this, edited);
    connect(m_end, &QDoubleSpinBox::valueChanged, this, edited);
    connect(m_stops, &QTableWidget::itemChanged, this, [this, edited](QTableWidgetItem* item) {
        if (m_updating)
            return;
        m_listed.reset(); // (listed as it is understood)
        if (item->column() == 1) {
            // a colour typed: kept if it is one
            const QColor c = render::DocColors::parse(item->text());
            m_updating = true;
            if (c.isValid()) {
                item->setData(Qt::UserRole, c);
                item->setIcon(colorSwatch(c));
            } else {
                item->setText(render::colorName(item->data(Qt::UserRole).value<QColor>()));
            }
            m_updating = false;
        }
        edited();
    });
    connect(m_vision, &QComboBox::currentIndexChanged, this, [this] { updatePreview(); });
    connect(stopColor, &QPushButton::clicked, this, [this] {
        const int row = m_stops->currentRow();
        if (row < 0)
            return;
        const QColor c = QColorDialog::getColor(m_stops->item(row, 1)->data(Qt::UserRole).value<QColor>(), this,
                                                tr("Stop color"),
                                                QColorDialog::ShowAlphaChannel);
        // (the document, and so the table, may have changed meanwhile)
        if (QTableWidgetItem* item = m_stops->item(row, 1); item && c.isValid())
            item->setText(render::colorName(c)); // (itemChanged commits)
    });
    connect(stopAdd, &QPushButton::clicked, this, [this] {
        PaletteDef def = editedDef();
        const int row = std::max(m_stops->currentRow(), 0);
        PaletteDef::Stop s;
        if (def.stops.empty()) {
            s = {0, Qt::black};
        } else if (size_t(row) + 1 < def.stops.size()) {
            s.place = (def.stops[size_t(row)].place + def.stops[size_t(row) + 1].place) / 2;
            s.color = def.discrete ? def.stops[size_t(row)].color : def.colorAt(s.place);
        } else {
            s = def.stops[size_t(row)];
            s.place = std::min(s.place + 0.1, 1.);
        }
        def.stops.insert(def.stops.begin() + std::min<size_t>(size_t(row) + 1, def.stops.size()), s);
        if (def.discrete)
            evenOut(def);
        commit(def);
        showCurrent();
        m_stops->selectRow(std::min(row + 1, m_stops->rowCount() - 1));
    });
    connect(stopRemove, &QPushButton::clicked, this, [this] {
        PaletteDef def = editedDef();
        const int row = m_stops->currentRow();
        if (row < 0 || def.stops.size() <= (def.discrete ? 1u : 2u))
            return;
        def.stops.erase(def.stops.begin() + row);
        if (def.discrete)
            evenOut(def);
        commit(def);
        showCurrent();
    });
    connect(even, &QPushButton::clicked, this, [this] {
        PaletteDef def = editedDef();
        evenOut(def);
        commit(def);
        showCurrent();
    });
    connect(invert, &QPushButton::clicked, this, [this] {
        commit(editedDef().inverted());
        showCurrent();
    });
}

PaletteEditor::~PaletteEditor() { disconnectChildren(this); }

void PaletteEditor::setCurrent(const QString& name) {
    if (m_updating) // (its own change)
        return;
    m_current = name;
    setEnabled(!name.isEmpty());
    if (!name.isEmpty()) {
        showCurrent();
        return;
    }
    m_stops->setRowCount(0);
    m_listed.reset();
    m_preview->clear();
}

void PaletteEditor::showCurrent() {
    const QString& name = m_current;
    if (name.isEmpty())
        return;
    m_def = paletteDefinition(*m_doc, name);
    const bool updating = m_updating;
    m_updating = true;
    m_kind->setCurrentIndex(m_def.discrete ? 1 : 0);
    m_space->setCurrentIndex(m_space->findData(int(m_def.space)));
    m_space->setEnabled(!m_def.discrete);
    m_start->setValue(m_def.start);
    m_end->setValue(m_def.end);
    m_start->setEnabled(!m_def.discrete);
    m_end->setEnabled(!m_def.discrete);
    if (m_listed == m_def) {
        m_updating = updating;
        updatePreview();
        return;
    }
    m_listed = m_def;
    m_stops->setRowCount(int(m_def.stops.size()));
    m_stops->setColumnHidden(0, m_def.discrete);
    for (size_t i = 0; i < m_def.stops.size(); ++i) {
        const auto& s = m_def.stops[i];
        m_stops->setItem(int(i), 0, new QTableWidgetItem(QString::number(s.place, 'g', 6)));
        auto* c = new QTableWidgetItem(colorSwatch(s.color), render::colorName(s.color));
        c->setData(Qt::UserRole, s.color);
        m_stops->setItem(int(i), 1, c);
    }
    m_updating = updating;
    updatePreview();
}

PaletteDef PaletteEditor::editedDef() const {
    PaletteDef def = m_def;
    def.discrete = m_kind->currentIndex() == 1;
    def.space = PaletteDef::Space(m_space->currentData().toInt());
    def.start = std::min(m_start->value(), m_end->value());
    def.end = std::max(m_start->value(), m_end->value());
    def.stops.clear();
    for (int r = 0; r < m_stops->rowCount(); ++r) {
        bool ok = false;
        const double place = m_stops->item(r, 0) ? m_stops->item(r, 0)->text().toDouble(&ok) : 0;
        const QColor c = m_stops->item(r, 1)->data(Qt::UserRole).value<QColor>();
        def.stops.push_back({ok ? std::clamp(place, 0., 1.) : 0., c});
    }
    if (def.discrete)
        evenOut(def);
    return def;
}

void PaletteEditor::updatePreview() {
    const PaletteDef def = editedDef();
    const QString vision = m_vision->currentData().toString();
    constexpr int w = 320, h = 44, series = 6;
    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(Qt::white);
    for (int x = 0; x < w; ++x) {
        const QColor c = render::simulateVision(shownColor(def, (x + 0.5) / w), vision);
        for (int y = 0; y < 24; ++y)
            img.setPixelColor(x, y, c);
    }
    // the colours `series` series take
    QPainter p(&img);
    const int sw = w / series;
    for (int i = 0; i < series; ++i) {
        QColor c;
        if (def.discrete)
            c = def.stops.empty() ? QColor(Qt::black) : def.stops[size_t(i) % def.stops.size()].color;
        else
            c = def.colorAt(def.start + (def.end - def.start) * i / (series - 1));
        p.fillRect(i * sw + 2, 28, sw - 4, h - 30, render::simulateVision(c, vision));
    }
    p.end();
    m_preview->setPixmap(QPixmap::fromImage(img));
}

void PaletteEditor::commit(const PaletteDef& def) {
    const QString name = m_current;
    if (name.isEmpty() || def.stops.empty())
        return;
    m_updating = true;
    {
        auto op = std::make_unique<OperationMultiple>(QStringLiteral("edit color map"));
        op->add(std::make_unique<OperationCustomsSet>(
            Kind::Colormap, replaced(m_doc->customs(Kind::Colormap), name, def.colorMapValue())));
        op->add(std::make_unique<OperationCustomsSet>(
            Kind::Palette, replaced(m_doc->customs(Kind::Palette), name, def.toVariant())));
        m_doc->applyOperation(std::move(op));
    }
    m_def = def;
    m_updating = false;
    updatePreview();
}

namespace {

// A name for a palette: not "-<name>", a palette reversed, nor the colour
// theme's names
QString paletteBaseName(const QString& base) {
    QString b = base.trimmed();
    while (b.startsWith(QLatin1Char('-')))
        b = b.mid(1).trimmed();
    if (b.startsWith(render::kThemePalettePrefix))
        b = b.mid(render::kThemePalettePrefix.size()).trimmed();
    return b.isEmpty() ? QStringLiteral("palette") : b;
}

QString uniqueName(const Document& doc, const QString& base) {
    const QString b = paletteBaseName(base);
    QStringList taken = render::paletteNames(doc);
    taken << render::kThemePalette;
    if (!taken.contains(b))
        return b;
    for (int i = 2;; ++i) {
        const QString n = QStringLiteral("%1_%2").arg(b).arg(i);
        if (!taken.contains(n))
            return n;
    }
}

using SettingChanges = std::vector<std::pair<QString, QVariant>>;

// The settings of the widgets and of the style sheet with a value `changed`
// gives another for: a color, or the name of a map (`map`). The lists of
// lines and fills are tuples with a color in each.
SettingChanges changedColors(const Document& doc, const QString& map, const QString& newMap,
                             const std::function<QString(const QString&)>& changed) {
    std::function<QVariant(const QVariant&)> changedIn = [&](const QVariant& v) -> QVariant {
        if (v.metaType() == QMetaType::fromType<QString>())
            return changed(v.toString());
        QVariantList items;
        if (!pySequence(v, &items))
            return v;
        for (QVariant& item : items)
            item = changedIn(item);
        if (v.metaType() == QMetaType::fromType<PyTuple>())
            return QVariant::fromValue(PyTuple{items});
        return items;
    };
    SettingChanges out;
    std::function<void(const Widget&)> walk = [&](const Widget& w) {
        w.settings().forEachSetting([&](const Setting* s) {
            if (s->state().reference || s->state().expression)
                return;
            const QString cls = s->spec().cls;
            const QString v = s->value().toString();
            if (cls == QLatin1String("Palette") || cls == QLatin1String("Colormap")) {
                if (!map.isEmpty() && v == map)
                    out.emplace_back(s->path(), newMap);
            } else if (cls == QLatin1String("Color")) {
                if (changed(v) != v)
                    out.emplace_back(s->path(), changed(v));
            } else if (cls == QLatin1String("LineSet") || cls == QLatin1String("FillSet")) {
                if (const QVariant to = changedIn(s->value()); pyRepr(to) != pyRepr(s->value()))
                    out.emplace_back(s->path(), to);
            }
        });
        for (const auto& c : w.children())
            walk(*c);
    };
    walk(*doc.root());
    return out;
}

// ... that name map `from`: palettes, color maps, and the colors of an
// element's palette "auto:<name>"
SettingChanges paletteChanges(const Document& doc, const QString& from, const QString& to) {
    return changedColors(doc, from, to, [&](const QString& v) {
        const QString palette = render::elementPalette(v);
        return palette == from                      ? QStringLiteral("auto:") + to
               : palette == QLatin1Char('-') + from ? QStringLiteral("auto:-") + to
                                                    : v;
    });
}

SettingChanges colorChanges(const Document& doc, const QString& from, const QString& to) {
    return changedColors(doc, {}, {}, [&](const QString& v) { return v == from ? to : v; });
}

QStringList paths(const SettingChanges& changes) {
    QStringList out;
    for (const auto& [path, value] : changes)
        out << path;
    return out;
}

CustomList renamed(CustomList list, const QString& from, const QString& to) {
    for (auto& c : list)
        if (c.first == from)
            c.first = to;
    return list;
}

} // namespace

QString addPalette(Document& doc, const QString& name, const PaletteDef& def) {
    const QString unique = uniqueName(doc, name);
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("add color map"));
    CustomList maps = doc.customs(Kind::Colormap);
    maps.emplace_back(unique, def.colorMapValue());
    CustomList defs = doc.customs(Kind::Palette);
    defs.emplace_back(unique, def.toVariant());
    op->add(std::make_unique<OperationCustomsSet>(Kind::Colormap, std::move(maps)));
    op->add(std::make_unique<OperationCustomsSet>(Kind::Palette, std::move(defs)));
    doc.applyOperation(std::move(op));
    return unique;
}

QString renamePalette(Document& doc, const QString& from, const QString& to) {
    if (to.trimmed().isEmpty() || paletteBaseName(to) == from)
        return from; // (as it is)
    const QString unique = uniqueName(doc, to);
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("rename color map"));
    for (const Kind kind : {Kind::Colormap, Kind::Palette})
        op->add(std::make_unique<OperationCustomsSet>(kind,
                                                      renamed(doc.customs(kind), from, unique)));
    for (const auto& [path, value] : paletteChanges(doc, from, unique))
        op->add(OperationSettingSet::value(path, value));
    doc.applyOperation(std::move(op));
    return unique;
}

void renameColor(Document& doc, const QString& from, const QString& to) {
    const QString name = to.trimmed();
    const CustomList& colors = doc.customs(Kind::Color);
    if (name.isEmpty() || name.startsWith(QLatin1Char('#')) || name == QLatin1String("auto") ||
        name.startsWith(QLatin1String("auto:")))
        throw Error(QStringLiteral("'%1' cannot be the name of a color").arg(to));
    if (std::any_of(colors.begin(), colors.end(), [&](const auto& c) { return c.first == name; }))
        throw Error(QStringLiteral("There is a color named '%1' already").arg(name));
    CustomList list = renamed(colors, from, name);
    for (auto& c : list) // (a color given as another)
        if (c.second.toString() == from)
            c.second = name;
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("rename color"));
    op->add(std::make_unique<OperationCustomsSet>(Kind::Color, std::move(list)));
    for (const auto& [path, value] : colorChanges(doc, from, name))
        op->add(OperationSettingSet::value(path, value));
    doc.applyOperation(std::move(op));
}

// (to a name nothing has: those that would change)
QStringList paletteUses(const Document& doc, const QString& name) {
    return paths(paletteChanges(doc, name, QStringLiteral("feusz another name")));
}

QStringList colorUses(const Document& doc, const QString& name) {
    return paths(colorChanges(doc, name, QStringLiteral("feusz another name")));
}

void removePalette(Document& doc, const QString& name) {
    auto op = std::make_unique<OperationMultiple>(QStringLiteral("remove color map"));
    for (const Kind kind : {Kind::Colormap, Kind::Palette})
        op->add(std::make_unique<OperationCustomsSet>(kind, without(doc.customs(kind), name)));
    doc.applyOperation(std::move(op));
}

QString importPaletteFile(Document& doc, const QString& filename, QStringList* added) {
    const render::ImportedPalettes got = render::importPalettes(filename);
    if (!got.error.isEmpty())
        return got.error;
    for (const auto& [name, def] : got.palettes) {
        const QString made = addPalette(doc, name, def);
        if (added)
            *added << made;
    }
    return {};
}

QString savePaletteToLibrary(const Document& doc, const QString& name) {
    if (!QDir().mkpath(paletteLibraryDir()))
        return PaletteEditor::tr("Cannot make the folder '%1'").arg(paletteLibraryDir());
    QString file = name;
    file.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    QSaveFile f(QDir(paletteLibraryDir()).filePath(file + QStringLiteral(".json")));
    if (!f.open(QIODevice::WriteOnly))
        return f.errorString();
    f.write(paletteDefinition(doc, name).toJson(name));
    if (!f.commit())
        return f.errorString();
    return {};
}

} // namespace feusz::app
