// SPDX-License-Identifier: GPL-3.0-or-later
#include "settingicons.h"

#include "icons.h"
#include "render/colormap.h"
#include "render/palette.h"
#include "render/displaylist.h"
#include "render/markers.h"
#include "render/painter.h"
#include "render/style.h"

#include <QCoreApplication>
#include <QHash>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPixmap>

#include <algorithm>
#include <functional>
#include <memory>

namespace feusz::app {

namespace {

// Veusz setting.FillStyle._fillcnvt
Qt::BrushStyle qtBrushStyle(const QString& name, bool& known) {
    static const QHash<QString, Qt::BrushStyle> styles{
        {QStringLiteral("solid"), Qt::SolidPattern},
        {QStringLiteral("horizontal"), Qt::HorPattern},
        {QStringLiteral("vertical"), Qt::VerPattern},
        {QStringLiteral("cross"), Qt::CrossPattern},
        {QStringLiteral("forward diagonals"), Qt::FDiagPattern},
        {QStringLiteral("backward diagonals"), Qt::BDiagPattern},
        {QStringLiteral("diagonal cross"), Qt::DiagCrossPattern},
        {QStringLiteral("94% dense"), Qt::Dense1Pattern},
        {QStringLiteral("88% dense"), Qt::Dense2Pattern},
        {QStringLiteral("63% dense"), Qt::Dense3Pattern},
        {QStringLiteral("50% dense"), Qt::Dense4Pattern},
        {QStringLiteral("37% dense"), Qt::Dense5Pattern},
        {QStringLiteral("12% dense"), Qt::Dense6Pattern},
        {QStringLiteral("6% dense"), Qt::Dense7Pattern}};
    known = styles.contains(name);
    return styles.value(name, Qt::NoBrush);
}

// A picture drawn in black, shown in the text's colour of the scheme
class DrawnIcon : public QIconEngine {
public:
    using Draw = std::function<void(QPainter&)>;
    DrawnIcon(QSize size, Draw draw) : m_size(size), m_draw(std::move(draw)) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        const double ratio = painter->device()->devicePixelRatioF();
        QPixmap pix = pixmap((QSizeF(rect.size()) * ratio).toSize(), mode, state);
        pix.setDevicePixelRatio(ratio);
        painter->drawPixmap(rect.topLeft(), pix);
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State) override {
        QPixmap out(size);
        if (size.isEmpty())
            return out;
        out.fill(Qt::transparent);
        QPainter p(&out);
        const double scale = std::min(double(size.width()) / m_size.width(),
                                      double(size.height()) / m_size.height());
        p.save();
        p.translate((size.width() - m_size.width() * scale) / 2,
                    (size.height() - m_size.height() * scale) / 2);
        p.scale(scale, scale);
        p.setClipRect(QRect(QPoint(), m_size));
        m_draw(p);
        p.restore();
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(out.rect(), iconColor(mode));
        return out;
    }
    QIconEngine* clone() const override { return new DrawnIcon(m_size, m_draw); }

private:
    QSize m_size;
    Draw m_draw;
};

QIcon listIcon(render::DisplayList list, QSize size) {
    const auto shown = std::make_shared<const render::DisplayList>(std::move(list));
    return QIcon(new DrawnIcon(size, [shown](QPainter& p) { render::replay(*shown, p); }));
}

QIcon makeIcon(const Document& doc, const QString& cls, const QString& value) {
    const QSize size = settingIconSize(cls);
    if (cls == QLatin1String("LineStyle")) {
        // Veusz LineStyle._generateIcons(): a black line 1pt wide
        if (value != QLatin1String("solid") && render::dashPattern(value).empty())
            return {};
        render::DisplayList list(size);
        QPainterPath line;
        line.moveTo(int(size.width() * 0.1), size.height() / 2);
        line.lineTo(int(size.width() * 0.9), size.height() / 2);
        render::Stroke s;
        s.cap = render::Cap::Flat;
        s.dashes = render::dashPattern(value); // (in units of the 1pt width)
        list.strokePath(line, s);
        return listIcon(std::move(list), size);
    }
    if (cls == QLatin1String("Marker")) {
        // Veusz Marker._generateIcons(): a black outline, half filled
        const auto shape = render::markerShape(value, size.width() * 0.33, 1);
        if (!shape)
            return {};
        return QIcon(new DrawnIcon(size, [shape = *shape, size](QPainter& p) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(Qt::black, 1));
            p.setBrush(shape.fill ? QBrush(QColor(0, 0, 0, 90)) : Qt::NoBrush);
            p.translate(size.width() * 0.5, size.height() * 0.5);
            p.drawPath(shape.path);
        }));
    }
    if (cls == QLatin1String("Arrow")) {
        // Veusz Arrow._generateIcons(): from 0.4 of the width to beyond it
        // (the values are the setting's choices, Veusz ArrowCodes)
        render::DisplayList list(size);
        render::Stroke s;
        render::plotLineArrow(list, size.width() * 0.4, size.height() * 0.5, size.width() * 2, 0,
                              size.width() * 0.2, value, value, s, render::Fill{Qt::black});
        return listIcon(std::move(list), size);
    }
    if (cls == QLatin1String("FillStyle")) {
        // Veusz FillStyle._generateIcons(): Qt's pattern
        bool known = false;
        const Qt::BrushStyle style = qtBrushStyle(value, known);
        if (!known)
            return {};
        return QIcon(new DrawnIcon(size, [style, size](QPainter& p) {
            p.fillRect(QRect(QPoint(), size), QBrush(QColor(0, 0, 0, 170), style));
        }));
    }
    if (cls == QLatin1String("ErrorStyle")) // (Veusz ErrorStyle._generateIcons())
        return icon(QStringLiteral("error_") + value);
    if (cls == QLatin1String("FillStyleExtended")) {
        // Veusz FillStyleExtended._generateIcons(): black, lines 0.5pt
        // apart 5pt (the values are the setting's choices)
        const render::Context ctx(doc, size);
        render::DisplayList list(size);
        render::BrushStyle brush;
        brush.style = value;
        brush.color = QStringLiteral("black");
        brush.patternspacing = 5;
        brush.linewidth = 0.5;
        QPainterPath path;
        path.addRect(0, 0, size.width(), size.height());
        ctx.fillPath(list, brush, path);
        return listIcon(std::move(list), size);
    }
    return {};
}

} // namespace

QSize settingIconSize(const QString& cls) {
    if (cls == QLatin1String("LineStyle"))
        return {24, 8};
    if (cls == QLatin1String("Colormap") || cls == QLatin1String("Palette"))
        return {32, 12};
    if (cls == QLatin1String("Marker") || cls == QLatin1String("Arrow") ||
        cls == QLatin1String("ErrorStyle"))
        return {16, 16};
    return {12, 12};
}

QIcon settingIcon(const Document& doc, const QString& cls, const QString& value) {
    if (cls == QLatin1String("Colormap")) {
        // Veusz Colormap._generateIcons(): the map along the icon (not
        // kept: the document's own maps can change)
        const QSize size = settingIconSize(cls);
        QImage image(size, QImage::Format_ARGB32);
        const render::ColorMap cmap = render::colorMap(doc, value, false);
        for (int x = 0; x < size.width(); ++x) {
            const QColor c = render::colorOfFraction(double(x) / (size.width() - 1), cmap);
            for (int y = 0; y < size.height(); ++y)
                image.setPixelColor(x, y, c);
        }
        return QIcon(QPixmap::fromImage(image));
    }
    if (cls == QLatin1String("Palette")) {
        // (Feusz) the palette along the icon, its steps if discrete
        const QSize size = settingIconSize(cls);
        QImage image(size, QImage::Format_ARGB32);
        const render::DocColors colors(doc);
        const render::Palette palette(doc, colors, value, false);
        for (int x = 0; x < size.width(); ++x) {
            const QColor c =
                colors.get(palette.fractionName((double(x) + 0.5) / double(size.width())));
            for (int y = 0; y < size.height(); ++y)
                image.setPixelColor(x, y, c);
        }
        return QIcon(QPixmap::fromImage(image));
    }
    // (drawn once each; FillStyleExtended's do not depend on the document)
    static QHash<QString, QIcon> cache;
    // (pictures must not outlive the application)
    static const bool cleared = (qAddPostRoutine([] { cache.clear(); }), true);
    Q_UNUSED(cleared);
    const QString key = cls + QLatin1Char('\n') + value;
    if (const auto it = cache.constFind(key); it != cache.constEnd())
        return *it;
    const QIcon icon = makeIcon(doc, cls, value);
    cache.insert(key, icon);
    return icon;
}

// Veusz ColorModel.makeIcon(): a swatch; checks for "auto" and
// "transparent"
QIcon colorIcon(const render::DocColors& colors, const QString& name) {
    constexpr int xw = 16, yw = 12;
    QImage image(xw, yw, QImage::Format_ARGB32);
    const QString lower = name.toLower();
    if (lower == QLatin1String("auto") || lower == QLatin1String("transparent")) {
        const QList<QColor> cols =
            lower == QLatin1String("auto")
                ? QList<QColor>{QColor(QStringLiteral("orange")), QColor(QStringLiteral("skyblue")),
                                QColor(QStringLiteral("green"))}
                : QList<QColor>{QColor(QStringLiteral("lightgrey")),
                                QColor(QStringLiteral("darkgrey"))};
        for (int x = 0; x < xw; ++x)
            for (int y = 0; y < yw; ++y)
                image.setPixelColor(x, y, cols[(x / 4 + y / 4) % cols.size()]);
    } else {
        image.fill(colors.get(name));
    }
    return QIcon(QPixmap::fromImage(image));
}

QIcon gradientIcon(const render::DocColors& colors, const QString& way, const QString& first,
                   const QString& second) {
    using Kind = render::Gradient::Kind;
    const QSize size(32, 16);
    render::Fill fill{colors.get(first == QLatin1String("auto") ? QStringLiteral("theme1") : first)};
    render::Gradient g;
    g.kind = way == QLatin1String("vertical")        ? Kind::Vertical
             : way == QLatin1String("diagonal down") ? Kind::DiagonalDown
             : way == QLatin1String("diagonal up")   ? Kind::DiagonalUp
             : way == QLatin1String("radial")        ? Kind::Radial
                                                     : Kind::Horizontal;
    g.color2 = colors.get(second);
    g.box = QRectF(QPointF(0, 0), size);
    fill.gradient = g;
    QPixmap pix(size);
    pix.fill(Qt::white);
    QPainter p(&pix);
    p.fillRect(pix.rect(), render::toQBrush(fill));
    p.setPen(Qt::gray);
    p.drawRect(pix.rect().adjusted(0, 0, -1, -1));
    p.end();
    return QIcon(pix);
}

} // namespace feusz::app
