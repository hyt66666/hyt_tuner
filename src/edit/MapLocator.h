/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QVector>
#include <optional>
#include "romdata.h"

// Answers "where does this byte sequence occur?" quickly for one ROM.
class RomIndex {
public:
    explicit RomIndex(const QByteArray &rom);
    // Offsets in ascending order, at most `limit`.
    QVector<qint64> find(const QByteArray &bytes, int limit) const;
    const QByteArray &rom() const { return m_rom; }

private:
    static constexpr int kKey = 8;       // bytes per indexed window
    quint32 bucket(const char *p) const;
    QByteArray       m_rom;
    int              m_bits = 0;
    QVector<quint32> m_start, m_offsets; // bucket → offsets
};

// Finds the maps of one ROM in another version of it, by their content and by
// the position of their neighbours.
class MapLocator {
public:
    struct Side {
        QByteArray rom;                  // factory data
        ByteOrder  byteOrder = ByteOrder::BigEndian;
    };
    struct Hit {
        bool   found = false;
        qint64 address = 0;              // new MapInfo::address
        int    score = 0;                // 0–100, how certain the address is
        bool   elsewhere = false;        // not where its neighbours are
        bool   copies = false;           // identical copies exist
        bool   changedStock = false;     // factory values differ
        bool   confirmed = false;        // neighbours on both sides agree
    };

    MapLocator(const Side &source, const QVector<MapInfo> &sourceMaps,
               const RomIndex &target, ByteOrder targetOrder);

    Hit find(const MapInfo &m);
    // `m` moved to the hit.  False when an axis could not be found.
    bool move(MapInfo &m, const Hit &hit);

    // Bytes that identify a map: its cells plus the axes stored right in front.
    static QByteArray signature(const QByteArray &rom, const MapInfo &m);
    // Short or nearly constant data turns up all over a ROM and proves nothing.
    static bool distinctive(const QByteArray &bytes);
    static int  cellBytes(const MapInfo &m);

private:
    std::optional<qint64> neighbour(uint32_t from, qint64 to, int dir);
    std::optional<qint64> shift(int index);
    bool moveAxis(AxisInfo &a, int count, const MapInfo &m, qint64 delta);

    Side                              m_src;
    const RomIndex                   &m_tgt;
    ByteOrder                         m_tgtOrder;
    QVector<MapInfo>                  m_sorted;
    QHash<int, std::optional<qint64>> m_shifts;
};
