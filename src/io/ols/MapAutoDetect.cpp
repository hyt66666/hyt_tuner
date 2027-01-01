/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapAutoDetect.h"
#include "../../ecu/Simk4x.h"
#include "../../ecu/Simk4xMaps.h"
#include "../../project.h"

#include <QSet>
#include <QRegularExpression>
#include <QVarLengthArray>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <future>
#include <map>

namespace ols {

namespace {

// Everything is weighed in bits: how unlikely is it that arbitrary bytes look
// like this?  A candidate has to beat the number of places we look at.

struct Reader {
    const uint8_t *p;
    int  size;
    bool be;
    int u16(int o) const { return be ? (p[o] << 8) | p[o + 1] : p[o] | (p[o + 1] << 8); }
    double cell(int o, int bytes, bool sgn) const
    {
        if (bytes == 1) return sgn ? double(int8_t(p[o])) : double(p[o]);
        if (bytes == 2) return sgn ? double(int16_t(u16(o))) : double(u16(o));
        const quint32 hi = quint32(u16(be ? o : o + 2)), lo = quint32(u16(be ? o + 2 : o));
        const quint32 raw = (hi << 16) | lo;
        return sgn ? double(qint32(raw)) : double(raw);
    }
};

enum class Format { Words, WordsWithId, Bytes, NoSize };

struct Hit {
    Format format = Format::Words;
    int  begin = 0, end = 0;          // whole record
    int  cells = 0, nx = 0, ny = 1, cellBytes = 2;
    bool cellSigned = false;
    int  xOff = 0, yOff = 0, xBytes = 2, yBytes = 2;
    bool xSigned = false, ySigned = false;
    double bits = 0;
    double colMajorBits = 0;          // > 0: cells run along y first
    bool flat = false;                // all cells equal
};

// Strictly rising?  Tries unsigned first, then signed.
bool isAxis(const Reader &r, int off, int n, int bytes, bool *sgn)
{
    if (off < 0 || qint64(off) + qint64(n) * bytes > r.size) return false;
    for (const bool s : {false, true}) {
        double prev = r.cell(off, bytes, s);
        int i = 1;
        for (; i < n; ++i) {
            const double v = r.cell(off + i * bytes, bytes, s);
            if (v <= prev) break;
            prev = v;
        }
        if (i == n) { *sgn = s; return true; }
    }
    return false;
}

// log2(n!) = odds against n arbitrary values being in order, discounted
// because ROMs are full of rising tables that are not axes.
double axisBits(int n)
{
    double b = 0;
    for (int i = 2; i <= qMin(n, 20); ++i) b += std::log2(double(i));
    return 0.6 * b;
}

struct Smoothness { double bits = 0, perCell = 0, colMajorBits = 0; bool sgn = false, flat = false; };

double roughness(const double *v, int inner, int outer)
{
    double din = 0, dout = 0;
    for (int o = 0; o < outer; ++o)
        for (int i = 1; i < inner; ++i)
            din += std::fabs(v[o * inner + i] - v[o * inner + i - 1]);
    for (int o = 1; o < outer; ++o)
        for (int i = 0; i < inner; ++i)
            dout += std::fabs(v[o * inner + i] - v[(o - 1) * inner + i]);
    din /= qMax(1, (inner - 1) * outer);
    if (outer < 2) return din;
    return 0.5 * (din + dout / ((outer - 1) * inner));
}

// How much closer are neighbouring cells than cells picked at random?
bool smoothness(const Reader &r, int off, int nx, int ny, int bytes, Smoothness *out)
{
    const int n = nx * ny;
    if (off < 0 || qint64(off) + qint64(n) * bytes > r.size) return false;

    // Called very often.  Not thread_local: MinGW frees those too late when a
    // thread ends, and the scan hangs.
    QVarLengthArray<double, 512> asUnsigned(n), asSigned(n);
    double *v = asUnsigned.data(), *s = asSigned.data();
    double minU = 1e300, maxU = -1e300, minS = 1e300, maxS = -1e300;
    for (int i = 0; i < n; ++i) {
        v[i] = r.cell(off + i * bytes, bytes, false);
        s[i] = r.cell(off + i * bytes, bytes, true);
        minU = qMin(minU, v[i]); maxU = qMax(maxU, v[i]);
        minS = qMin(minS, s[i]); maxS = qMax(maxS, s[i]);
    }
    out->sgn = maxS - minS < maxU - minU;     // values around zero
    if (out->sgn) std::swap(v, s);
    out->bits = out->perCell = out->colMajorBits = 0;
    out->flat = maxU == minU;
    if (out->flat) return true;

    double mean = 0, spread = 0;
    for (int i = 0; i < n; ++i) mean += v[i] / n;
    for (int i = 0; i < n; ++i) spread += std::fabs(v[i] - mean) / n;
    const double random = spread * 4.0 / 3.0;
    auto perCell = [&](double rough) { return -std::log2(qBound(0.12, rough / random, 4.0)); };
    const double byRow = perCell(roughness(v, nx, ny));
    const double byCol = ny > 1 ? perCell(roughness(v, ny, nx)) : byRow;
    out->perCell = qMax(byRow, byCol);
    out->bits = qBound(-40.0, n * out->perCell, 60.0);
    out->colMajorBits = nx == ny ? 0 : n * (byCol - byRow);
    return true;
}

// Counters (…6,7,8,9…) contain "a count followed by a rising axis" at every
// position.  There the axis runs on into what is stored before or after it.
bool isCounter(const Reader &r, const Hit &h)
{
    const auto evenSteps = [&](int from, int count) {
        const int first = h.xOff + from * h.xBytes;
        if (first < 0 || first + (count + 1) * h.xBytes > r.size) return false;
        const auto x = [&](int i) { return r.cell(first + i * h.xBytes, h.xBytes, h.xSigned); };
        for (int i = 1; i < count; ++i)
            if (x(i + 1) - x(i) != x(1) - x(0)) return false;
        return true;
    };
    return evenSteps(h.nx - 4, 5) || (h.format != Format::NoSize && evenSteps(-2, 5));
}

// Tries the cell widths behind a pair of axes and appends what is plausible.
void addWithCells(const Reader &r, Hit h, double headBits, double keepAbove, QVector<Hit> &out)
{
    constexpr int widths[] = {1, 2, 4};
    if (isCounter(r, h)) return;
    Smoothness sm[3];
    bool ok[3];
    double best = 0;
    for (int i = 0; i < 3; ++i) {
        ok[i] = smoothness(r, h.cells, h.nx, h.ny, widths[i], &sm[i]);
        if (ok[i]) best = qMax(best, sm[i].perCell);
    }
    // Read at half its width a real map zigzags; read at double its width it
    // still looks smooth.  So the narrowest smooth reading is the right one.
    int width = -1;
    for (int i = 0; i < 3 && width < 0; ++i)
        if (ok[i] && best > 0.3 && sm[i].perCell >= 0.35 * best) width = i;
    // 32-bit cells are rare; only when the 16-bit reading makes no sense at all.
    if (width < 0 || (width == 2 && ok[1] && sm[1].perCell > 0)) width = 1;
    for (int i = 0; i < 3; ++i) {
        if (!ok[i]) continue;
        // All 16-bit cells equal: a blank map.  Read as 32 bits it would run on
        // into the next record and hide that one.
        if (widths[i] == 4 && ok[1] && sm[1].flat) continue;
        h.cellBytes  = widths[i];
        h.cellSigned = sm[i].sgn;
        h.flat       = sm[i].flat;
        h.end        = h.cells + h.nx * h.ny * widths[i];
        h.colMajorBits = sm[i].colMajorBits;
        h.bits = headBits + sm[i].bits - (i == width ? 0 : 15);
        if (h.bits >= keepAbove) out.append(h);
    }
}

QVector<Hit> scanWordRecords(const Reader &r, double keepAbove)
{
    constexpr int kMax = 64;
    constexpr double kCount = 10;     // log2(65536 / kMax)
    QVector<Hit> out;
    for (int o = 0; o + 8 <= r.size; o += 2) {
        const int nx = r.u16(o);
        if (nx < 3 || nx > kMax) continue;
        Hit h;
        h.begin = o;
        h.nx = nx;

        // [nx][ny][x…][y…][cells]
        const int ny = r.u16(o + 2);
        bool twoAxes = false;
        if (ny >= 3 && ny <= kMax && nx + ny >= 8) {
            h.ny = ny;
            h.xOff = o + 4;
            h.yOff = h.xOff + 2 * nx;
            h.cells = h.yOff + 2 * ny;
            twoAxes = isAxis(r, h.xOff, nx, 2, &h.xSigned) && isAxis(r, h.yOff, ny, 2, &h.ySigned);
            if (twoAxes)
                addWithCells(r, h, 2 * kCount + axisBits(nx) + axisBits(ny), keepAbove, out);
        }
        // Not a curve whose first x value happens to be ny.
        if (twoAxes) continue;

        h.xOff = o + 2;
        if (!isAxis(r, h.xOff, nx, 2, &h.xSigned)) continue;
        const int next = h.xOff + 2 * nx;

        // [id][nx][x…][id][ny][y…][cells]
        if (o >= 2 && next + 4 <= r.size) {
            const int ny2 = r.u16(next + 2);
            if (ny2 >= 3 && ny2 <= kMax && nx + ny2 >= 8) {
                Hit k = h;
                k.format = Format::WordsWithId;
                k.begin = o - 2;
                k.ny = ny2;
                k.yOff = next + 4;
                k.cells = k.yOff + 2 * ny2;
                if (isAxis(r, k.yOff, ny2, 2, &k.ySigned))
                    addWithCells(r, k, 2 * kCount + axisBits(nx) + axisBits(ny2), keepAbove, out);
            }
        }

        // [nx][x…][cells]
        if (nx >= 4) {
            h.ny = 1;
            h.yOff = 0;
            h.cells = next;
            addWithCells(r, h, kCount + axisBits(nx), keepAbove, out);
        }
    }
    return out;
}

QVector<Hit> scanByteRecords(const Reader &r, double keepAbove)
{
    constexpr int kMax = 32;
    constexpr double kCount = 3;      // log2(256 / kMax)
    QVector<Hit> out;
    for (int o = 0; o + 8 <= r.size; ++o) {
        const int nx = r.p[o], ny = r.p[o + 1];
        if (nx < 4 || nx > kMax) continue;
        Hit h;
        h.format = Format::Bytes;
        h.begin = o;
        h.nx = nx;
        for (const int xb : {1, 2}) {
            h.xBytes = xb;
            // [nx][ny][x…][y…][cells]
            if (ny >= 4 && ny <= kMax && isAxis(r, o + 2, nx, xb, &h.xSigned)) {
                h.ny = ny;
                h.xOff = o + 2;
                h.yOff = h.xOff + nx * xb;
                for (const int yb : {1, 2}) {
                    h.yBytes = yb;
                    if (!isAxis(r, h.yOff, ny, yb, &h.ySigned)) continue;
                    h.cells = h.yOff + ny * yb;
                    addWithCells(r, h, 2 * kCount + axisBits(nx) + axisBits(ny), keepAbove, out);
                }
            }
            // [nx][x…][cells]
            // The low byte of a 16-bit count is left to scanWordRecords().
            if (xb == 2 && (o & 1) && r.u16(o - 1) == nx) continue;
            if (isAxis(r, o + 1, nx, xb, &h.xSigned)) {
                h.ny = 1;
                h.xOff = o + 1;
                h.yOff = 0;
                h.cells = h.xOff + nx * xb;
                addWithCells(r, h, kCount + axisBits(nx), keepAbove, out);
            }
        }
    }
    return out;
}

// Fallback: two rising runs next to each other with something smooth behind or
// in front of them.  The size is whatever makes the cells smoothest.
QVector<Hit> scanWithoutSize(const Reader &r, double keepAbove)
{
    constexpr int kMin = 5, kMax = 32;
    QVector<Hit> out;
    for (const int b : {2, 1}) {
        const int last = r.size / b;
        auto at = [&](int i) { return r.cell(i * b, b, false); };
        auto runEnd = [&](int i) {
            int e = i + 1;
            while (e < last && at(e) > at(e - 1)) ++e;
            return e;
        };
        for (int s = 0; s + 2 * kMin < last;) {
            const int e = runEnd(s), n1 = e - s;
            if (n1 < kMin) { s = e; continue; }
            const int n2 = e < last ? runEnd(e) - e : 0;
            // 0,1,2,3… is an index table, not an axis.  Steps of 256 are the
            // same table seen in the wrong byte order.
            const auto isIndex = [&](int from, int n) {
                int even = 0;
                for (int i = from + 1; i < from + n; ++i) {
                    const double step = at(i) - at(i - 1);
                    even += step == 1 || step == 256;
                }
                return 2 * even >= n;
            };
            if (isIndex(s, n1) || (n2 >= kMin && isIndex(e, n2))) { s = e; continue; }
            QVector<Hit> local;
            Hit h;
            h.format = Format::NoSize;
            h.xBytes = h.yBytes = b;
            for (int nx = kMin; nx <= qMin(n1, kMax); ++nx) {
                h.nx = nx;
                h.xOff = (e - nx) * b;
                for (int ny = kMin; ny <= qMin(n2, kMax); ++ny) {
                    h.ny = ny;
                    h.yOff = e * b;
                    const double head = axisBits(nx) + axisBits(ny) - 10;
                    h.begin = h.xOff;
                    h.cells = h.yOff + ny * b;
                    addWithCells(r, h, head, keepAbove, local);
                    for (const int cb : {2, 1}) {         // cells in front of the axes
                        Hit k = h;
                        k.cells = k.begin = h.xOff - nx * ny * cb;
                        Smoothness sm;
                        if (k.cells < 0 || !smoothness(r, k.cells, nx, ny, cb, &sm) || sm.flat) continue;
                        k.cellBytes = cb;
                        k.cellSigned = sm.sgn;
                        k.colMajorBits = sm.colMajorBits;
                        k.end = h.yOff + ny * b;
                        k.bits = head + sm.bits - 4;
                        if (k.bits >= keepAbove && !isCounter(r, k)) local.append(k);
                    }
                }
                if (nx >= 8) {
                    h.ny = 1;
                    h.yOff = 0;
                    h.begin = h.xOff;
                    h.cells = e * b;
                    addWithCells(r, h, axisBits(nx) - 5, keepAbove, local);
                }
            }
            // Flat cells prove nothing when the size is a guess as well.
            local.removeIf([](const Hit &k) { return k.flat; });
            if (!local.isEmpty())
                out.append(*std::max_element(local.cbegin(), local.cend(),
                                             [](const Hit &a, const Hit &c) { return a.bits < c.bits; }));
            s = e;
        }
    }
    return out;
}

// Records do not overlap: the most convincing one wins.  Records that touch a
// convincing one get a bonus, because maps are stored back to back.
QVector<Hit> selectHits(QVector<Hit> hits, double needed)
{
    constexpr double kTouching = 8;
    QSet<int> begins, ends;
    for (const Hit &h : std::as_const(hits))
        if (h.bits >= needed + 10) { begins.insert(h.begin); ends.insert(h.end); }
    for (Hit &h : hits)
        for (int gap = 0; gap <= 2; ++gap)
            if (ends.contains(h.begin - gap) || begins.contains(h.end + gap)) {
                h.bits += kTouching;
                break;
            }
    std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) {
        return a.bits != b.bits ? a.bits > b.bits : a.begin < b.begin;
    });
    std::map<int, int> taken;         // begin → end
    QVector<Hit> kept;
    for (const Hit &h : std::as_const(hits)) {
        if (h.bits < needed) break;
        auto it = taken.lower_bound(h.end);
        if (it != taken.begin() && std::prev(it)->second > h.begin) continue;
        taken.emplace(h.begin, h.end);
        kept.append(h);
    }
    return kept;
}

int count2D(const QVector<Hit> &hits, bool bytesFormat)
{
    return int(std::count_if(hits.begin(), hits.end(), [&](const Hit &h) {
        return h.ny > 1 && (h.format == Format::Bytes) == bytesFormat;
    }));
}

double evidence2D(const QVector<Hit> &hits)
{
    double sum = 0;
    for (const Hit &h : hits)
        if (h.ny > 1) sum += h.bits;
    return sum;
}

QVector<Hit> scanRecords(const Reader &r, double needed)
{
    const QVector<Hit> words = scanWordRecords(r, needed - 8), bytes = scanByteRecords(r, needed - 8);
    QVector<Hit> all = selectHits(words + bytes, needed);
    // One ROM uses one format.  A handful in the other one is coincidence.
    const int w = count2D(all, false), b = count2D(all, true);
    if (b * 10 < w) return selectHits(words, needed);
    if (w * 10 < b) return selectHits(bytes, needed);
    return all;
}

QString autoName(bool map, int address)
{
    return QStringLiteral("%1_%2").arg(map ? QLatin1String("KFR") : QLatin1String("KFC"))
                                  .arg(address, 6, 16, QLatin1Char('0')).toUpper();
}

} // namespace

QVector<MapCandidate> MapAutoDetect::scanSimk4x(const QByteArray &rom, quint32 baseAddress, const MapAutoDetectOptions &opts)
{
    const QVector<Simk4xMaps::Map> maps = Simk4xMaps::find(rom);
    const Simk4xMaps::Units units(rom, maps, opts.defined);
    // A map with the axes of a known one is often its variant.
    QMultiHash<QPair<int, int>, const MapInfo *> byAxes;
    for (const MapInfo &m : opts.defined)
        if (m.xAxis.hasPtsAddress && m.yAxis.hasPtsAddress && !isAutoName(m.name))
            byAxes.insert({int(m.xAxis.ptsAddress), int(m.yAxis.ptsAddress)}, &m);

    QVector<MapCandidate> result;
    for (const Simk4xMaps::Map &m : maps) {
        MapCandidate c;
        const bool curve = m.rows.count == 0;
        c.name       = autoName(!curve, m.address);
        c.romAddress = baseAddress + quint32(m.address);
        c.width      = quint32(m.columns.count);
        c.height     = quint32(qMax(1, m.rows.count));
        c.cellBytes  = quint8(m.bytes);
        c.sizeInRom  = c.fromCode = true;
        c.score      = 100;
        QStringList about;
        const auto axis = [&](MapCandidate::Axis &out, const Simk4xMaps::Axis &a, QLatin1Char letter) {
            out.romAddress = baseAddress + quint32(a.address);
            out.bytes = quint8(a.bytes);
            const Simk4xMaps::Unit u = units.of(a);
            if (!u.isKnown()) return;
            out.name = u.name.isEmpty() ? u.scaling.unit : u.name;
            out.scaling = u.scaling;
            out.hasScaling = true;
            about << (u.sure ? tr("%1: %2") : tr("%1: %2 (presumably)")).arg(QString(letter), out.name);
        };
        axis(c.xAxis, m.columns, QLatin1Char('X'));
        if (!curve) axis(c.yAxis, m.rows, QLatin1Char('Y'));
        for (const MapInfo *like : byAxes.values({m.columns.address, m.rows.address}))
            if (!curve && int(like->cellDataStart()) != m.address && like->dimensions.x == m.columns.count
                && like->dimensions.y == m.rows.count) {
                about << tr("same axes as “%1”").arg(like->name);
                break;
            }
        about << tr("%1, %2, read from the program code")
                     .arg(curve ? tr("%1-point curve").arg(c.width) : tr("%1×%2 map").arg(c.width).arg(c.height),
                          tr("%1-bit cells").arg(m.bytes * 8));
        c.reason = about.join(QStringLiteral(", "));
        result.append(c);
    }
    return result;
}

QVector<MapCandidate> MapAutoDetect::scan(const QByteArray &rom,
                                           quint32 baseAddress,
                                           const MapAutoDetectOptions &opts)
{
    QVector<MapCandidate> result;
    if (rom.size() < 64) return result;
    if (Simk4x::identify(rom).ok) {                  // anything but the code would mislead there
        result = scanSimk4x(rom, baseAddress, opts);
        if (opts.topN > 0 && result.size() > opts.topN) result.resize(opts.topN);
        return result;
    }
    const auto *p = reinterpret_cast<const uint8_t *>(rom.constData());
    const Reader le{p, int(rom.size()), false}, be{p, int(rom.size()), true};
    const double needed = std::log2(double(rom.size())) + 6;

    // Byte order and storage format are decided by the maps themselves: the
    // right combination explains far more of the ROM than any other.  The ECU
    // name is not reliable enough, and a wrong byte order finds nothing.
    const auto scanLoose = [needed](const Reader &r) {
        return selectHits(scanWithoutSize(r, needed), needed);
    };
    auto recBeJob   = std::async(std::launch::async, scanRecords, std::cref(be), needed);
    auto looseLeJob = std::async(std::launch::async, scanLoose, std::cref(le));
    auto looseBeJob = std::async(std::launch::async, scanLoose, std::cref(be));
    const QVector<Hit> recLe = scanRecords(le, needed), recBe = recBeJob.get();
    const QVector<Hit> looseLe = looseLeJob.get(), looseBe = looseBeJob.get();
    bool bigEndian = evidence2D(recBe) > evidence2D(recLe);
    QVector<Hit> hits = bigEndian ? recBe : recLe;
    const double loose = qMax(evidence2D(looseLe), evidence2D(looseBe));
    if (evidence2D(hits) < 0.5 * loose) {
        bigEndian = evidence2D(looseBe) > evidence2D(looseLe);
        hits = bigEndian ? looseBe : looseLe;
    }

    // Square maps look the same both ways round; they follow the majority.
    int colVotes = 0, rowVotes = 0;
    for (const Hit &h : std::as_const(hits)) {
        if (h.colMajorBits > 6) ++colVotes;
        if (h.colMajorBits < -6) ++rowVotes;
    }
    const bool records = !hits.isEmpty() && hits.first().format != Format::NoSize;
    const bool usualColMajor = colVotes == rowVotes ? records : colVotes > rowVotes;

    for (const Hit &h : std::as_const(hits)) {
        MapCandidate c;
        c.romAddress  = baseAddress + quint32(h.cells);
        c.width       = quint32(h.nx);
        c.height      = quint32(h.ny);
        c.cellBytes   = quint8(h.cellBytes);
        c.cellSigned  = h.cellSigned;
        c.bigEndian   = bigEndian;
        c.columnMajor = h.ny > 1 && (std::fabs(h.colMajorBits) > 6 ? h.colMajorBits > 0
                                                                   : usualColMajor);
        c.sizeInRom   = h.format != Format::NoSize;
        c.xAxis       = {baseAddress + quint32(h.xOff), quint8(h.xBytes), h.xSigned};
        if (h.ny > 1)
            c.yAxis   = {baseAddress + quint32(h.yOff), quint8(h.yBytes), h.ySigned};
        c.score       = (c.sizeInRom ? 100 : 70) - 50 * std::exp((needed - h.bits) / 30);
        c.name        = autoName(h.ny > 1, h.cells);
        const QString shape = h.ny > 1 ? tr("%1×%2 map").arg(h.nx).arg(h.ny)
                                       : tr("%1-point curve").arg(h.nx);
        const QString type = tr("%1-bit cells").arg(h.cellBytes * 8);
        c.reason = !c.sizeInRom ? tr("%1, %2, size guessed").arg(shape, type)
                 : h.flat ? tr("%1, %2, size stated in the ROM, all cells equal").arg(shape, type)
                          : tr("%1, %2, size stated in the ROM").arg(shape, type);
        result.append(c);
    }

    std::stable_sort(result.begin(), result.end(),
                     [](const MapCandidate &a, const MapCandidate &b) { return a.score > b.score; });
    if (opts.topN > 0 && result.size() > opts.topN)
        result.resize(opts.topN);
    return result;
}

QVector<MapCandidate> MapAutoDetect::scanProject(const Project &project,
                                                  const MapAutoDetectOptions &opts)
{
    MapAutoDetectOptions all = opts;
    all.defined += project.maps;
    return scan(project.currentData, project.baseAddress, all);
}

bool MapAutoDetect::isAutoName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^KF[RC]_[0-9A-F]{6,8}$"));
    return re.match(name).hasMatch();
}

MapInfo MapAutoDetect::toMapInfo(const MapCandidate &c, quint32 baseAddress)
{
    auto offset = [&](quint32 a) { return a >= baseAddress ? a - baseAddress : a; };
    auto dataType = [&](int bytes) -> uint32_t {
        return bytes == 1 ? 1 : (bytes == 2 ? 2 : 4) + (c.bigEndian ? 0 : 1);
    };
    auto axis = [&](const MapCandidate::Axis &a, quint32 count) {
        AxisInfo ax;
        ax.hasPtsAddress = true;
        ax.ptsAddress    = offset(a.romAddress);
        ax.ptsCount      = int(count);
        ax.ptsDataSize   = a.bytes;
        ax.ptsSigned     = a.isSigned;
        ax.ptsDataType   = dataType(a.bytes);
        ax.ptsBigEndian  = c.bigEndian && a.bytes > 1;
        ax.inputName     = a.name;
        ax.scaling       = a.scaling;
        ax.hasScaling    = a.hasScaling;
        return ax;
    };
    MapInfo m;
    m.name           = c.name;
    m.description    = tr("Auto-detected: %1").arg(c.reason);
    m.type           = c.height <= 1 ? QStringLiteral("CURVE") : QStringLiteral("MAP");
    m.rawAddress     = c.romAddress;
    m.address        = offset(c.romAddress);
    m.dimensions     = {int(c.width), int(c.height)};
    m.dataSize       = c.cellBytes;
    m.dataSigned     = c.cellSigned;
    m.length         = m.dimensions.x * m.dimensions.y * m.dataSize;
    m.cellDataType   = dataType(c.cellBytes);
    m.cellBigEndian  = c.bigEndian && c.cellBytes > 1;
    m.columnMajor    = c.columnMajor;
    m.xAxis          = axis(c.xAxis, c.width);
    if (c.height > 1) m.yAxis = axis(c.yAxis, c.height);
    m.linkConfidence = 100;
    return m;
}

} // namespace ols
