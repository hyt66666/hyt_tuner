/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QStringList>
#include <QVector>
#include "Simk4xMaps.h"

// Names the maps found in the program code with the definition of another
// software version.
//
// The linker puts the maps of these ECUs in alphabetical order.  So a list of
// names from any version fits like a zip fastener: the names keep their
// order, a name fits only a map of the same cell width, and its axes have to
// be read with the variable that this quantity has everywhere else.  The ROM
// the names come from is not needed.
class Simk4xNames {
    Q_DECLARE_TR_FUNCTIONS(Simk4xNames)
public:
    struct Reference {
        QString     name;
        int         address = 0, bytes = 1;
        int         columns = 1, rows = 0;                    // rows is 0 for a curve
        CompuMethod scaling;
        bool        hasScaling = false;
    };
    // The maps with a Siemens name among `maps`, by address.
    static QVector<Reference> references(const QVector<MapInfo> &maps);

    enum class Certainty {
        Sure,                        // size, order and axes agree
        Resized,                     // has another size than in the other version
        Group                        // one of several that cannot be told apart
    };
    struct Named {
        int         map = 0, reference = 0;                   // indexes
        Certainty   certainty = Certainty::Sure;
        QStringList possible;                                 // names, for a group
    };
    static QVector<Named> assign(const QVector<Simk4xMaps::Map> &maps, const QVector<Reference> &references);

    struct Applied {
        int         sure = 0, resized = 0, group = 0;         // new definitions
        QStringList completed;                                // had no unit or axis yet
        QStringList fixed;                                    // had one of the known mistakes
        int         unnamed = 0;                              // maps of this ROM without a name
        int         total() const { return sure + resized + group; }
    };
    // Adds the names to `defined`.  Definitions that exist keep their name;
    // only what they lack is filled in.  `version` is where the names are from.
    static Applied apply(const QByteArray &rom, const QVector<MapInfo> &from, const QString &version, QVector<MapInfo> &defined);
};
