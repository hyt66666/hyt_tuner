/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "BytePattern.h"

#include <QRegularExpression>

bool BytePattern::fail(const QString &message)
{
    m_places.clear();
    m_error = message;
    return false;
}

// One value, wildcards included, added to the bytes a place allows.
static bool addValue(QString v, bool hex, std::bitset<256> &place)
{
    if (v.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        hex = true;
        v = v.mid(2);
    }
    if (v.isEmpty() || v.size() > (hex ? 2 : 3)) return false;
    if (v == QString(v.size(), QLatin1Char('?'))) {
        place.set();
        return true;
    }
    // Decimal wildcards keep the number of digits: 4? is 40 to 49.
    const bool pad = hex || !v.contains(QLatin1Char('?'));
    bool any = false;
    for (int b = 0; b < 256; ++b) {
        QString s = QString::number(b, hex ? 16 : 10);
        if (pad) s = s.rightJustified(v.size(), QLatin1Char('0'));
        if (s.size() != v.size()) continue;
        bool same = true;
        for (int i = 0; i < s.size() && same; ++i)
            same = v[i] == QLatin1Char('?') || v[i].toLower() == s[i];
        if (same) {
            place.set(b);
            any = true;
        }
    }
    return any;
}

bool BytePattern::parse(const QString &text, Kind kind, bool matchCase)
{
    m_places.clear();
    m_error.clear();

    if (kind == Kind::Text) {
        const QByteArray bytes = text.toUtf8();
        for (const char ch : bytes) {
            Place place;
            const uchar c = uchar(ch);
            if (c == '?') place.set();
            else place.set(c);
            if (!matchCase && c >= 'a' && c <= 'z') place.set(c - 32);
            if (!matchCase && c >= 'A' && c <= 'Z') place.set(c + 32);
            m_places << place;
        }
        return m_places.isEmpty() ? fail(tr("Enter what to look for")) : true;
    }

    static const QRegularExpression space(QStringLiteral("[\\s,;]+"));
    static const QRegularExpression bound(QStringLiteral("([<>])([^<>]+)"));
    static const QRegularExpression pairs(QStringLiteral("^[0-9a-fA-F?]+$"));
    const bool hex = kind == Kind::Hex;
    const auto notAByte = [this](const QString &what) { return fail(tr("“%1” is not a byte").arg(what)); };

    const QStringList tokens = text.split(space, Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        // Copied from a hex dump without spaces.
        if (hex && token.size() > 2 && token.size() % 2 == 0 && pairs.match(token).hasMatch()) {
            for (int i = 0; i < token.size(); i += 2) {
                Place place;
                if (!addValue(token.mid(i, 2), true, place)) return notAByte(token.mid(i, 2));
                m_places << place;
            }
            continue;
        }
        Place place;
        if (token.startsWith(QLatin1Char('<')) || token.startsWith(QLatin1Char('>'))) {
            place.set();
            int used = 0;
            auto it = bound.globalMatch(token);
            while (it.hasNext()) {
                const auto m = it.next();
                Place limit;
                if (!addValue(m.captured(2), hex, limit) || limit.count() != 1) return notAByte(m.captured(2));
                int at = 0;
                while (!limit.test(at)) ++at;
                const bool above = m.captured(1) == QLatin1String(">");
                for (int b = 0; b < 256; ++b)
                    if (above ? b <= at : b >= at) place.reset(b);
                used += int(m.capturedLength());
            }
            if (used != token.size()) return notAByte(token);
            if (place.none()) return fail(tr("No byte can be “%1”").arg(token));
        } else {
            const QStringList choices = token.split(QLatin1Char('/'));
            for (const QString &one : choices)
                if (!addValue(one, hex, place)) return notAByte(one);
        }
        m_places << place;
    }
    return m_places.isEmpty() ? fail(tr("Enter what to look for")) : true;
}

bool BytePattern::matches(const QByteArray &rom, int offset) const
{
    if (m_places.isEmpty() || offset < 0 || offset + size() > rom.size()) return false;
    const uchar *d = reinterpret_cast<const uchar *>(rom.constData()) + offset;
    for (const Place &place : m_places)
        if (!place.test(*d++)) return false;
    return true;
}

int BytePattern::next(const QByteArray &rom, int from) const
{
    for (int i = qMax(0, from + 1); i + size() <= rom.size(); ++i)
        if (matches(rom, i)) return i;
    return -1;
}

int BytePattern::previous(const QByteArray &rom, int from) const
{
    for (int i = qMin(from - 1, int(rom.size()) - size()); i >= 0; --i)
        if (matches(rom, i)) return i;
    return -1;
}

QVector<int> BytePattern::findAll(const QByteArray &rom, int limit, int *total) const
{
    QVector<int> found;
    int count = 0;
    for (int i = next(rom, -1); i >= 0; i = next(rom, i)) {
        ++count;
        if (found.size() < limit) found << i;
    }
    if (total) *total = count;
    return found;
}
