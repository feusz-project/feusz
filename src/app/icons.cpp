// SPDX-License-Identifier: GPL-3.0-or-later
#include "icons.h"

#include "uicolors.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QPalette>
#include <QStyle>
#include <QSvgRenderer>

namespace feusz::app {

namespace {

// The colours that tell kinds of parts, as the SVG files have them, and what
// they are in dark schemes
constexpr struct {
    const char *light, *dark;
} kIconColors[] = {
    {"#2563eb", "#60a5fa"}, // data; in the icons of settings, what is set
    {"#047857", "#34d399"}, // functions
    {"#9333ea", "#c084fc"}, // analysis
    {"#b45309", "#fbbf24"}, // statistics
    {"#be185d", "#f472b6"}, // texts, shapes and pictures
};

// The lines are of the text's colour ("currentColor") as the palette has it
// when they are drawn, so they follow the colour scheme
class LineIcon : public QIconEngine {
public:
    // `part`: of a part or a setting, not of a command
    LineIcon(QByteArray svg, bool part, QColor own = {})
        : m_svg(std::move(svg)), m_part(part), m_own(own) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        // (parts keep their colours, which tell the kind: trees draw all "on")
        const bool on = state == QIcon::On && !m_part && mode != QIcon::Disabled &&
                        mode != QIcon::Selected;
        // (not on a row drawn in the highlight's colour)
        const bool own = m_own.isValid() && mode != QIcon::Disabled &&
                         (mode != QIcon::Selected ||
                          iconColor(QIcon::Selected) == iconColor(QIcon::Normal));
        const QColor text = iconColor(QIcon::Normal);
        const QColor color = own ? m_own : on ? accentColor() : iconColor(mode);
        // (all of one colour where that says more: cannot be used, chosen)
        const bool plain = own || on || color != text;
        QByteArray svg = m_svg;
        svg.replace("currentColor", color.name().toLatin1());
        const bool dark = darkScheme();
        if (plain || dark)
            for (const auto& c : kIconColors)
                svg.replace(c.light, plain ? color.name().toLatin1() : QByteArray(c.dark));
        // (a colour let through, as Windows' of what is disabled)
        painter->save();
        painter->setOpacity(painter->opacity() * color.alphaF());
        QSvgRenderer(svg).render(painter, QRectF(rect));
        painter->restore();
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap out(size);
        if (size.isEmpty())
            return out;
        out.fill(Qt::transparent);
        QPainter p(&out);
        paint(&p, QRect(QPoint(), size), mode, state);
        return out;
    }
    QIconEngine* clone() const override { return new LineIcon(m_svg, m_part, m_own); }

private:
    QByteArray m_svg;
    bool m_part;
    QColor m_own;
};

} // namespace

QColor iconColor(QIcon::Mode mode) {
    const QPalette pal = QApplication::palette();
    if (mode == QIcon::Disabled)
        return pal.color(QPalette::Disabled, QPalette::WindowText);
    // (Windows' styles draw a row chosen in a pale grey, with the usual text:
    // the palette's HighlightedText, white, is not seen there)
    if (mode == QIcon::Selected &&
        !QApplication::style()->name().startsWith(QLatin1String("windows"), Qt::CaseInsensitive))
        return pal.color(QPalette::Active, QPalette::HighlightedText);
    return pal.color(QPalette::Active, QPalette::WindowText);
}

QColor accentColor() {
    // (the highlight, dark or light enough to be read on the window's
    // colour: 3 to 1 at least, as WCAG asks of parts of an interface)
    const QPalette pal = QApplication::palette();
    const QColor window = pal.color(QPalette::Active, QPalette::Window);
    const bool dark = textOn(window) == QColor(Qt::white);
    QColor c = pal.color(QPalette::Active, QPalette::Highlight);
    // (Windows gives the accent colour of the user, which may be a grey: a
    // button filled with it looked as if it could not be pressed. Not on
    // black, a contrast theme's)
    if (c.hsvSaturationF() < 0.5f && window != QColor(Qt::black))
        c = QColor(0x1f, 0x6f, 0xb5);
    for (int i = 0; i < 12; ++i) {
        if (contrastRatio(c, window) >= 4.0)
            break;
        c = dark ? c.lighter(115).toRgb() : c.darker(115).toRgb();
        if (dark && c.value() > 250)
            c = c.toHsv(), c.setHsv(c.hsvHue(), c.hsvSaturation() * 4 / 5, 255), c = c.toRgb();
    }
    return c;
}

QString choiceStyle(const QString& name) {
    const QColor accent = accentColor();
    return QStringLiteral(
               "QFrame#%1{border:1px solid %2;border-radius:5px}"
               "QToolButton{border:1px solid transparent;border-radius:4px;padding:2px 5px}"
               "QToolButton:hover{background:%4}"
               "QToolButton:focus{border:1px dotted %3}"
               "QToolButton:checked{background:%4;border:1px solid %3;color:%3;font-weight:bold}"
               "QToolButton:checked:focus{border:2px solid %5;padding:1px 4px}"
               "QToolButton[popupMode=\"1\"]{padding-right:18px}"
               "QToolButton::menu-button{border:none;width:14px}")
        .arg(name, edgeColor().name(), accent.name(),
             QStringLiteral("rgba(%1,%2,%3,0.14)")
                 .arg(accent.red())
                 .arg(accent.green())
                 .arg(accent.blue()),
             QApplication::palette().color(QPalette::WindowText).name());
}

QIcon icon(const QString& name) {
    // (Veusz caches them too)
    static QHash<QString, QIcon> cache;
    // (pictures must not outlive the application)
    static const bool cleared = (qAddPostRoutine([] { cache.clear(); }), true);
    Q_UNUSED(cleared);
    if (const auto it = cache.constFind(name); it != cache.constEnd())
        return *it;
    const QString file = QStringLiteral(":/icons/") + name + QStringLiteral(".svg");
    QIcon icon;
    if (QFile f(file); f.open(QIODevice::ReadOnly))
        icon = QIcon(new LineIcon(f.readAll(), !name.startsWith(QLatin1String("feusz-"))));
    cache.insert(name, icon);
    return icon;
}

QIcon icon(const QString& name, const QColor& color) {
    QFile f(QStringLiteral(":/icons/") + name + QStringLiteral(".svg"));
    return f.open(QIODevice::ReadOnly) ? QIcon(new LineIcon(f.readAll(), false, color)) : QIcon();
}

QIcon appIcon() {
    return QIcon(QStringLiteral(":/appicon/feusz.svg"));
}

} // namespace feusz::app
