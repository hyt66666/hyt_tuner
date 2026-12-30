/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QVector>
#include <QtEndian>

// Program code of the Infineon C167, as far as the SIMK4x classes need it.
namespace simk4x {

// Instructions are 2 or 4 bytes long; the last word of a long one is an
// address or a constant.
struct Instruction {
    int     at;                  // file offset
    quint8  op, arg;             // the first word
    quint16 operand;             // 0 if short
    bool    isLong;
    quint16 head() const { return quint16(op | arg << 8); }
    int     next() const { return at + (isLong ? 4 : 2); }
};

inline bool isLong(quint8 op)
{
    const int low = op & 15;
    return (low >= 2 && low <= 7) || low == 10;
}

inline QVector<Instruction> decode(const QByteArray &rom, int from, int end)
{
    while (end > from && rom[end - 1] == char(0xFF)) --end;
    QVector<Instruction> out;
    out.reserve(qMax(0, end - from) / 3);
    for (int i = from; i + 4 <= end;) {
        const char *p = rom.constData() + i;
        const bool four = isLong(quint8(*p));
        out.append({i, quint8(p[0]), quint8(p[1]), four ? qFromLittleEndian<quint16>(p + 2) : quint16(0), four});
        i += four ? 4 : 2;
    }
    return out;
}

} // namespace simk4x
