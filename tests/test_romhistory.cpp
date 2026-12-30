/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "history/MapChanges.h"
#include "history/RomHistory.h"
#include <QRandomGenerator>

using Kind = RomHistory::Kind;
static const QDateTime t0 = QDateTime::fromMSecsSinceEpoch(1700000000000);
static QDateTime at(int seconds) { return t0.addSecs(seconds); }

static QByteArray noise(int size, quint32 seed)
{
    QRandomGenerator g(seed);
    QByteArray rom(size, '\0');
    for (char &c : rom) c = char(g.bounded(256));
    return rom;
}

static void testDiff()
{
    QByteArray a = noise(20000, 1), b = a;
    CHECK(RomHistory::diff(a, b).isEmpty(), "equal");
    b[0] = b[0] ^ 1; b[4095] = b[4095] ^ 1; b[4096] = b[4096] ^ 1; b[19999] = b[19999] ^ 1;
    const auto p = RomHistory::diff(a, b);
    CHECK(p.size() == 3 && p[1].offset == 4095 && p[1].after.size() == 2, "runs over a block border");
    CHECK(RomHistory::differentBytes(p) == 4, "bytes");
    CHECK(RomHistory::changes(p, 4096, 1) && !RomHistory::changes(p, 1, 4094) && RomHistory::changes(p, 1, 4095)
          && !RomHistory::changes(p, 4097, 100) && RomHistory::changes(p, 0, 1), "changes");
    b = a; b[100] = b[100] ^ 1; b[106] = b[106] ^ 1;
    const auto joined = RomHistory::diff(a, b);
    CHECK(joined.size() == 1 && RomHistory::differentBytes(joined) == 2, "short gaps are bridged");
    CHECK(!RomHistory::changes(joined, 102, 3), "but the bytes in them did not change");

    for (int n : {0, 5000, 30000}) {                       // another size
        const QByteArray c = noise(n, 7);
        const auto q = RomHistory::diff(a, c);
        QByteArray x = a; RomHistory::apply(x, q);
        QByteArray y = c; RomHistory::revert(y, q);
        CHECK(x == c && y == a, "other size " + QString::number(n));
    }
}

// Many random edits: each state must come back exactly, also after storing,
// joining and cleaning up.
static void testStates()
{
    QRandomGenerator g(42);
    const QByteArray original = noise(60000, 3);
    QByteArray rom = original;
    RomHistory h;
    CHECK(!h.record(rom, Kind::Edit, "x", at(0)), "nothing before the start");
    h.start(rom, at(0));
    CHECK(!h.record(rom, Kind::Edit, "same", at(1)) && h.size() == 0 && !h.isWorthSaving(), "no change, no entry");

    QVector<QByteArray> states{rom};
    for (int i = 0; i < 200; ++i) {
        for (int k = g.bounded(1, 5); k > 0; --k) {
            const int offset = g.bounded(rom.size() - 300), n = g.bounded(1, 300);
            for (int j = 0; j < n; ++j) if (g.bounded(3)) rom[offset + j] = char(g.bounded(256));
        }
        if (i == 120) rom.append(noise(500, 9));           // the ROM grew
        if (i == 150) rom.chop(700);
        if (h.record(rom, Kind::Edit, QString("edit %1").arg(i), at(10 * (i + 1)))) states.append(rom);
    }
    CHECK(h.size() == states.size() - 1 && h.at(0).id == 1, "one entry each");
    auto allRight = [&](const RomHistory &x) {
        for (int i = -1; i < x.size(); ++i)
            if (x.state(i) != states[i < 0 ? 0 : x.at(i).id]) return false;
        return x.tip() == rom;
    };
    CHECK(allRight(h), "all states");
    CHECK(h.indexOf(7) == 6 && h.indexOf(0) == -1 && h.indexOf(9999) == -1, "find by id");

    h.setName(4, "good one");
    h.setName(-1, "stock");
    const QByteArray stored = h.toBytes();
    RomHistory back;
    CHECK(back.fromBytes(stored, rom, original, "outside"), "read");
    CHECK(back.size() == h.size() && allRight(back) && back.name(4) == "good one" && back.name(-1) == "stock"
          && back.at(9).title == h.at(9).title && back.at(9).time == h.at(9).time
          && back.at(9).bytes == h.at(9).bytes && back.firstTime() == at(0), "the same after reading");

    // Edited by a program without a log.
    QByteArray other = rom;
    other[77] = other[77] ^ 5;
    RomHistory outside;
    CHECK(outside.fromBytes(stored, other, original, "outside") && outside.size() == h.size() + 1
          && outside.at(h.size()).kind == Kind::Outside && outside.tip() == other
          && outside.state(h.size() - 1) == rom, "a foreign change is added");
    CHECK(!RomHistory().fromBytes(stored, other, noise(60000, 4), "outside"), "another ROM is refused");
    CHECK(!RomHistory().fromBytes({}, rom, original, "") && !RomHistory().fromBytes("rubbish", rom, original, ""), "rubbish");
    const QByteArray raw = qUncompress(stored);
    int accepted = 0;
    for (int cut = 0; cut < raw.size(); cut += 997)
        accepted += RomHistory().fromBytes(qCompress(raw.left(cut)), rom, original, "");
    CHECK(accepted == 0, "cut off files");
}

static void testJoin()
{
    QRandomGenerator g(5);
    for (int round = 0; round < 300; ++round) {
        const QByteArray a = noise(400, round);
        QByteArray b = a, c;
        for (int k = 0; k < 4; ++k) b[g.bounded(400)] = char(g.bounded(256));
        c = b;
        for (int k = 0; k < 4; ++k) c[g.bounded(400)] = char(g.bounded(256));
        if (round % 3 == 0) c = a;
        const auto j = RomHistory::join(RomHistory::diff(a, b), RomHistory::diff(b, c));
        QByteArray x = a, y = c;
        RomHistory::apply(x, j);
        RomHistory::revert(y, j);
        if (x != c || y != a || (round % 3 == 0 && !j.isEmpty())) { CHECK(false, "join " + QString::number(round)); return; }
    }
    CHECK(true, "join");
}

static void testMerging()
{
    QByteArray rom(100, '\0');
    RomHistory h;
    h.start(rom, at(0));
    const RomHistory::MapNames one = [](const RomHistory::Patches &) { return QStringList{"A"}; };
    const RomHistory::MapNames two = [](const RomHistory::Patches &) { return QStringList{"B"}; };
    auto set = [&](int offset, int value) { rom[offset] = char(value); return rom; };
    for (int i = 1; i <= 10; ++i) h.record(set(5, i), Kind::Edit, "Map edit", at(i), one);
    CHECK(h.size() == 1 && h.at(0).steps == 10 && h.at(0).bytes == 1 && h.at(0).patches[0].after == "\x0a",
          "quick steps are one change");
    CHECK(h.at(0).time == at(1) && h.at(0).lastTime == at(10), "from the first to the last");
    h.record(set(5, 11), Kind::Edit, "Map edit", at(20), one);
    CHECK(h.size() == 2, "after a pause it is a new one");
    h.record(set(50, 1), Kind::Edit, "Map edit", at(21), two);
    CHECK(h.size() == 3, "another map is a new one");
    h.setName(2, "tested");
    h.record(set(50, 2), Kind::Edit, "Map edit", at(22), two);
    CHECK(h.size() == 4 && h.state(2)[50] == 1, "a named version stays as it is");
    h.record(set(50, 1), Kind::Undo, "Map edit", at(23), two);
    h.record(set(5, 10), Kind::Undo, "Map edit", at(24), one);
    CHECK(h.size() == 5 && h.at(4).kind == Kind::Undo && h.at(4).steps == 2, "undoing is recorded, not hidden");
    h.record(set(7, 9), Kind::Edit, "x", at(40), one);
    h.record(set(7, 0), Kind::Edit, "x", at(41), one);
    CHECK(h.size() == 5, "there and back leaves nothing");

    h.mark("v1", "Version saved", at(50));
    CHECK(h.size() == 5 && h.name(4) == "v1", "names the current version");
    h.mark("v2", "Version saved", at(51));
    CHECK(h.size() == 6 && h.at(5).kind == Kind::Mark && h.state(5) == h.state(4), "a second name is an entry");
}

static void testTrim()
{
    QByteArray rom(5000, '\0');
    RomHistory h;
    h.start(rom, at(0));
    QMap<int, QByteArray> states;
    for (int i = 0; i < RomHistory::kMaxEntries + 300; ++i) {
        rom[i % 5000] = char(1 + i % 200);
        h.record(rom, Kind::Edit, QString::number(i), at(i * 10));
        if (i == 3) h.setName(3, "keep");
        if (i == 3 || i % 400 == 0) states[h.at(h.size() - 1).id] = rom;
    }
    CHECK(h.size() == RomHistory::kMaxEntries, "limit");
    CHECK(h.indexOf(4) == 0 && h.name(0) == "keep" && h.state(0) == states[4], "the named one survives");
    CHECK(h.state(-1) == QByteArray(5000, '\0'), "so does the beginning");
    bool right = true;
    for (auto it = states.cbegin(); it != states.cend(); ++it)
        if (const int i = h.indexOf(it.key()); i >= 0) right &= h.state(i) == it.value();
    CHECK(right, "the others are unchanged");

    // By size: whole ROMs exchanged again and again.
    const int size = 4 * 1024 * 1024;
    RomHistory big;
    big.start(noise(size, 0), at(0));
    QByteArray last, first = big.state(-1);
    for (int i = 1; i <= 7; ++i) big.record(last = noise(size, i), Kind::Edit, QString::number(i), at(i * 10));
    CHECK(big.size() < 7 && big.tip() == last && big.state(-1) == first, "size limit");
    CHECK(big.state(big.size() - 2) == noise(size, 6), "the newest versions stay");
}

static void testMaps()
{
    QByteArray rom(4096, '\0');
    MapInfo m = mapAt("IGN", 0x100, 4, 3, 0.5);
    m.xAxis = axisAt(0x200, 4, 10);
    m.yAxis = axisAt(0x220, 3);
    MapInfo found = mapAt("found_300", 0x300, 4, 4);
    MapInfo overlap = mapAt("found_100", 0x100, 4, 3);
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) put(rom, m, r, c, 10);
    QByteArray now = rom;
    put(now, m, 1, 2, 12);
    put(now, m, 2, 0, 9);
    now[0x201] = 5;                                        // x axis
    now[0x301] = 7;                                        // detected map
    now[0x400] = 1; now[0x401] = 2;                        // nobody's
    const auto r = mapchanges::compare(rom, now, {m}, {overlap, found}, ByteOrder::BigEndian);
    CHECK(r.maps.size() == 3 && r.other.size() == 1 && r.bytes == 6, "maps, axis, detected map, rest");
    if (r.maps.size() == 3) {
        const auto &v = r.maps[0];
        CHECK(v.map.name == "IGN" && v.changed == 2 && v.cells[0].row == 1 && v.cells[0].col == 2
              && near(v.cells[0].before, 10) && near(v.cells[0].after, 12), "cells");
        CHECK(near(v.low, -10) && near(v.high, 20), "percent");
        CHECK(r.maps[1].part == mapchanges::Part::XAxis && near(r.maps[1].cells[0].after, 50), "axis");
        CHECK(r.maps[2].map.name == "found_300", "a detected map only explains what is left");
    }
    CHECK(r.other[0].offset == 0x400 && r.other[0].after == QByteArray("\x01\x02", 2), "rest");
    CHECK(mapchanges::names(RomHistory::diff(rom, now), {m}, {overlap, found}) == QStringList({"IGN", "found_300"}), "names");
    CHECK(mapchanges::compare(rom, rom, {m}, {}, ByteOrder::BigEndian).maps.isEmpty(), "equal");
    CHECK(mapchanges::compare(rom, now.left(0x210), {m}, {}, ByteOrder::BigEndian).bytes > 0, "shorter ROM");
}

int main()
{
    testDiff();
    testStates();
    testJoin();
    testMerging();
    testTrim();
    testMaps();
    return finish();
}
