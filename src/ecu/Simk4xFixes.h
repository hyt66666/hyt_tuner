/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QStringList>
#include "romdata.h"
#include "threadtr.h"

// Mistakes that the public definitions of SIMK4x ECUs repeat: signed bytes
// read as unsigned ones, offsets that are one step too large, percent where the
// throttle angle is in degrees, axes without a unit and maps with a wrong name.
//
// What is corrected is only how values are shown, never the ROM.  A scaling is
// replaced only if it is the one known to be wrong, so own changes stay.
class Simk4xFixes {
    THREAD_TR_FUNCTIONS(Simk4xFixes)
public:
    // Names (the new ones) of the definitions that were corrected.
    static QStringList apply(QVector<MapInfo> &maps);
};
