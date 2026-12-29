/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "edit/SafetyCheck.h"

static const auto BE = ByteOrder::BigEndian;
using S = SafetyCheck::Severity;

int main()
{
    QByteArray rom(1024, 0x20);
    MapInfo m = mapAt("KFBoost", 100, 6, 5, 0.1);
    m.xAxis = axisAt(20, 6);
    m.yAxis = axisAt(40, 5);
    putAxis(rom, m.xAxis, {1000, 2000, 3000, 4000, 5000, 6000});
    putAxis(rom, m.yAxis, {10, 20, 30, 40, 50});
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 6; ++c) put(rom, m, r, c, 500 + 20 * r + 10 * c);
    MapInfo f = mapAt("Flt", 400, 2, 1);
    f.dataSize = 4;
    f.cellDataType = 6;
    f.cellBigEndian = true;
    f.hasScaling = false;
    put(rom, f, 0, 0, 1);
    put(rom, f, 0, 1, 2);
    const QVector<MapInfo> maps{m, m, f};            // duplicate entry on purpose
    auto run = [&](const QByteArray &t, const QVector<SafetyCheck::Rule> &rules = {}) {
        return SafetyCheck::run(rom, t, maps, BE, rules); };

    CHECK(run(rom).isEmpty(), "untouched ROM is clean");

    QByteArray t = rom;                              // a normal +5 % tune
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 6; ++c) put(t, m, r, c, get(rom, m, r, c) * 1.05);
    CHECK(run(t).isEmpty(), "a smooth +5 % raises nothing");
    for (int c = 2; c < 6; ++c) put(t, m, 3, c, get(rom, m, 3, c) * 1.1);
    CHECK(run(t).isEmpty(), "a slightly rougher tune raises nothing");

    t = rom;
    put(t, m, 2, 3, 900);
    auto r = run(t);
    CHECK(r.size() == 2 && r[0].severity == S::Warning && r[0].row == 2 && r[0].col == 3,
          "single wild cell: spike and large change, once despite the duplicate map");

    t = rom;
    put(t, m, 0, 0, 6553.5);
    r = run(t);
    CHECK(r.size() == 3, "data type limit is reported too");

    t = rom;
    t.replace(400, 4, QByteArray::fromHex("7fc00000"));
    r = run(t);
    CHECK(r.size() == 1 && r[0].severity == S::Error && r[0].map == "Flt", "NaN is an error");

    t = rom;
    putAxis(t, m.xAxis, {1000, 2000, 3000, 2500, 5000, 6000});
    r = run(t);
    CHECK(r.size() == 1 && r[0].severity == S::Error, "axis out of order, reported once");
    putAxis(t, m.xAxis, {1000, 2000, 3000, 4500, 5000, 6000});
    CHECK(run(t).isEmpty(), "a valid axis edit is fine");

    t = rom;
    t[900] = 0x55;
    r = run(t);
    CHECK(r.size() == 1 && r[0].severity == S::Info && r[0].text.contains("0x384"), "stray byte");

    // Limits apply to unedited maps as well.
    SafetyCheck::Rule rule;
    rule.name = "kf*";
    rule.hasMax = true;
    rule.max = 620;
    r = run(rom, {rule});
    CHECK(r.size() == 1 && r[0].severity == S::Error && r[0].row == 4 && r[0].col == 5, "upper limit");
    rule.max = 700;
    CHECK(run(rom, {rule}).isEmpty(), "within the limit");
    rule.hasMax = false;
    rule.hasChange = true;
    rule.change = 4;
    t = rom;
    put(t, m, 0, 0, 525);
    CHECK(run(t, {rule}).size() == 1, "largest change");
    rule.name = "other";
    CHECK(run(t, {rule}).isEmpty(), "rule for another map");

    const auto back = SafetyCheck::rulesFromJson(SafetyCheck::rulesToJson({rule}));
    CHECK(back.size() == 1 && back[0].name == "other" && back[0].hasChange && !back[0].hasMax
          && near(back[0].change, 4), "limits survive saving");

    r = run(rom.left(1000));
    CHECK(!r.isEmpty() && r[0].severity == S::Error, "size mismatch");
    CHECK(SafetyCheck::run({}, rom, maps, BE, {}).size() == 1, "no original");
    return finish();
}
