/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "edit/BatchEdit.h"

static double calc(const char *text, double x = 0, double xaxis = 0, double ori = 0)
{
    Formula f;
    if (!f.parse(QString::fromUtf8(text))) return -99999;
    Formula::Inputs in;
    in.v[Formula::X] = x;
    in.v[Formula::XAxis] = xaxis;
    in.v[Formula::Original] = ori;
    return f.evaluate(in);
}

static void testFormula()
{
    CHECK(near(calc("x * 1.05 + 2", 100), 107), "basic");
    CHECK(near(calc("2 + 3 * 4"), 14), "precedence");
    CHECK(near(calc("10 - 3 - 2"), 5), "left associative minus");
    CHECK(near(calc("16 / 4 / 2"), 2), "left associative divide");
    CHECK(near(calc("-2^2"), -4), "power binds tighter than minus");
    CHECK(near(calc("2^3^2"), 512), "power is right associative");
    CHECK(near(calc("2^-1"), 0.5), "negative exponent");
    CHECK(near(calc("x*-1", 3), -3), "unary after operator");
    CHECK(near(calc("1.5e2 + .5"), 150.5), "number formats");
    CHECK(near(calc("if(xaxis > 3000, x*2, x)", 5, 4000), 10), "if true");
    CHECK(near(calc("if(xaxis > 3000, x*2, x)", 5, 3000), 5), "if false");
    CHECK(near(calc("IF(X<=5, MIN(1,2), MAX(1,2))", 5), 1), "case-insensitive, nested");
    CHECK(near(calc("clamp(x, 0, 10)", 25), 10), "clamp");
    CHECK(near(calc("(x + ori) / 2", 10, 0, 20), 15), "original");
    CHECK(near(calc("if(x > 0, 1/x, 0)", 0), 0), "untaken branch is not evaluated");
    CHECK(std::isnan(calc("1 / x", 0)), "division by zero has no result");
    CHECK(std::isnan(calc("max(sqrt(0-1), 5)")), "NaN is not swallowed by max");

    for (const char *bad : {"", "  ", "x +", "x * (2", "x 2", "foo + 1", "min(1)", "x + 5%",
                            "= x", "1.2.3", "x ** 2", "max 1", "1 < 2 < 3", ")", "x,2"}) {
        Formula f;
        CHECK(!f.parse(QString::fromUtf8(bad)) && !f.errorString().isEmpty(), bad);
    }
    Formula deep;
    CHECK(!deep.parse(QString(5000, '(') + "1" + QString(5000, ')')), "deep nesting refused");
    CHECK(!deep.parse(QString(5000, '-') + "1"), "long minus chain refused");
}

static void testCells()
{
    using Op = BatchEdit::Op;
    const auto BE = ByteOrder::BigEndian;
    QByteArray rom(256, char(0x11));
    // Inline axes in front of the cells, as in Bosch STD_AXIS records.
    MapInfo m = mapAt("KF", 16, 3, 2, 0.1);
    m.xAxis = axisAt(16, 3);
    m.yAxis = axisAt(22, 2);
    m.mapDataOffset = 10;
    m.length = 10 + 12;
    putAxis(rom, m.xAxis, {1000, 2000, 3000});
    putAxis(rom, m.yAxis, {10, 20});
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 3; ++c) put(rom, m, r, c, 10 * r + c + 1);
    const QByteArray original = rom;

    BatchEdit::Request rq;
    rq.value = 10;
    auto res = BatchEdit::compute(rom, original, m, BE, rq);
    CHECK(res.problem.isEmpty() && res.cells.size() == 6 && res.changed == 6, "percent all cells");
    QByteArray out = rom;
    applyPatches(out, res.patches());
    CHECK(near(get(out, m, 1, 2), 14.3), "13 + 10 %");
    CHECK(out.left(26) == rom.left(26) && out.mid(38) == rom.mid(38),
          "axes and neighbouring bytes stay untouched");

    rq.op = Op::Formula;
    rq.formula.parse("if(xaxis >= 2000, x + yaxis, x)");
    res = BatchEdit::compute(rom, original, m, BE, rq);
    out = rom;
    applyPatches(out, res.patches());
    CHECK(res.changed == 4 && near(get(out, m, 0, 0), 1) && near(get(out, m, 0, 1), 12)
          && near(get(out, m, 1, 2), 33), "formula sees the right breakpoints");

    res = BatchEdit::compute(rom, original, m, BE, rq, {QPoint(2, 1)});
    CHECK(res.cells.size() == 1 && res.cells[0].row == 1 && res.cells[0].col == 2, "selection only");

    MapInfo cm = m;                      // same bytes, column by column
    cm.columnMajor = true;
    CHECK(near(get(rom, cm, 0, 1), 3) && near(get(rom, cm, 1, 0), 2), "column-major offsets");

    rq.op = Op::Set;
    rq.value = 1e6;
    res = BatchEdit::compute(rom, original, m, BE, rq);
    CHECK(res.clamped == 6 && near(res.newMax, 6553.5), "overflow is clamped and reported");
    rq.hasMax = true;
    rq.max = 50;
    res = BatchEdit::compute(rom, original, m, BE, rq);
    CHECK(res.clamped == 0 && near(res.newMax, 50), "user limit");
    rq.hasMax = false;

    rq.op = Op::RawAdd;
    rq.value = 1;
    res = BatchEdit::compute(rom, original, m, BE, rq);
    CHECK(near(res.cells[0].after, 1.1), "one raw step");

    rq.op = Op::Percent;
    rq.value = 1;                        // 1 % of 1.0 is less than one raw step
    res = BatchEdit::compute(rom, original, m, BE, rq);
    CHECK(res.cells[0].oldBytes == res.cells[0].newBytes, "reports what the ROM can really hold");

    QByteArray edited = rom;
    put(edited, m, 0, 0, 99);
    rq.op = Op::Restore;
    res = BatchEdit::compute(edited, original, m, BE, rq);
    CHECK(res.changed == 1, "restore touches only edited cells");
    applyPatches(edited, res.patches());
    CHECK(edited == original, "restore brings the bytes back");
    CHECK(!BatchEdit::compute(rom, {}, m, BE, rq).problem.isEmpty(), "restore needs an original");

    rq.op = Op::Formula;
    rq.formula.parse("1 / (x - 1)");
    res = BatchEdit::compute(rom, original, m, BE, rq);
    CHECK(res.skipped == 1 && res.cells.size() == 5, "cells without a result are skipped");
    MapInfo noAxis = m;
    noAxis.xAxis = {};
    rq.formula.parse("xaxis");
    CHECK(!BatchEdit::compute(rom, original, noAxis, BE, rq).problem.isEmpty(), "missing axis");

    MapInfo outside = m;
    outside.address = 250;
    rq.op = Op::Add;
    CHECK(!BatchEdit::compute(rom, original, outside, BE, rq).problem.isEmpty(), "outside the ROM");
    outside.address = 0xfffffffau;     // plus the axis offset this wraps to 4
    CHECK(!BatchEdit::compute(rom, original, outside, BE, rq).problem.isEmpty(), "address overflow");

    // Signed bytes and a float map in the other byte order.
    MapInfo s = mapAt("S", 100, 1, 1);
    s.dataSize = 1;
    s.dataSigned = true;
    put(rom, s, 0, 0, -5);
    rq.value = -3;
    CHECK(near(BatchEdit::compute(rom, rom, s, BE, rq).cells[0].after, -8), "signed byte");
    MapInfo f = mapAt("F", 104, 1, 1);
    f.dataSize = 4;
    f.cellDataType = 7;
    f.cellBigEndian = false;
    f.hasScaling = false;
    put(rom, f, 0, 0, 1.5);
    rq.value = 0.25;
    CHECK(near(BatchEdit::compute(rom, rom, f, BE, rq).cells[0].after, 1.75), "little-endian float");
}

int main()
{
    testFormula();
    testCells();
    return finish();
}
