/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QVector>
#include "romdata.h"

// Works on the changes that versions of one ROM made to the original.
namespace versions {

enum class Mode {
    Together,       // the changes of both
    OnlyFirst,      // what the first changed, without what the second changed
    Common,         // only what both changed
};

struct Conflict { int offset = 0; QByteArray first, second; };

struct Combined {
    QByteArray        data;         // empty: the sizes do not match
    QVector<Conflict> conflicts;    // changed by both, to different values
    int               changed = 0;  // bytes that differ from the original
};

// Values are taken whole: two edits of one 16-bit cell never end up mixed.
// The cell size comes from `maps`; elsewhere it is two bytes.
// `identical` narrows OnlyFirst / Common to cells both set to the same value.
// `preferSecond` decides the conflicts of Together and Common.
Combined combine(const QByteArray &original, const QByteArray &first, const QByteArray &second,
                 const QVector<MapInfo> &maps, Mode mode, bool identical = false,
                 bool preferSecond = false);

// Start of the next / previous changed stretch as seen from `from`; -1 if none.
int nextChange(const QByteArray &original, const QByteArray &current, int from);
int previousChange(const QByteArray &original, const QByteArray &current, int from);

} // namespace versions
