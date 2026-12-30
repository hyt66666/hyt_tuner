/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QColor>
#include <QString>

#include "appconfig.h"

// Colours of the interface.
//
// Most widgets were written for one dark palette and carry its hex values in
// their style sheets. Instead of leaving them dark on every other theme, all
// such strings pass through css(): each literal is recognised by what it was
// used for (surface, border, text, status colour ...) and replaced by the
// matching colour of the active theme. New code should prefer the named
// functions below.
namespace Theme {

bool isLight();

// Status and accent colours that are not part of AppColors. "Solid" is for
// fills with white text on top, the plain one for text and thin lines.
enum class Tone { Accent, Good, Bad, Attention, Special };
QColor tone(Tone t, bool solid = false);

QColor faint();                       // least important text, idle icons
QColor fill(double alpha = 0.055);    // hover / selected background, translucent
QColor blend(const QColor &over, const QColor &under, double amount);

// Surfaces with depth, see bezel.h
QColor surface();                     // cards, tables, fields
QColor faceTop();                     // buttons, lit from above
QColor faceBottom();
QColor edgeTop();
QColor edgeBottom();
QColor accentSoft();                  // behind something that is switched on

// Colour of a map value, 0 = lowest and 1 = highest. `strong` is for surfaces
// without numbers on them.
QColor heat(double t, bool strong = false);

// The colour of the active theme that stands for a colour of the old palette.
QColor color(const QColor &literal);
inline QColor color(const char *literal) { return color(QColor(QLatin1String(literal))); }
inline QColor color(int r, int g, int b, int a = 255) { return color(QColor(r, g, b, a)); }

// The same for every colour in a style sheet or a piece of rich text; point
// sizes follow the text size of the settings.
QString css(const QString &sheet);

// Point size of a font that is set in code.
// A width or height in pixels that holds text, grown with the chosen text size.
int px(int size);
int pt(int size);

// style.qss with the active colours, plus the object styles of uiwidgets.
QString appStyleSheet();

// Family names for style sheets and fonts.
QString uiFamily();
QString monoFamily();

// Swaps the colours of `before` for those of the active theme in the style
// sheets of all existing widgets, so that a theme change needs no restart.
void restyleWidgets(const AppColors &before);

} // namespace Theme
