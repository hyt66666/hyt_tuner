/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Simk4xMover.h"
#include "Simk4x.h"
#include "edit/MapGrid.h"
#include "edit/MapLocator.h"

#include <QRegularExpression>
#include <QSet>
#include <QtEndian>
#include <algorithm>

namespace {

constexpr int kWindow = 10;                  // instructions that identify a place in the code
constexpr int kRepeats = 4;                  // … or places, if it occurs more than once
constexpr int kAround = 32;                  // bytes compared on either side
constexpr int kMaxShift = 0x800;
constexpr int kUncertain = 55;                // the map editor shows a warning below 60

// C167 instructions are 2 or 4 bytes long; the last word of a long one is an
// address or a constant.
struct Instruction { quint16 head; quint16 operand; bool isLong; };

bool isLong(quint8 op)
{
    const int low = op & 15;
    return (low >= 2 && low <= 7) || low == 10;
}

QVector<Instruction> decode(const QByteArray &rom, int from)
{
    int end = int(rom.size());
    while (end > from && rom[end - 1] == char(0xFF)) --end;
    QVector<Instruction> out;
    out.reserve((end - from) / 3);
    for (int i = from; i + 4 <= end;) {
        const char *p = rom.constData() + i;
        const bool four = isLong(quint8(*p));
        out.append({qFromLittleEndian<quint16>(p), four ? qFromLittleEndian<quint16>(p + 2) : quint16(0), four});
        i += four ? 4 : 2;
    }
    return out;
}

quint64 key(const QVector<Instruction> &code, int at)
{
    quint64 h = 1469598103934665603ull;
    for (int i = 0; i < kWindow; ++i) h = (h ^ code[at + i].head) * 1099511628211ull;
    return h;
}

QHash<quint64, QVector<int>> windows(const QVector<Instruction> &code)
{
    QHash<quint64, QVector<int>> out;
    out.reserve(code.size());
    for (int i = 0; i + kWindow <= code.size(); ++i) out[key(code, i)].append(i);
    return out;
}

} // namespace

QString Simk4xMover::versionIn(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("(?<![0-9A-Fa-f])(?:ca)?(6[5-9]\\d{4})(?!\\d)"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(text).captured(1);
}

Simk4xMover::Simk4xMover(const QByteArray &source, const QByteArray &target) : m_a(source), m_b(target) {}

void Simk4xMover::compareCode(int sourceCode, int targetCode)
{
    const auto a = decode(m_a, sourceCode), b = decode(m_b, targetCode);
    const auto wa = windows(a), wb = windows(b);
    QVector<int> pair(a.size(), -1);
    // The code around a match belongs together, even where it is repetitive
    // and would prove nothing by itself.
    const auto join = [&](int i, int j) {
        for (int d = 0; i + d < a.size() && j + d < b.size() && a[i + d].head == b[j + d].head && pair[i + d] < 0; ++d)
            pair[i + d] = j + d;
        for (int d = 1; i - d >= 0 && j - d >= 0 && a[i - d].head == b[j - d].head && pair[i - d] < 0; ++d)
            pair[i - d] = j - d;
    };
    // First code that occurs once, then code that occurs a few times and
    // equally often in both versions: the order of the functions is the same.
    for (const int most : {1, kRepeats})
        for (int i = 0; i + kWindow <= a.size(); ++i) {
            if (pair[i] >= 0) continue;
            const quint64 k = key(a, i);
            const auto &mine = *wa.constFind(k);
            const auto theirs = wb.constFind(k);
            if (theirs == wb.cend() || mine.size() > most || theirs->size() != mine.size()) continue;
            join(i, theirs->at(mine.indexOf(i)));
        }
    for (int i = 0; i < a.size(); ++i) {
        const quint8 op = quint8(a[i].head);
        if (pair[i] < 0 || !a[i].isLong || op == 0xDA || op == 0xFA) continue;     // calls and jumps
        ++m_operands[a[i].operand][b[pair[i]].operand];
    }
}

double Simk4xMover::similar(int address, int bytes, int shift) const
{
    double equal = 0, all = 0;
    for (int i = address - kAround; i < address + bytes + kAround; ++i) {
        if (i < m_from || i >= m_to) continue;
        const double weight = i >= address && i < address + bytes ? 1.0 : 0.6;
        all += weight;
        const int j = i + shift;
        if (j >= m_fromB && j < m_toB && m_a[i] == m_b[j]) equal += weight;
    }
    return all > 0 ? equal / all : 0;
}

// An address operand holds the number of a page pointer (2 bits) and an
// offset (14 bits).  Which page each pointer selects shows in the data.
void Simk4xMover::findPages()
{
    QHash<int, int> score[4];
    for (auto o = m_operands.cbegin(); o != m_operands.cend(); ++o)
        for (auto t = o->cbegin(); t != o->cend(); ++t) {
            if (o.key() >> 14 != t.key() >> 14) continue;
            const int from = o.key() & 0x3FFF, shift = t.key() - o.key();
            for (int page = m_from & ~0x3FFF; page < m_to; page += 0x4000) {
                const int at = page + from;
                if (at < m_from + 0x60 || at >= m_to || !MapLocator::distinctive(m_a.mid(at - 8, 24))) continue;
                if (similar(at, 1, shift) > 0.75) ++score[o.key() >> 14][page];
            }
        }
    for (int d = 0; d < 4; ++d) {
        int best = 0, second = 0;
        for (auto s = score[d].cbegin(); s != score[d].cend(); ++s) {
            if (*s > best) { second = best; best = *s; m_page[d] = s.key(); }
            else second = qMax(second, *s);
        }
        if (best < 10 || best < 3 * second) m_page[d] = -1;
    }
    for (auto o = m_operands.cbegin(); o != m_operands.cend(); ++o) {
        const int page = m_page[o.key() >> 14];
        if (page < 0) continue;
        const int at = page + (o.key() & 0x3FFF);
        if (at < m_from || at >= m_to) continue;
        for (auto t = o->cbegin(); t != o->cend(); ++t) {
            const int toPage = m_page[t.key() >> 14];
            const int shift = toPage + (t.key() & 0x3FFF) - at;
            if (toPage >= 0 && qAbs(shift) <= kMaxShift) m_points.append({at, shift});
        }
    }
    std::sort(m_points.begin(), m_points.end(), [](const Point &x, const Point &y) {
        return x.address != y.address ? x.address < y.address : x.shift < y.shift;
    });
}

std::optional<Simk4xMover::Place> Simk4xMover::place(int address, int bytes, int count, int width)
{
    if (const auto known = m_known.constFind(address); known != m_known.cend()) return *known;
    auto &result = m_known[address];
    if (address < m_from || address + bytes > m_to) return result;

    // Axes are read through the number of points stored in front of them.
    int header = address;
    if (count > 1 && address - width >= m_from) {
        const int before = width == 1 ? quint8(m_a[address - 1]) : qFromLittleEndian<quint16>(m_a.constData() + address - 2);
        if (before == count) header = address - width;
    }
    struct Evidence { bool direct = false; QSet<int> near; double like = 0; };
    QHash<int, Evidence> evidence;
    const auto first = std::lower_bound(m_points.cbegin(), m_points.cend(), header - kAround,
                                        [](const Point &p, int a) { return p.address < a; });
    for (auto p = first; p != m_points.cend() && p->address <= address + kAround; ++p) {
        if (p->address == address || p->address == header) evidence[p->shift].direct = true;
        else evidence[p->shift].near.insert(p->address);
    }
    double bestLike = 0, secondLike = 0;
    int bestShift = 0;
    for (int s = -kMaxShift; s <= kMaxShift; ++s) {
        const double like = similar(address, bytes, s);
        if (like > bestLike) { secondLike = bestLike; bestLike = like; bestShift = s; }
        else secondLike = qMax(secondLike, like);
        if (auto e = evidence.find(s); e != evidence.end()) e->like = like;
    }
    evidence[bestShift].like = bestLike;

    const auto points = [&](int shift, const Evidence &e) {
        const int to = address + shift;
        if (to < m_fromB || to + bytes > m_toB) return -1.0;
        const bool same = m_a.mid(address, bytes) == m_b.mid(to, bytes);
        return 2.0 * e.direct + 0.7 * qMin<qsizetype>(3, e.near.size()) + 4 * e.like + same;
    };
    double top = -1, next = -1;
    int shift = 0;
    for (auto e = evidence.cbegin(); e != evidence.cend(); ++e) {
        const double p = points(e.key(), *e);
        if (p > top) { next = top; top = p; shift = e.key(); }
        else next = qMax(next, p);
    }
    if (top < 2) return result;
    const Evidence &e = evidence[shift];
    // Identical neighbourhoods prove a place even if no code mentions it.
    const bool data = shift == bestShift && bestLike >= 0.75 && secondLike < 0.6
                      && MapLocator::distinctive(m_a.mid(address - kAround, bytes + 2 * kAround));
    const int kinds = int(e.direct) + int(e.near.size() >= 2) + int(e.like >= 0.6);
    result = Place{address + shift, data || (top - next >= 1.2 && kinds >= 2)};
    return result;
}

Simk4xMover::Result Simk4xMover::move(const QByteArray &a, const QVector<MapInfo> &maps, const QByteArray &b)
{
    Result out;
    const auto ia = Simk4x::identify(a), ib = Simk4x::identify(b);
    if (!ia.ok || !ib.ok) {
        out.error = tr("One of the two files is not from a SIMK4x ECU.");
        return out;
    }
    if (a.size() != b.size() || ia.calibration != ib.calibration) {
        out.error = tr("The two ECUs are too different: %1 and %2.").arg(ia.software, ib.software);
        return out;
    }
    Simk4xMover mover(a, b);
    mover.m_from = ia.calibration;
    mover.m_fromB = ib.calibration;
    // The calibration ends where only blank bytes follow, the code is next.
    const auto end = [](const QByteArray &d, int from) {
        const int blank = int(d.indexOf(QByteArray(256, char(0xFF)), from));
        return blank < 0 ? int(d.size()) : blank;
    };
    // Some versions have a gap inside; take everything up to the next area.
    const int limit = ia.calibration == 0x8000 ? 0x10000 : ia.calibration + 0x10000;
    const auto last = [&](const QByteArray &d) {
        int e = end(d, ia.calibration);
        for (int i = limit - 1; i > e; --i)
            if (d[i] != char(0xFF)) { e = qMin(i + 1, ia.calibration == 0x8000 ? 0xDEE0 + 0x1000 : i + 1); break; }
        return e;
    };
    mover.m_to = last(a);
    mover.m_toB = last(b);
    mover.compareCode(limit, limit);
    mover.findPages();

    static const QRegularExpression oldAddress(QStringLiteral("^[0-9A-F]{4,5}\\s+(?=\\S)"));
    for (MapInfo m : maps) {
        const int at = int(m.cellDataStart()), bytes = MapLocator::cellBytes(m);
        if (!mapgrid::fits(a, m)) { out.missing << m.name; continue; }
        m.name = QString(m.name).remove(oldAddress);
        Place p{at, true};
        const bool header = at + bytes <= ia.calibration + 0x60 || (at >= limit && at + bytes <= limit + 0x90);
        if (header) {
            const QByteArray there = b.mid(at, bytes);       // same place in every version
            if (there.count(char(0xFF)) == there.size()) { out.missing << m.name; continue; }
        } else {
            const auto found = mover.place(at, bytes, m.dimensions.x * m.dimensions.y, mapgrid::cellWidth(m));
            if (!found) { out.missing << m.name; continue; }
            p = *found;
        }
        bool sure = p.sure;
        for (AxisInfo *axis : {&m.xAxis, &m.yAxis}) {
            if (!axis->hasPtsAddress) continue;
            const int count = axis == &m.xAxis ? mapgrid::columns(m) : mapgrid::rows(m);
            const int width = mapgrid::cellWidth(mapgrid::axisAsMap(*axis, 1));
            const auto to = mover.place(int(axis->ptsAddress), count * width, count, width);
            sure &= to && to->sure;
            if (to) axis->ptsAddress = uint32_t(to->address);
            else { axis->hasPtsAddress = false; axis->hasScaling = false; axis->scaling = {}; }
        }
        m.address += uint32_t(p.address - at);
        m.rawAddress = m.address;
        m.linkConfidence = sure ? 100 : kUncertain;
        const QString origin = tr("Moved from %1, 0x%2").arg(ia.software, QString::number(at, 16).toUpper());
        m.description = m.description.isEmpty() || m.description == m.name ? origin : m.description + QLatin1Char('\n') + origin;
        if (!sure) out.uncertain << m.name;
        out.maps.append(m);
    }
    return out;
}
