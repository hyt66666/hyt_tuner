/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include "romdata.h"
#include "threadtr.h"

// Guesses what an unnamed map is for, from its numbers alone.
//
// A bare ROM holds neither names nor units.  But engine speed, pedal position
// or temperature axes have typical ranges, scalings and round breakpoints, and
// the usual maps combine typical axes with a typical value range.  Every known
// combination is weighed against "something else", so an odd map stays unnamed.
// The scalings are those Bosch commonly uses; other makes are rarely guessed.
//
// The result is a hint for the user to confirm, never a definition.
class MapPurpose {
    THREAD_TR_FUNCTIONS(MapPurpose)
public:
    struct Scale {                   // physical = raw × factor + offset
        QString name, unit;
        double  factor = 1, offset = 0;
        bool isKnown() const { return !name.isEmpty(); }
        CompuMethod toCompuMethod() const;
    };
    static constexpr double kPossible = 0.5, kLikely = 0.85;
    struct Option {
        QString name;                // translated
        double  probability = 0;     // 0–1, rough
        Scale   x, y, cells;         // cells may be unknown
        bool    scalesSure = true;   // no other axes or factors fit this purpose as well
        bool    isLikely() const { return probability >= kLikely && scalesSure; }
    };
    struct Guess {
        QVector<Option> options;     // best first, may be empty
        Scale           x, y;        // axes that are clear even if the map is not
        QString         like;        // defined neighbour with the same axes
        QStringList     reasons;     // translated, for the best option
        bool            cellsSigned = false;     // the values only make sense with a sign

        bool isEmpty() const  { return options.isEmpty() && !x.isKnown() && !y.isKnown(); }
        bool isUseful() const { return !options.isEmpty() && options[0].probability >= kPossible; }
        bool isLikely() const { return !options.isEmpty() && options[0].isLikely(); }
        // Short text for lists: "≈ Boost setpoint", with "?" unless likely.
        QString label() const;
    };

    // Guesses for all maps in `maps` that nobody has named yet, by
    // MapInfo::cellDataStart().  `ecu` (e.g. "EDC16U34") may be empty.
    using Guesses = QHash<uint32_t, Guess>;
    static Guesses guess(const QByteArray &rom, const QVector<MapInfo> &maps, ByteOrder order,
                         const QString &ecu);

    // Has nobody named or scaled this map yet?
    static bool isOpen(const MapInfo &m);
    static Guesses guessByOrder(const QVector<MapInfo> &maps);      // for Siemens names
    // Every purpose this class knows, for a selection list.
    static QStringList names();
};
