/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QStringList>
#include "MapGrid.h"

// Carries the edits of a tuned ROM over to another software version.
//
// locate() finds, for every edited map, where it lives in the target ROM and
// how sure that is.  fill() then calculates the values.  Nothing is written
// here; an item is only `recommended` when the place has been confirmed and
// source and target have the same shape and breakpoints.
class ChangeTransfer {
    Q_DECLARE_TR_FUNCTIONS(ChangeTransfer)
public:
    enum class Mode { Absolute, Percent, Difference };
    static constexpr int kSafeScore = 80;

    struct Side {
        QByteArray       stock, current;    // current = tuned ROM on the source side
        QVector<MapInfo> maps;              // target: may be empty for a bare ROM file
        ByteOrder        byteOrder = ByteOrder::BigEndian;
    };

    struct Item {
        MapInfo     source, target;
        bool        located = false;
        int         score   = 0;            // 0–100, how certain the address is
        QStringList placeNotes, valueNotes; // why it needs a look
        QStringList notes() const { return placeNotes + valueNotes; }
        bool        recommended = false;
        QString     problem;                // non-empty: cannot be transferred
        // Filled by fill():
        mapgrid::Patches patches;
        mapgrid::Grid    before, after;     // target cells
        int changed = 0, clamped = 0, skipped = 0;
    };

    // Maps whose cells differ between stock and current.
    static QVector<MapInfo> editedMaps(const Side &source);
    static QVector<Item> locate(const Side &source, const Side &target);
    static void fill(Item &item, const Side &source, const Side &target, Mode mode);
};
