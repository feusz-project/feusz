// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QPalette>
#include <QString>

#include <utility>
#include <vector>

namespace feusz::app {

// Veusz settingdb colors: the user interface's colours, each the default
// unless chosen in the preferences (color_<name>, a colour's name; empty
// for the default): page (the paper), error and command (the console),
// cntrlline and cntrlcorner (the controls of the widget selected)
QColor uiColor(const QString& name);
QColor defaultUiColor(const QString& name);

// (Feusz) how far two colours are apart, 1 to 21, as WCAG 2 counts it: 4.5
// for text that is read easily, 3 for the parts of an interface
double contrastRatio(const QColor& a, const QColor& b);
// the edge of a frame or a field, seen on the window's colour (3 to 1)
QColor edgeColor();
// black or white, whichever is read more easily on `back`
QColor textOn(const QColor& back);

// `text` made as faint on `back` as `contrast` asks (21: as it is)
QColor textAtContrast(const QColor& back, const QColor& text, double contrast);

// (Feusz) text of less weight, still read easily on `back` (4.5 to 1)
QColor dimTextColor(QPalette::ColorRole back = QPalette::Base);

// (Feusz) the colour of an error's text in the windows, on a dark scheme
// too
QColor errorTextColor();
// (Feusz) whether the application's colours are a dark scheme: its window
// colour darker than its text
bool darkScheme();
// the names, in Veusz' order
const std::vector<QString>& uiColorNames();

// Veusz color_schemes (the preference color_scheme): the name kept and
// the text shown
const std::vector<std::pair<QString, QString>>& colorSchemes();
// Veusz VeuszApp.startup(): the scheme in the preferences applied to the
// application (again when changed: back to the style and palette it
// started with first)
void applyColorScheme();

} // namespace feusz::app
