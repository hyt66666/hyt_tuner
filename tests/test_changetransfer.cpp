/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "edit/ChangeTransfer.h"
#include <QRandomGenerator>

using Mode = ChangeTransfer::Mode;
static const auto BE = ByteOrder::BigEndian;

static QByteArray noise(int n, quint32 seed)
{
    QRandomGenerator g(seed);
    QByteArray b(n, 0);
    for (char &c : b) c = char(g.bounded(256));
    return b;
}

// Map with inline axes, filled with a smooth surface.
static MapInfo addMap(QByteArray &rom, const QString &name, uint32_t at, double base)
{
    MapInfo m = mapAt(name, at, 4, 4, 0.1);
    m.xAxis = axisAt(at, 4);
    m.yAxis = axisAt(at + 8, 4);
    m.mapDataOffset = 16;
    m.length = 16 + 32;
    putAxis(rom, m.xAxis, {1000, 2000, 3000, 4000 + base});
    putAxis(rom, m.yAxis, {10, 20, 30, 40});
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) put(rom, m, r, c, base + 10 * r + 3 * c);
    return m;
}

int main()
{
    // Version 1: maps A…E.  Version 2: same data, moved by 0x40 up to C and by
    // 0x80 from D on; the factory changed C; E has other breakpoints.
    QByteArray v1 = noise(4096, 1);
    QVector<MapInfo> maps;
    const char *names[] = {"A", "B", "C", "C2", "D", "E", "F"};
    for (int i = 0; i < 7; ++i) maps << addMap(v1, names[i], 0x100 + i * 0x100, 100 + 50 * i);
    MapInfo tiny = mapAt("tiny", 0x240, 1, 1);           // 2 bytes, occurs in many places
    put(v1, tiny, 0, 0, 0x0a0a);
    maps << tiny;

    QByteArray v2 = noise(4096, 2);
    auto copy = [&](int from, int len, int delta) { v2.replace(from + delta, len, v1.mid(from, len)); };
    copy(0x100, 0x400, 0x40);
    copy(0x500, 0x300, 0x80);
    v2.replace(0x20, 2, v1.mid(0x240, 2));               // a decoy for the 2-byte value
    auto moved = [](MapInfo m, int d) {
        m.address += d; m.xAxis.ptsAddress += d; m.yAxis.ptsAddress += d; return m; };
    const MapInfo c2 = moved(maps[2], 0x40);
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) put(v2, c2, r, c, get(v2, c2, r, c) * 1.1);
    const MapInfo e2 = moved(maps[5], 0x80);
    putAxis(v2, e2.xAxis, {1000, 1500, 3000, 4350});

    ChangeTransfer::Side src{v1, v1, maps, BE};
    auto tune = [&](int i, int r, int c, double f) {
        put(src.current, maps[i], r, c, get(v1, maps[i], r, c) * f); };
    tune(0, 1, 1, 1.2);
    tune(2, 2, 2, 1.1);
    tune(5, 0, 1, 1.5);
    put(src.current, tiny, 0, 0, 0x0b0b);
    ChangeTransfer::Side tgt{v2, v2, {}, BE};

    CHECK(ChangeTransfer::editedMaps(src).size() == 4, "four edited maps");
    auto items = ChangeTransfer::locate(src, tgt);
    CHECK(items.size() == 4, "only edited maps are offered");
    auto item = [&](const QString &n) -> ChangeTransfer::Item & {
        for (auto &i : items) if (i.source.name == n) return i;
        qFatal("missing"); };
    auto fillAll = [&](Mode m) { for (auto &i : items) ChangeTransfer::fill(i, src, tgt, m); };
    fillAll(Mode::Absolute);

    CHECK(item("A").target.address == 0x140 && item("A").recommended, "A: exact data, confirmed");
    CHECK(item("A").changed == 1, "only the tuned cell is written");
    CHECK(item("tiny").target.address == 0x280, "2-byte value placed by its neighbours, not the decoy");
    CHECK(item("tiny").recommended, "…and confirmed");
    CHECK(item("C").target.address == 0x340, "C: changed factory data found through neighbours");
    CHECK(item("C").score >= 70 && !item("C").placeNotes.isEmpty(), "…with a note");

    QByteArray out = v2;
    applyPatches(out, item("A").patches);
    CHECK(near(get(out, moved(maps[0], 0x40), 1, 1), get(src.current, maps[0], 1, 1)), "A value");
    fillAll(Mode::Percent);
    out = v2;
    applyPatches(out, item("C").patches);
    CHECK(near(get(out, c2, 2, 2), get(v2, c2, 2, 2) * 1.1, 0.06), "percent starts at the target's own value");
    CHECK(near(get(out, c2, 0, 0), get(v2, c2, 0, 0)), "untuned cells stay");
    fillAll(Mode::Difference);
    out = v2;
    applyPatches(out, item("C").patches);
    CHECK(near(get(out, c2, 2, 2) - get(v2, c2, 2, 2),
               get(src.current, maps[2], 2, 2) - get(v1, maps[2], 2, 2), 0.11), "difference");

    // E: cells identical but X breakpoints differ, so the change is interpolated.
    fillAll(Mode::Absolute);
    auto &e = item("E");
    CHECK(e.target.address == 0x680 && !e.recommended, "E: other breakpoints are never automatic");
    out = v2;
    applyPatches(out, e.patches);
    const double s0 = get(v1, maps[5], 0, 0), t1 = get(src.current, maps[5], 0, 1);
    CHECK(near(get(out, e2, 0, 1), (s0 + t1) / 2, 0.06), "E: value at 1500 rpm interpolated");
    CHECK(near(get(out, e2, 0, 2), get(v2, e2, 0, 2)), "E: 3000 rpm was not tuned");

    // Source axis was edited too: the target keeps its axis and gets the same lookup.
    {
        ChangeTransfer::Side s2{v1, v1, maps, BE};
        putAxis(s2.current, maps[0].xAxis, {1000, 2500, 3000, 4100});
        put(s2.current, maps[0], 0, 1, 200);
        auto l = ChangeTransfer::locate(s2, tgt);
        ChangeTransfer::fill(l[0], s2, tgt, Mode::Absolute);
        CHECK(!l[0].recommended && !l[0].valueNotes.isEmpty(), "edited source axis is flagged");
        out = v2;
        applyPatches(out, l[0].patches);
        CHECK(near(get(out, moved(maps[0], 0x40), 0, 1), 100 + 100 * 2.0 / 3, 0.06), "same lookup at 2000 rpm");
    }

    // Target with its own definition: match by name, other data type and byte order.
    {
        QByteArray t(512, 0);
        MapInfo own = mapAt("A", 0x40, 4, 4, 0.5);
        own.xAxis = axisAt(0, 4);
        own.yAxis = axisAt(8, 4);
        const auto LE = ByteOrder::LittleEndian;
        putAxis(t, own.xAxis, {1000, 2000, 3000, 4100}, LE);
        putAxis(t, own.yAxis, {10, 20, 30, 40}, LE);
        for (int i = 0; i < 16; ++i) put(t, own, i / 4, i % 4, 50, LE);
        ChangeTransfer::Side named{t, t, {own}, LE};
        auto l = ChangeTransfer::locate(src, named);
        ChangeTransfer::fill(l[0], src, named, Mode::Percent);
        CHECK(l[0].score == 100 && l[0].recommended, "same name in the target project");
        applyPatches(t, l[0].patches);
        CHECK(near(get(t, own, 1, 1, LE), 60), "50 + 20 % in the target's own format");
        named.current = named.stock;
        put(named.current, own, 3, 3, 77, LE);
        ChangeTransfer::fill(l[0], src, named, Mode::Percent);
        CHECK(!l[0].recommended, "already edited in the target is flagged");
    }

    // Completely unrelated ROM: nothing may be offered as safe.
    {
        ChangeTransfer::Side other{noise(4096, 9), {}, {}, BE};
        other.current = other.stock;
        auto l = ChangeTransfer::locate(src, other);
        for (auto &i : l) {
            ChangeTransfer::fill(i, src, other, Mode::Absolute);
            CHECK(!i.recommended, "unrelated ROM: " + i.source.name);
        }
        other.stock = other.current = QByteArray(100, 0);
        l = ChangeTransfer::locate(src, other);
        for (auto &i : l) {
            ChangeTransfer::fill(i, src, other, Mode::Absolute);
            CHECK(!i.recommended && i.patches.isEmpty(), "tiny ROM: " + i.source.name);
        }
    }
    return finish();
}
