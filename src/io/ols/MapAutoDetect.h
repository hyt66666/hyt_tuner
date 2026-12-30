/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include <QVector>
#include <cstdint>

#include "../../romdata.h"
#include "../../threadtr.h"

class Project;

namespace ols {

// Finds maps in a bare ROM, without any definition file.
//
// Most ECUs store a map as one record: the number of breakpoints, the axes and
// then the cells.  scan() looks for such records in both byte orders and keeps
// the order and record format the ROM as a whole agrees on.  Only when a ROM
// has hardly any of them does it fall back to axes that merely sit next to
// something smooth; those results are guesses and score 70 at most.
//
// Maps whose axes are stored elsewhere (shared axes) are not found, except in
// SIMK4x ROMs: there the program code tells which axes belong to which map.
struct MapCandidate {
    struct Axis {
        quint32 romAddress = 0;   ///< absolute, like MapCandidate::romAddress
        quint8  bytes      = 2;   ///< 1 or 2
        bool    isSigned   = false;
        QString name;             ///< quantity and unit, if known
        CompuMethod scaling;
        bool    hasScaling = false;
    };

    QString  name;            ///< auto-generated, e.g. "KFR_001A30"
    quint32  romAddress = 0;  ///< first cell, absolute (= baseAddress + ROM offset)
    quint32  width  = 1;      ///< points on the x axis
    quint32  height = 1;      ///< points on the y axis, 1 for a curve
    quint8   cellBytes  = 2;  ///< 1, 2 or 4
    bool     cellSigned = false;
    bool     bigEndian  = false;
    bool     columnMajor = false;  ///< same meaning as MapInfo::columnMajor
    bool     sizeInRom  = false;   ///< the ROM states the size; false = guessed
    Axis     xAxis, yAxis;         ///< yAxis only when height > 1
    bool     fromCode   = false;   ///< read from the program code, not guessed
    double   score      = 0;  ///< 0..100, higher = more confident
    QString  reason;          ///< short human description
};

struct MapAutoDetectOptions {
    int topN = 0;             ///< keep only the N best-scoring candidates (0 = unlimited)
    QVector<MapInfo> defined; ///< maps known already; they reveal units of other axes
};

class MapAutoDetect {
    THREAD_TR_FUNCTIONS(ols::MapAutoDetect)
public:
    /// Candidates in descending score order.
    static QVector<MapCandidate> scan(const QByteArray &rom,
                                       quint32 baseAddress,
                                       const MapAutoDetectOptions &opts = {});

    static QVector<MapCandidate> scanProject(const Project &project,
                                              const MapAutoDetectOptions &opts = {});

    /// Ready to put into a project: axes, byte order and cell type included.
    static MapInfo toMapInfo(const MapCandidate &c, quint32 baseAddress);

    /// Is this a name scan() made up, like "KFR_001A30"?
    static bool isAutoName(const QString &name);

private:
    static QVector<MapCandidate> scanSimk4x(const QByteArray &rom, quint32 baseAddress, const MapAutoDetectOptions &opts);
};

} // namespace ols
