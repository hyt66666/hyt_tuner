/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "edit/BytePattern.h"
#include "edit/FactorCalc.h"
#include "edit/TwinMaps.h"
#include "edit/VersionCombine.h"
#include "romparser.h"
#include <QRandomGenerator>

using Kind = BytePattern::Kind;
using versions::Mode;

static QByteArray bytes(const char *hex) { return QByteArray::fromHex(hex); }

static QVector<int> places(const QByteArray &rom, const char *text, Kind kind, bool matchCase = false)
{
    BytePattern p;
    if (!p.parse(QString::fromUtf8(text), kind, matchCase)) return {-99};
    return p.findAll(rom, 100);
}

static void testPattern()
{
    const QByteArray rom = bytes("00ff11aaff22bbff1f0a14ff11");
    using V = QVector<int>;
    CHECK(places(rom, "ff 11", Kind::Hex) == V({1, 11}), "plain");
    CHECK(places(rom, "ff11", Kind::Hex) == V({1, 11}), "without spaces");
    CHECK(places(rom, "FF,11", Kind::Hex) == V({1, 11}), "upper case, comma");
    CHECK(places(rom, "ff ?? bb", Kind::Hex) == V({4}), "any byte");
    CHECK(places(rom, "ff 1?", Kind::Hex) == V({1, 7, 11}), "any lower half");
    CHECK(places(rom, "?f 11", Kind::Hex) == V({1, 11}), "any upper half");
    CHECK(places(rom, "ff 11/22", Kind::Hex) == V({1, 4, 11}), "one of two");
    CHECK(places(rom, "ff >11<23", Kind::Hex) == V({4, 7}), "range is exclusive");
    CHECK(places(rom, "a", Kind::Hex) == V({9}), "one digit");
    CHECK(places(rom, "10 20", Kind::Decimal) == V({9}), "decimal");
    CHECK(places(rom, "0xff 17", Kind::Decimal) == V({1, 11}), "0x in decimal mode");
    CHECK(places(rom, "25? 3?", Kind::Decimal) == V({4, 7}), "decimal wildcards keep the digits");
    for (const char *bad : {"", "  ", "xx", "123", "ff/", "/", ">", ">zz", "<00", ">10x", "ff 1ff", ">20<10"})
        CHECK(places(rom, bad, Kind::Hex) == V({-99}), QString("must be refused: ") + bad);
    CHECK(places(rom, "256", Kind::Decimal) == V({-99}), "no such byte");

    const QByteArray text("..CA655018..ca655022\0", 21);
    CHECK(places(text, "ca655", Kind::Text) == V({2, 12}), "text");
    CHECK(places(text, "ca655", Kind::Text, true) == V({12}), "case");
    CHECK(places(text, "655?18", Kind::Text) == V({4}), "text wildcard");

    BytePattern p;
    p.parse("ff", Kind::Hex);
    CHECK(p.next(rom, -1) == 1 && p.next(rom, 1) == 4 && p.next(rom, 11) == -1, "next");
    CHECK(p.previous(rom, 11) == 7 && p.previous(rom, 1) == -1 && p.previous(rom, 999) == 11, "previous");
    int total = 0;
    CHECK(p.findAll(rom, 2, &total).size() == 2 && total == 4, "limit keeps the total");
    CHECK(p.next({}, -1) == -1 && !p.matches(rom, -1) && !p.matches(rom, 13), "edges");
}

static void testCombine()
{
    // The example of the WinOLS manual, one byte per row.
    const QByteArray o = bytes("000000000000"), a = bytes("8800aa0000aa"), b = bytes("880000bb00bb");
    QVector<MapInfo> maps{mapAt("m", 0, 6, 1)};
    maps[0].dataSize = 1;
    maps[0].length = 6;
    const auto run = [&](Mode mode, bool identical = false, bool second = false) {
        return versions::combine(o, a, b, maps, mode, identical, second);
    };
    CHECK(run(Mode::Together).data == bytes("8800aabb00aa"), "together");
    CHECK(run(Mode::Together, false, true).data == bytes("8800aabb00bb"), "together, second wins");
    CHECK(run(Mode::Together).conflicts.size() == 1 && run(Mode::Together).conflicts[0].offset == 5, "conflict");
    CHECK(run(Mode::OnlyFirst).data == bytes("0000aa000000"), "without the second");
    CHECK(run(Mode::OnlyFirst, true).data == bytes("0000aa0000aa"), "without the identical ones");
    CHECK(run(Mode::Common).data == bytes("8800000000aa") && run(Mode::Common).conflicts.size() == 1, "common");
    CHECK(run(Mode::Common, true).data == bytes("880000000000"), "common and identical");
    CHECK(run(Mode::Common).changed == 2, "count");

    // One edits the high byte of a cell, the other the low byte.
    const QByteArray w = bytes("0010002000"), wa = bytes("0110002000"), wb = bytes("0011002000");
    const auto whole = versions::combine(w, wa, wb, {mapAt("w", 0, 2, 1)}, Mode::Together);
    CHECK(whole.data == wa && whole.conflicts.size() == 1, "a cell is never mixed");
    const auto odd = versions::combine(w, bytes("0011002000"), bytes("0010012000"), {mapAt("w", 1, 2, 1)}, Mode::Together);
    CHECK(odd.data == bytes("0011002000") && odd.conflicts.size() == 1, "cells at odd addresses");
    CHECK(versions::combine(w, wa.left(3), wb, {}, Mode::Together).data.isEmpty(), "sizes must match");
    CHECK(versions::combine(w, w, w, {}, Mode::Together).changed == 0, "nothing changed");
}

static void testChanges()
{
    QByteArray o(64, '\0'), c = o;
    c[10] = 1; c[11] = 1; c[13] = 1;        // one stretch
    c[40] = 1;
    c[63] = 1;
    CHECK(versions::nextChange(o, c, -1) == 10, "first");
    CHECK(versions::nextChange(o, c, 0) == 10, "from the start");
    CHECK(versions::nextChange(o, c, 10) == 40 && versions::nextChange(o, c, 11) == 40, "leaves the stretch");
    CHECK(versions::nextChange(o, c, 40) == 63 && versions::nextChange(o, c, 63) == -1, "last");
    CHECK(versions::previousChange(o, c, 64) == 63 && versions::previousChange(o, c, 63) == 40, "back");
    CHECK(versions::previousChange(o, c, 40) == 10 && versions::previousChange(o, c, 10) == -1, "start of the stretch");
    c = o;
    c[0] = 1;
    CHECK(versions::nextChange(o, c, -1) == 0 && versions::previousChange(o, c, 5) == 0, "offset 0");
    CHECK(versions::nextChange(o, o, -1) == -1 && versions::nextChange({}, {}, -1) == -1, "none");
}

static void testTwins()
{
    QByteArray rom(8192, '\0');
    QRandomGenerator random(7);
    for (char &ch : rom) ch = char(random.bounded(256));
    MapInfo ref = mapAt("ign", 0x100, 4, 3), copy = mapAt("ign 2", 0x200, 4, 3), near = mapAt("ign 3", 0x300, 4, 3);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) {
            const double v = 100 + r * 40 + c * 10;
            put(rom, ref, r, c, v);
            put(rom, copy, r, c, v);
            put(rom, near, r, c, v + (r == 1 && c == 1 ? 3 : 0));
            put(rom, mapAt("", 0x502, 4, 3), r, c, v);                  // nobody knows this one
        }
    QByteArray now = rom;
    const auto be = ByteOrder::BigEndian;
    const auto exact = twins::find(rom, now, ref, {ref, copy, near}, be, 0);
    CHECK(exact.size() == 2, "two identical copies" << exact.size());
    CHECK(exact.size() == 2 && exact[0].map.address == 0x200 && exact[0].known && exact[0].map.name == "ign 2", "known one");
    CHECK(exact.size() == 2 && exact[1].map.address == 0x502 && !exact[1].known && exact[1].map.name.isEmpty(), "unknown place");
    const auto loose = twins::find(rom, now, ref, {ref, copy, near}, be, 0.02);
    CHECK(loose.size() == 3 && loose[2].map.name == "ign 3" && loose[2].difference > 0, "nearly the same comes last");

    put(now, ref, 1, 1, get(rom, ref, 1, 1) + 5);
    put(now, ref, 2, 3, 65535);
    const auto step = twins::transfer(rom, now, ref, near, be, true);
    QByteArray after = now;
    applyPatches(after, step.patches);
    CHECK(step.changed == 2 && get(after, near, 1, 1) == get(rom, near, 1, 1) + 5, "same amount");
    CHECK(get(after, near, 0, 0) == get(rom, near, 0, 0), "other cells stay");
    CHECK(twins::transfer(rom, after, ref, near, be, true).changed == 0, "twice changes nothing more");
    after = now;
    applyPatches(after, twins::transfer(rom, now, ref, near, be, false).patches);
    CHECK(get(after, near, 1, 1) == get(now, ref, 1, 1), "same value");
    const auto edited = twins::find(rom, after, ref, {ref, near}, be, 0.02);
    CHECK(std::any_of(edited.cbegin(), edited.cend(), [](const twins::Twin &t) { return t.edited; }), "edited copy is marked");
    put(rom, near, 2, 3, 65000);
    now = rom;
    put(now, ref, 2, 3, 60000);
    CHECK(twins::transfer(rom, now, ref, near, be, true).clamped == 1, "limit of the data type");

    MapInfo flat = mapAt("flat", 0x1000, 8, 2);
    rom.replace(0x1000, 64, QByteArray(64, '\0'));
    CHECK(twins::find(rom, rom, flat, {flat}, be, 0.05).isEmpty(), "a plain map matches nothing unknown");
    CHECK(twins::find(rom, rom, flat, {flat, mapAt("flat 2", 0x1020, 8, 2)}, be, 0.05).size() == 1, "but a known one");
    CHECK(twins::find(rom, rom, flat, {flat, mapAt("flat 2", 0x1020, 8, 2)}, be, 0).value(0).plain && !exact.value(0).plain, "and says so");
    CHECK(twins::find(rom, rom, mapAt("out", 8190, 4, 4), {}, be, 0).isEmpty(), "outside the ROM");

    // Other breakpoints
    MapInfo ax = mapAt("a", 0x1400, 4, 3), bx = mapAt("b", 0x1500, 4, 3);
    for (int i = 0; i < 12; ++i) { put(rom, ax, i / 4, i % 4, i * 7); put(rom, bx, i / 4, i % 4, i * 7); }
    ax.xAxis.fixedValues = {1, 2, 3, 4};
    bx.xAxis.fixedValues = {1, 2, 3, 5};
    const auto axes = twins::find(rom, rom, ax, {ax, bx}, be, 0);
    CHECK(axes.size() == 1 && !axes[0].sameAxes, "other axis is noticed");
}

static void testFactor()
{
    auto r = FactorCalc::fromSamples(0, -48, 255, 143.25);
    CHECK(r.problem.isEmpty() && near(r.factor, 0.75) && near(r.offset, -48), "two samples");
    CHECK(!FactorCalc::fromSamples(5, 1, 5, 2).problem.isEmpty(), "same raw number");
    CHECK(!FactorCalc::fromSamples(5, 1, 6, 1).problem.isEmpty(), "same value");
    r = FactorCalc::fromFormula("(x - 128) * 0.75");
    CHECK(r.problem.isEmpty() && near(r.factor, 0.75) && near(r.offset, -96), "formula");
    r = FactorCalc::fromFormula("x / 32");
    CHECK(r.problem.isEmpty() && near(r.factor, 0.03125) && near(r.offset, 0), "division");
    for (const char *bad : {"1 / x", "x * x", "5", "x +", "x + col", "max(x, 3)", "round(x / 2)", "abs(x)"})
        CHECK(!FactorCalc::fromFormula(bad).problem.isEmpty(), QString("not linear: ") + bad);
}

static void testExportFormats()
{
    QByteArray rom(70000, '\0');
    for (int i = 0; i < rom.size(); ++i) rom[i] = char(i * 31 + i / 256);
    for (uint32_t base : {0u, 0x80000u}) {
        for (const QByteArray &text : {writeIntelHex(rom, base), writeSRecord(rom, base)}) {
            const ParsedROM back = parseROMData(text);
            CHECK(back.ok && back.data == rom && back.baseAddress == base, "read back " + back.format);
        }
    }
}

static void testDecimals()
{
    CompuMethod m;
    m.type = CompuMethod::Type::Linear;
    const auto shown = [&](double factor, double v) { m.linA = factor; return m.formatValue(v); };
    CHECK(shown(0.375, 20.25) == "20.3" || shown(0.375, 20.25) == "20.2", "one step is visible");
    CHECK(shown(0.1, 1.5) == "1.5" && shown(0.01, 1.25) == "1.25", "powers of ten");
    CHECK(shown(32, 640) == "640" && shown(0.0001, 1) == "1.000", "none for whole steps, at most three");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testPattern();
    testCombine();
    testChanges();
    testTwins();
    testFactor();
    testExportFormats();
    testDecimals();
    return finish();
}
