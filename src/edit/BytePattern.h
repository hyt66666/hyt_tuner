/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include <QVector>
#include <bitset>

// A run of bytes to look for, where every place may allow several values:
//
//   ff ?? ?f        anything / any upper half
//   11/22           either one
//   >10<20          a range (exclusive)
//   0x1f            hexadecimal even in decimal mode
//
// Text allows ? for one unknown character.
class BytePattern {
    Q_DECLARE_TR_FUNCTIONS(BytePattern)
public:
    enum class Kind { Hex, Decimal, Text };

    bool parse(const QString &text, Kind kind, bool matchCase = false);
    QString errorString() const { return m_error; }
    int size() const { return int(m_places.size()); }

    bool matches(const QByteArray &rom, int offset) const;
    // First match after / last match before `from` (exclusive); -1 if none.
    int next(const QByteArray &rom, int from) const;
    int previous(const QByteArray &rom, int from) const;
    // At most `limit` offsets; `total` counts all of them.
    QVector<int> findAll(const QByteArray &rom, int limit, int *total = nullptr) const;

private:
    using Place = std::bitset<256>;
    bool fail(const QString &message);
    QVector<Place> m_places;
    QString m_error;
};
