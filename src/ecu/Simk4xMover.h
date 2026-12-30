/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QHash>
#include <QStringList>
#include <QVector>
#include <optional>
#include "romdata.h"

// Moves definitions from one SIMK4x software version to another.
//
// Two versions share most of their program code.  Where the same instruction
// reads address A in one version and address B in the other, A has moved to
// B.  That works for single bytes as well, which cannot be recognised by
// their value.  The surrounding data has to agree.
class Simk4xMover {
    Q_DECLARE_TR_FUNCTIONS(Simk4xMover)
public:
    struct Result {
        QVector<MapInfo> maps;       // linkConfidence 100 or, if uncertain, 55
        QStringList uncertain;       // names of maps to check
        QStringList missing;         // names of maps that were not found
        QString     error;           // the ROMs cannot be compared
    };
    static Result move(const QByteArray &sourceRom, const QVector<MapInfo> &maps, const QByteArray &targetRom);

    // Calibration an XDF was made for, "655022", from its title or file name.
    static QString versionIn(const QString &text);

private:
    Simk4xMover(const QByteArray &source, const QByteArray &target);
    struct Place { int address = 0; bool sure = false; };
    std::optional<Place> place(int address, int bytes, int count, int width);
    void compareCode(int sourceCode, int targetCode);
    void findPages();
    // Share of equal bytes in and around `bytes` at `address`, 0–1.
    double similar(int address, int bytes, int shift) const;

    const QByteArray &m_a, &m_b;
    int m_from = 0, m_to = 0;                              // calibration area in m_a
    int m_fromB = 0, m_toB = 0;
    QHash<quint16, QHash<quint16, int>> m_operands;        // source operand → target operands
    int m_page[4] = {-1, -1, -1, -1};                      // file offset behind each data page pointer
    struct Point { int address, shift; };
    QVector<Point> m_points;                               // sorted
    QHash<int, std::optional<Place>> m_known;
};
