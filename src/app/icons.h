// SPDX-License-Identifier: GPL-3.0-or-later
// Feusz' icons (src/app/icons): lines in the text's colour, and in those of
// parts and settings one more colour, which tells the kind (kIconColors in
// icons.cpp). Both follow the colour scheme. Those of parts and settings have
// the names Veusz gives them, e.g. "button_graph", which its specs refer to.
#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

namespace feusz::app {

// The colour of an icon's lines where the palette is as now: of the text, of
// what cannot be used, or of the text of a row chosen
QColor iconColor(QIcon::Mode mode);

// Veusz utils.getIcon(): the icon called `name`, null if there is none
QIcon icon(const QString& name);
// One of Feusz' own in `color` instead of the text's, for a button filled
// with another colour
QIcon icon(const QString& name, const QColor& color);

// The colour of what is chosen and of a mode's main command: the
// palette's highlight, made to stand out from the window's colour; Feusz'
// blue if that is a grey, which looks like something that cannot be used
QColor accentColor();
// The style sheet of a frame called `name` with tool buttons of which one is
// chosen: filled and bold; the others flat, in one frame
QString choiceStyle(const QString& name);

// Feusz' application icon (src/app/appicon/feusz.svg; provisional until the
// final icon is made)
QIcon appIcon();

} // namespace feusz::app
