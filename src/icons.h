/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

// Line icons (lucide, see third_party/lucide). They are drawn when they are
// shown, so they are sharp at every size and always in the active theme.
namespace Icons {

enum class Tint { Text, Dim, Faint, Accent, Good, Bad, Attention, Special, OnAccent };

// `name` is an entry of resources/icons.txt. A disabled icon is drawn faint.
QIcon get(const QString &name, Tint tint = Tint::Dim);

// A short text drawn like an icon, for values that have no picture ("16").
QIcon text(const QString &label, Tint tint = Tint::Dim);

// For places that can only take a picture, such as labels.
QPixmap pixmap(const QString &name, int size, Tint tint = Tint::Dim);

QColor color(Tint tint);
bool   exists(const QString &name);

} // namespace Icons
