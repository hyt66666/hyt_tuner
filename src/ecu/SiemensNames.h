/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QString>
#include <QStringList>
#include "romdata.h"
#include "threadtr.h"

// Puts the names Siemens gives its maps into words.
//
// IP_ISAPWM_DHP_AT__N__TPS reads: a map (IP: interpolated, ID: not), its
// quantity with everything that describes it closer, then the quantities it
// is looked up with, rows first.
class SiemensNames {
    THREAD_TR_FUNCTIONS(SiemensNames)
public:
    enum class Group { None, Ignition, Fuel, Idle, Air, Knock, Lambda, Temperature, Tank, Diagnosis, Torque, Speed, Other };

    // The Siemens name of a map, upper case: its own or, if it was given
    // another one, the one in its description.  Empty if it has none.
    static QString of(const MapInfo &m);

    // "Idle valve duty cycle (dashpot, automatic), by Engine speed × Throttle position"
    static QString explain(const QString &name, bool withAxes = true);
    static QString group(const QString &name);              // translated, for a folder

    // What the map is for, in plain words: a short title and a few sentences.
    // From resources/maps_<language>.tsv; empty if there is none in the language
    // of the program.  Also knows the maps with a name of their own.
    struct Purpose { QString title, text; };
    static Purpose purpose(const MapInfo &m, QString language = {});

    static QStringList words(const QString &name);          // ISAPWM, DHP, AT
    static QStringList axes(const QString &name);           // N, TPS

    // Name and, as far as it is known, scaling of an axis.  The name is empty
    // if the quantity is not known, the unit if its scaling is not.
    struct Quantity { QString name; CompuMethod scaling; bool hasScaling = false; };
    static Quantity axis(const QString &quantity, int bytes);
    // Unit of the cells, from the quantity and the factor they are stored with.
    static QString cellUnit(const QString &name, const CompuMethod &scaling);
};
