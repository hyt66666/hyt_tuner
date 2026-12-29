/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "edit/AxisEdit.h"

using W = AxisEdit::Which;
static const auto BE = ByteOrder::BigEndian;

int main()
{
    QByteArray rom(1024, 0);
    MapInfo a = mapAt("A", 100, 4, 3, 0.1);
    a.xAxis = axisAt(10, 4);
    a.yAxis = axisAt(30, 3);
    putAxis(rom, a.xAxis, {1000, 2000, 4000, 6000});
    putAxis(rom, a.yAxis, {10, 20, 40});
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) put(rom, a, r, c, 100 * (r + 1) + 10 * c);
    MapInfo b = mapAt("B", 200, 4, 1);           // curve on the same rpm axis
    b.xAxis = axisAt(10, 4);
    const double curve[] = {0, 100, 500, 400};
    for (int c = 0; c < 4; ++c) put(rom, b, 0, c, curve[c]);
    MapInfo t = mapAt("T", 300, 3, 4);           // same axis, but as its Y axis
    t.yAxis = axisAt(10, 4);
    t.columnMajor = true;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 3; ++c) put(rom, t, r, c, 1000 * c + 100 * r);
    MapInfo other = mapAt("Other", 400, 4, 1);
    other.xAxis = axisAt(500, 4);
    putAxis(rom, other.xAxis, {1, 2, 3, 4});
    const QVector<MapInfo> maps{a, b, t, other};

    // Unchanged axis: nothing to write.
    auto r = AxisEdit::compute(rom, maps, a, W::X, BE, {1000, 2000, 4000, 6000}, true);
    CHECK(r.problem.isEmpty() && r.patches.isEmpty(), "no change, no patches");

    // Move 4000 → 3000 and 6000 → 7000.
    r = AxisEdit::compute(rom, maps, a, W::X, BE, {1000, 2000, 3000, 7000}, true);
    CHECK(r.problem.isEmpty(), r.problem);
    CHECK(r.maps == QStringList({"B", "T"}), "finds the maps that share the axis");
    QByteArray out = rom;
    applyPatches(out, r.patches);
    CHECK(near(get(out, a, 0, 2), 115) && near(get(out, a, 2, 2), 315), "interpolated between points");
    CHECK(near(get(out, a, 0, 3), 130), "outside the old range the edge value is held");
    CHECK(near(get(out, a, 1, 1), 210), "kept breakpoints keep their cells");
    CHECK(near(get(out, b, 0, 2), 300) && near(get(out, b, 0, 3), 400), "shared curve converted");
    CHECK(near(get(out, t, 2, 1), 1150) && near(get(out, t, 0, 2), 2000), "shared Y axis, column-major");
    CHECK(out.mid(400, 200) == rom.mid(400, 200), "unrelated map untouched");
    CHECK(near(r.after.at(0, 2), 115) && near(r.before.at(0, 2), 120), "preview grids");

    // The lookup result at the old breakpoints that still lie on a segment must match.
    const auto g = mapgrid::load(out, a, BE);
    const auto ys = mapgrid::axisValues(out, a.yAxis, 3, BE);
    const auto xs = mapgrid::axisValues(out, a.xAxis, 4, BE);
    CHECK(near(mapgrid::lookup(g, xs, ys, 1500, 15), 155), "same value looked up as before");

    r = AxisEdit::compute(rom, maps, a, W::X, BE, {1000, 2000, 3000, 7000}, false);
    CHECK(r.cellsChanged == 0 && r.patches.size() == 2, "without keepShape only the axis moves");

    r = AxisEdit::compute(rom, maps, a, W::Y, BE, {10, 30, 40}, true);
    out = rom;
    applyPatches(out, r.patches);
    CHECK(near(get(out, a, 1, 0), 250) && r.maps.isEmpty(), "Y axis");

    // Refused input.
    auto refused = [&](const QVector<double> &v) {
        const auto x = AxisEdit::compute(rom, maps, a, W::X, BE, v, true);
        return !x.problem.isEmpty() && x.patches.isEmpty();
    };
    CHECK(refused({1000, 4000, 2000, 6000}), "wrong order");
    CHECK(refused({1000, 2000, 2000.2, 6000}), "equal after rounding");
    CHECK(refused({6000, 4000, 2000, 1000}), "reversed direction");
    CHECK(refused({1000, 2000, 4000, 70000}), "does not fit 16 bits");
    CHECK(refused({1000, 2000, 4000}), "wrong count");

    MapInfo f = a;
    f.xAxis.fixedValues = {1, 2, 3, 4};
    CHECK(!AxisEdit::blocker(rom, f, W::X, BE).isEmpty(), "fixed axis");
    f = a;
    f.xAxis.ptsAddress = 200;                    // the cells of curve B: 0, 100, 500, 400
    CHECK(!AxisEdit::blocker(rom, f, W::X, BE).isEmpty(), "unsorted data is not an axis");
    f = a;
    f.xAxis.ptsAddress = 1020;
    CHECK(!AxisEdit::blocker(rom, f, W::X, BE).isEmpty(), "outside the ROM");

    // Falling axis, float breakpoints.
    MapInfo d = mapAt("D", 600, 3, 1);
    d.xAxis = axisAt(620, 3);
    d.xAxis.ptsDataSize = 4;
    d.xAxis.ptsDataType = 6;
    d.xAxis.ptsBigEndian = true;
    putAxis(rom, d.xAxis, {1.5, 1.0, 0.5});
    for (int c = 0; c < 3; ++c) put(rom, d, 0, c, 10 * c);
    r = AxisEdit::compute(rom, {d}, d, W::X, BE, {1.5, 0.75, 0.5}, true);
    out = rom;
    applyPatches(out, r.patches);
    CHECK(near(get(out, d, 0, 1), 15), "falling float axis");
    return finish();
}
