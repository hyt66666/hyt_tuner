/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Builds ROMs with known maps in the record formats ECUs use, surrounded by
// the kind of data that fools a naive scanner, and counts what is found.
#include "testutil.h"
#include "io/ols/MapAutoDetect.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QRandomGenerator>

namespace {

enum Layout { Words, WordsWithId, Bytes, NoSize };

struct Spec { Layout layout; bool be, colMajor; int kb; };
struct Truth { int nx, ny, cellBytes; bool colMajor; QVector<double> x, y, cells; };

struct Builder {
    QByteArray rom;
    bool be;
    QRandomGenerator rnd;
    QHash<uint32_t, Truth> truth;

    int range(int lo, int hi) { return rnd.bounded(lo, hi + 1); }
    void word(int v) { const char hi = char(v >> 8), lo = char(v); rom += be ? hi : lo; rom += be ? lo : hi; }
    void value(double v, int bytes) { if (bytes == 1) rom += char(int(v)); else word(int(v)); }
    void align() { if (rom.size() & 1) rom += '\0'; }

    void filler()
    {
        align();
        switch (range(0, 7)) {
        case 0: for (int i = range(50, 600); i; --i) rom += char(range(0, 255)); break;     // code
        case 1: rom += QByteArray(range(16, 400), char(0xff)); break;
        case 2: rom += QByteArray(range(16, 400), '\0'); break;
        case 3: for (int i = 0, n = range(8, 90); i < n; ++i) word(i); break;               // counter
        case 4: for (int i = 0, a = 0x4000; i < 60; ++i, a += range(4, 60) * 2) { word(0x80); word(a); } break;
        case 5: for (int i = range(20, 200); i; --i) word(range(0, 40)); break;             // small numbers
        case 6: rom += "Copyright 0261S04567 1037393302 P_719 "; break;
        case 7: for (int i = range(10, 100); i; --i) rom += char(range(0, 20)); break;
        }
        align();
    }

    QVector<double> axis(int n, int lo, int hi)
    {
        QVector<double> a;
        const double step = double(hi - lo) / n;
        double v = lo;
        for (int i = 0; i < n; ++i) { a << std::floor(v); v += qMax(1.0, step * (0.5 + rnd.generateDouble())); }
        return a;
    }

    void map(const Spec &s)
    {
        static const int sizes[] = {6, 8, 8, 10, 12, 14, 16, 16, 20};
        const bool byteFormat = s.layout == Bytes;
        const int nx = sizes[range(0, 8)], ny = range(0, 3) ? sizes[range(0, 8)] : 1;
        const int axisBytes = byteFormat && range(0, 1) ? 1 : 2;
        const int cellBytes = byteFormat && range(0, 1) ? 1 : 2;
        const bool belowZero = axisBytes == 2 && range(0, 5) == 0;
        Truth t{nx, ny, cellBytes, s.colMajor, {}, {}, {}};
        t.x = axisBytes == 1 ? axis(nx, 10, 160) : axis(nx, belowZero ? -4000 : range(300, 900), range(4000, 7000));
        if (ny > 1) t.y = axisBytes == 1 ? axis(ny, 5, 170) : axis(ny, range(0, 250), range(2500, 24000));

        const double top = cellBytes == 1 ? 200 : range(800, 30000);
        const double a = rnd.generateDouble(), b = rnd.generateDouble(), limit = 0.7 + rnd.generateDouble();
        t.cells.resize(nx * ny);
        for (int r = 0; r < ny; ++r)
            for (int c = 0; c < nx; ++c) {
                const double v = 0.1 + 0.4 * a * c / nx + 0.4 * b * r / ny + 0.08 * std::sin(c / 2.5 + r / 3.0);
                t.cells[s.colMajor ? c * ny + r : r * nx + c] =
                    std::floor(top * qMin(limit * 0.6, v) + rnd.generateDouble() * top * 0.01);
            }

        align();
        if (s.layout == WordsWithId) word(0xEC00 + range(0, 255));
        if (byteFormat) {
            if (ny > 1) { rom += char(nx); rom += char(ny); } else { if (axisBytes == 2) rom += '\0'; rom += char(nx); }
        } else if (s.layout != NoSize) {
            word(nx);
            if (ny > 1 && s.layout == Words) word(ny);
        }
        for (double v : std::as_const(t.x)) value(v, axisBytes);
        if (ny > 1 && s.layout == WordsWithId) { word(0xC000 + range(0, 255)); word(ny); }
        for (double v : std::as_const(t.y)) value(v, axisBytes);
        truth.insert(uint32_t(rom.size()), t);
        for (double v : std::as_const(t.cells)) value(v, cellBytes);
    }
};

struct Result { double found = 0, precise = 0, axesOk = 0; bool be = false; };

Result run(const char *what, const Spec &s, quint32 seed)
{
    Builder b{{}, s.be, QRandomGenerator(seed), {}};
    while (b.rom.size() < s.kb * 1024) {
        for (int i = b.range(1, 5); i; --i) b.filler();
        for (int i = b.range(1, 8); i; --i) b.map(s);          // back to back
    }
    b.filler();

    constexpr quint32 kBase = 0x80000000;
    QElapsedTimer clock;
    clock.start();
    const auto found = ols::MapAutoDetect::scan(b.rom, kBase);
    const qint64 ms = clock.elapsed();

    int hits = 0, axesOk = 0, orientation = 0, oriented = 0;
    for (const auto &c : found) {
        const MapInfo m = ols::MapAutoDetect::toMapInfo(c, kBase);
        const auto it = b.truth.constFind(m.address);
        if (it == b.truth.cend() || it->nx != m.dimensions.x || it->ny != m.dimensions.y
            || it->cellBytes != m.dataSize) continue;
        ++hits;
        // Read through the same code as the map window, with the wrong project byte order.
        const ByteOrder wrong = s.be ? ByteOrder::LittleEndian : ByteOrder::BigEndian;
        const bool xOk = mapgrid::axisValues(b.rom, m.xAxis, it->nx, wrong) == it->x;
        const bool yOk = it->ny == 1 || mapgrid::axisValues(b.rom, m.yAxis, it->ny, wrong) == it->y;
        const mapgrid::Grid g = mapgrid::load(b.rom, m, wrong);
        const bool cellOk = g.isValid() && g.at(0, 1) == it->cells[m.columnMajor ? m.dimensions.y : 1];
        if (xOk && yOk && cellOk) ++axesOk;
        if (it->ny > 1) { ++oriented; orientation += m.columnMajor == it->colMajor; }
    }
    Result r{double(hits) / b.truth.size(), found.isEmpty() ? 0 : double(hits) / found.size(),
             hits ? double(axesOk) / hits : 0, !found.isEmpty() && found.first().bigEndian};
    qInfo().noquote() << QStringLiteral("%1: %2 maps, %3 reported, %4 exactly right, axes right %5, "
                                        "direction right %6/%7, %8 KB in %9 ms")
        .arg(QLatin1String(what), -28).arg(b.truth.size()).arg(found.size()).arg(hits).arg(axesOk)
        .arg(orientation).arg(oriented).arg(b.rom.size() / 1024).arg(ms);
    CHECK(oriented == 0 || orientation >= 0.95 * oriented, what << "storage direction");
    return r;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    struct { const char *name; Spec spec; } full[] = {
        {"16-bit records, big",       {Words, true, true, 512}},
        {"16-bit records, little",    {Words, false, true, 2048}},
        {"16-bit records, by row",    {Words, true, false, 512}},
        {"records with id, little",   {WordsWithId, false, true, 256}},
        {"8-bit records, little",     {Bytes, false, true, 512}},
    };
    quint32 seed = 1;
    for (const auto &c : full) {
        const Result r = run(c.name, c.spec, seed++);
        CHECK(r.be == c.spec.be, c.name << "byte order");
        CHECK(r.found > 0.93, c.name << "found" << r.found);
        CHECK(r.precise > 0.93, c.name << "correct" << r.precise);
        CHECK(r.axesOk == 1.0, c.name << "axes" << r.axesOk);
    }

    // No size in the ROM: much harder, so only a modest bar.
    for (const bool be : {false, true}) {
        const Result r = run(be ? "no size stored, big" : "no size stored, little",
                             {NoSize, be, false, 256}, seed++);
        CHECK(r.be == be, "byte order without records");
        CHECK(r.found > 0.3, "found without records" << r.found);
    }

    // A blank map must not swallow the record stored right behind it.
    {
        Builder b{{}, true, QRandomGenerator(7), {}};
        for (int i = 0; i < 12; ++i) {
            b.map({Words, true, true, 0});
            b.align();
            b.word(10); b.word(20);
            for (int k = 0; k < 10; ++k) b.word(k * 1280);
            for (int k = 0; k < 20; ++k) b.word(1200 + k * 1300);
            b.rom += QByteArray(2 * 10 * 20, '\0');
        }
        int wide = 0, known = 0;
        for (const auto &m : ols::MapAutoDetect::scan(b.rom, 0)) {
            wide += m.cellBytes == 4;
            known += b.truth.contains(m.romAddress);
        }
        CHECK(wide == 0, "blank maps read as 32 bits" << wide);
        CHECK(known >= 11, "maps behind blank ones" << known << "of" << b.truth.size());
    }

    // The low byte of a 16-bit count is no record of its own.
    {
        Builder b{{}, true, QRandomGenerator(8), {}};
        for (int i = 0; i < 40; ++i) b.map({Bytes, true, true, 0});
        b.align();
        const int begin = b.rom.size();
        for (int i = 0; i < 12; ++i) {
            b.word(12); b.word(8);
            for (int k = 0; k < 12; ++k) b.word(6000 + k * 1700 + k * k * 17);
            for (int k = 0; k < 8; ++k) b.word(13107 + k * 430 + k * k * 5);
            b.rom += QByteArray(2 * 12 * 8, '\xff');
        }
        int curves = 0, maps = 0;
        for (const auto &m : ols::MapAutoDetect::scan(b.rom, 0)) {
            if (int(m.romAddress) < begin) continue;
            curves += m.height == 1;
            maps += m.width == 12 && m.height == 8;
        }
        CHECK(curves == 0 && maps == 12, "blank maps" << maps << "of 12, read as curves" << curves);
    }

    // Nothing there: nothing may be reported.
    {
        Builder b{{}, true, QRandomGenerator(99), {}};
        while (b.rom.size() < 512 * 1024) b.filler();
        const auto found = ols::MapAutoDetect::scan(b.rom, 0);
        qInfo() << "ROM without maps:" << found.size() << "reported";
        CHECK(found.size() <= 5, "no maps, but reported" << found.size());
    }
    for (int size : {0, 10, 64, 100})
        CHECK(ols::MapAutoDetect::scan(QByteArray(size, char(0x08)), 0).isEmpty(), "tiny or blank ROM");
    // Records cut off by the end of the file must not be read past it.
    {
        Builder b{{}, true, QRandomGenerator(5), {}};
        for (int i = 0; i < 6; ++i) b.map({Words, true, true, 0});
        for (int cut = 1; cut < 400; cut += 7) ols::MapAutoDetect::scan(b.rom.chopped(cut), 0);
        const auto two = ols::MapAutoDetect::scan(b.rom, 0, {2});
        CHECK(two.size() == 2 && two[0].score >= two[1].score, "topN keeps the best");
    }
    return finish();
}
