/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QStringList>
#include <QVector>
#include "Simk4xMaps.h"
#include "threadtr.h"

// Maps that no public definition names, or names wrongly, for the software
// versions whose program was read through: resources/simk4x_<version>.tsv
//
// A map is taken only if the program of the ROM reads one of that size at that
// address.  What the user named stays.
class Simk4xKnown {
    THREAD_TR_FUNCTIONS(Simk4xKnown)
public:
    // Names of the definitions that were added, or replaced because their name
    // is one of the wrong ones.
    static QStringList apply(const QByteArray &rom, QVector<MapInfo> &defined);
    static QStringList apply(const QString &table, const QVector<Simk4xMaps::Map> &maps, QVector<MapInfo> &defined);
};
