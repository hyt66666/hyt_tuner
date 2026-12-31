/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "checksummanager.h"
#include "ecu/Simk4x.h"
#include "ecu/Simk4xMaps.h"
#include "ecu/Simk4xProgram.h"
#include "ecu/Simk4xMover.h"
#include "ecu/Simk4xNames.h"
#include "ecu/SiemensNames.h"
#include "ecu/Simk4xFixes.h"
#include "ecu/Simk4xKnown.h"
#include "purpose/MapPurpose.h"
#include "io/ols/MapAutoDetect.h"
#include "ecudetector.h"
#include "io/XdfIo.h"
#include <QCoreApplication>
#include <QFile>
#include <QRandomGenerator>
#include <QtEndian>

namespace {

// Straightforward bit-by-bit version of the CRC, as the documentation words it.
quint16 slowCrc(const QByteArray &d, int first, int last, quint16 c)
{
    for (int i = first; i <= last; ++i) {
        c ^= quint8(d[i]);
        for (int b = 0; b < 8; ++b) c = quint16(c & 1 ? (c >> 1) ^ 0xA001 : c >> 1);
    }
    return c;
}
void put(QByteArray &d, int at, const QByteArray &t) { d.replace(at, t.size(), t); }
void put16(QByteArray &d, int at, quint16 v) { qToLittleEndian(v, d.data() + at); }
void put32(QByteArray &d, int at, quint32 v) { qToLittleEndian(v, d.data() + at); }

struct Shape { int size, cal, calTable, progTable; quint32 cpu; };
QByteArray build(const Shape &s)
{
    QByteArray d(s.size, char(0xFF));
    for (int i = s.cal; i < s.calTable - 0x100; ++i) d[i] = char(i * 7 + i / 256);
    for (int i = s.progTable + 0x200; i < s.size - 0x4000; ++i) d[i] = char(i * 13 + i / 512);
    put(d, s.cal, "X1C7VT0A65501801");
    put(d, s.cal + 0x40, "ca655018.DAT");
    put(d, s.progTable + 0x3E, "655C0010655018KR77035140");
    put(d, s.calTable + 0x1E, "OK");
    d[s.calTable + 2] = 1;
    put32(d, s.calTable + 4, s.cpu + s.cal);
    put32(d, s.calTable + 8, s.cpu + s.calTable - 0x101);
    put16(d, s.calTable, slowCrc(d, s.cal, s.calTable - 0x101, qFromLittleEndian<quint16>(d.constData() + s.cal + 0x0C)));
    d[s.progTable + 2] = 2;                          // two zones, the second continues the first
    const int a = s.progTable + 0x200, b = a + 0x4000, c = b + 0x100, e = s.size - 0x4001;
    int i = 0;
    for (const int v : {a, b, c, e}) put32(d, s.progTable + 4 + 4 * i++, s.cpu + v);
    const quint16 seed = qFromLittleEndian<quint16>(d.constData() + s.progTable + 0x42);
    put16(d, s.progTable, slowCrc(d, c, e, slowCrc(d, a, b, seed)));
    return d;
}

// ── Two software versions ────────────────────────────────────────────────────
// The second has bytes inserted in and removed from its calibration, other
// values here and there, and code that is longer in places.

const QVector<std::pair<int, int>> kShifts = {{0x8000, 0}, {0x8400, -5}, {0x8900, -23}, {0x9400, 17}, {0xA800, -152}, {0xC400, -56}};
int moved(int a)
{
    int shift = 0;
    for (const auto &[from, by] : kShifts) if (a >= from) shift = by;
    return a + shift;
}
quint16 operand(int file) { return quint16((file < 0xC000 ? 0 : 0x8000) | (file & 0x3FFF)); }

struct Versions { QByteArray a, b; };
Versions versions()
{
    QRandomGenerator rnd(7);
    QByteArray a = build({0x80000, 0x8000, 0xEEE0, 0x10010, 0x80000});
    for (int i = 0x8060; i < 0xD000; ++i) a[i] = char(rnd.bounded(256));
    for (const int prefix : {0x8831, 0x8A10}) a[prefix] = 6;
    QByteArray b = a;
    for (int i = 0x8060; i < 0xD000; ++i)
        if (const int to = moved(i); to > 0x8060 && to < 0xD000) b[to] = a[i];
    for (int i = 0x8060; i < 0xD000; i += 1 + int(rnd.bounded(40))) b[i] = char(rnd.bounded(256));
    put(b, 0x8000, "J5E7VM0E65502201");
    put(b, 0x8040, "ca655022.DAT");
    for (QByteArray *d : {&a, &b}) std::fill(d->begin() + 0x10200, d->end(), char(0xFF));

    int pa = 0x10200, pb = 0x10200;
    const auto both = [&](quint16 head, quint16 oa, quint16 ob, bool four) {
        put16(a, pa, head); put16(b, pb, head);
        if (four) { put16(a, pa + 2, oa); put16(b, pb + 2, ob); }
        pa += four ? 4 : 2; pb += four ? 4 : 2;
    };
    for (int f = 0; f < 3000; ++f) {
        const int at = f == 1 ? 0x8831 : f == 2 ? 0x8A10 : f == 3 ? 0x81C1 : f == 4 ? 0x9213 : 0x8060 + int(rnd.bounded(0x4F00));
        for (int k = 0; k < 7; ++k) both(quint16(rnd.bounded(256) << 8 | (rnd.bounded(16) << 4)), 0, 0, false);
        both(0xFCE6, operand(at), operand(moved(at)), true);              // mov r12, #address
        both(0x04DA, quint16(rnd.bounded(65536)), quint16(rnd.bounded(65536)), true);     // calls
        both(0xF8F7, quint16(rnd.bounded(65536)), quint16(rnd.bounded(65536)), true);     // RAM
        if (f % 90 == 0) for (int k = 0; k < 5; ++k) { put16(b, pb, quint16(rnd.bounded(256) << 8 | 0x40)); pb += 2; }
    }
    return {a, b};
}
MapInfo table(const QString &name, int at, int x, int y, int bytes)
{
    MapInfo m;
    m.name = name; m.address = m.rawAddress = uint32_t(at); m.dimensions = {x, y};
    m.dataSize = bytes; m.length = x * y * bytes; m.type = x * y == 1 ? "VALUE" : y == 1 ? "CURVE" : "MAP";
    m.linkConfidence = 100;
    return m;
}
void testMove()
{
    const auto [a, b] = versions();
    MapInfo ign = table("A4FE Ignition", 0xA4FE, 12, 16, 1);
    ign.xAxis.hasPtsAddress = true; ign.xAxis.ptsAddress = 0x8832; ign.xAxis.ptsCount = 6; ign.xAxis.ptsDataSize = 1;
    ign.dimensions = {6, 32};
    const QVector<MapInfo> maps = {table("Vehicle", 0x8000, 8, 1, 1), table("8230 Limit", 0x81C1, 1, 1, 1), ign,
                                   table("Fuel", 0xC600, 8, 8, 2), table("Axis", 0x8A11, 6, 1, 1), table("Serial", 0x3E22, 8, 1, 1)};
    const auto r = Simk4xMover::move(a, maps, b);
    CHECK(r.error.isEmpty() && r.maps.size() == 5 && r.missing == QStringList("Serial"), "move" << r.error << r.maps.size() << r.missing);
    CHECK(r.uncertain.isEmpty(), "certain" << r.uncertain);
    for (int i = 0; i < r.maps.size(); ++i) {
        const int from = int(maps[i].address), want = from < 0x8060 ? from : moved(from);
        CHECK(int(r.maps[i].address) == want && r.maps[i].linkConfidence == 100, r.maps[i].name << Qt::hex << r.maps[i].address << want);
    }
    if (r.maps.size() == 5) {
        CHECK(int(r.maps[2].xAxis.ptsAddress) == moved(0x8832), "axis" << Qt::hex << r.maps[2].xAxis.ptsAddress);
        CHECK(r.maps[1].name == "Limit" && r.maps[2].name == "Ignition" && r.maps[0].name == "Vehicle", "old addresses leave the names");
        CHECK(r.maps[2].description.contains("ca655018") && r.maps[2].description.contains("A4FE"), "origin" << r.maps[2].description);
    }

    // The same ROM: everything stays.
    const auto same = Simk4xMover::move(a, maps, a);
    CHECK(same.maps.size() == 5 && same.uncertain.isEmpty(), "same ROM" << same.uncertain);
    for (int i = 0; i < same.maps.size(); ++i) CHECK(same.maps[i].address == maps[i].address, "same address" << i);

    // Without any related code or data, nothing may be certain.
    QByteArray other = b;
    QRandomGenerator rnd(99);
    for (int i = 0x8060; i < 0xD000; ++i) other[i] = char(rnd.bounded(256));
    for (int i = 0x10200; i < 0x40000; ++i) other[i] = char(rnd.bounded(256));
    const auto none = Simk4xMover::move(a, maps, other);
    for (const MapInfo &m : none.maps) CHECK(m.address < 0x8060 || m.linkConfidence < 60, "unrelated" << m.name << m.linkConfidence);

    CHECK(!Simk4xMover::move(a, maps, QByteArray(0x80000, 'x')).error.isEmpty(), "foreign ROM");
    CHECK(!Simk4xMover::move(a, maps, build({0x100000, 0x90000, 0x97EE0, 0xA0010, 0})).error.isEmpty(), "other layout");
    CHECK(Simk4xMover::versionIn("Hyundai 2.7L Siemens 655022") == "655022" && Simk4xMover::versionIn("CA655018_x") == "655018"
          && Simk4xMover::versionIn("AAAA-20250207-155136").isEmpty() && Simk4xMover::versionIn("1655022").isEmpty(), "versionIn");
}

// ── Maps read from the program code ──────────────────────────────────────────

// Writes a program into a ROM.
struct Assembler {
    QByteArray &d;
    int at;
    void word(quint16 w) { put16(d, at, w); at += 2; }
    void op(quint8 o, quint8 arg) { word(quint16(o | arg << 8)); }
    void op(quint8 o, quint8 arg, quint16 operand) { op(o, arg); word(operand); }
    void point(int reg, int file) { op(0xE6, quint8(0xF0 + reg), operand(file)); }           // MOV Rn, #address
    void input(quint16 variable, int bytes) { op(bytes == 1 ? 0xC2 : 0xF2, 0xFD, variable); }  // … r13, variable
    void call(int file) { op(0xDA, quint8(8 + (file >> 16)), quint16(file)); }
    void ret() { op(0xDB, 0); }
    void jump(int from, quint8 condition, int to) { d[from] = char(condition << 4 | 0xD); d[from + 1] = char((to - from - 2) / 2); }
};

void testMaps()
{
    using Role = Simk4xMaps::Role;
    QByteArray d = build({0x80000, 0x8000, 0xEEE0, 0x10010, 0x80000});
    std::fill(d.begin() + 0x10200, d.end(), char(0xFF));
    const auto put8 = [&](int at, const QVector<int> &v) { d[at] = char(v.size()); for (int i = 0; i < v.size(); ++i) d[at + 1 + i] = char(v[i]); };
    const auto putWords = [&](int at, const QVector<int> &v) { put16(d, at, quint16(v.size())); for (int i = 0; i < v.size(); ++i) put16(d, at + 2 + 2 * i, quint16(v[i])); };
    putWords(0x8800, {700, 1000, 1500, 2000, 3000, 4000, 5000, 6000});      // rpm
    putWords(0x8820, {2359, 4718, 7077, 9436});                              // load
    put8(0x8840, {24, 51, 77, 104, 131, 184});                               // temperature
    put8(0x8850, {24, 37, 51, 64, 77, 91, 117, 144});                        // the same variable
    put8(0x8860, {15, 33, 55});                                              // upper half of the load
    put8(0x8870, {50, 20, 90});                                              // not sorted
    put8(0x8878, {90, 50, 20});                                              // downwards
    put8(0x8880, {11, 13, 17, 23, 29});                                      // says nothing

    // Routines: made up, only their fingerprints matter.
    QVector<Simk4xMaps::Routine> routines;
    Assembler lib{d, 0x40000};
    const auto routine = [&](Role role, int bytes) {
        const int start = lib.at;
        lib.op(0xF0, quint8(0x10 + routines.size()));
        lib.op(0xF2, 0xF4, quint16(0xF000 + routines.size()));
        lib.ret();
        routines.append({lib.at - start, Simk4xMaps::fingerprint(d, start, lib.at - start), role, bytes});
        return start;
    };
    const int rows1 = routine(Role::Rows, 1), rows2 = routine(Role::Rows, 2), columns1 = routine(Role::Columns, 1),
              columns2 = routine(Role::Columns, 2), curve1 = routine(Role::Curve, 1), map1 = routine(Role::Map, 1),
              map2 = routine(Role::Map, 2);
    Assembler c{d, 0x20000};
    c.op(0xE6, 0, 0x22); c.op(0xE6, 2, 0x23);                                // data pages
    const auto axis = [&](int header, quint16 variable, int bytes, int call) { c.point(12, header); c.input(variable, bytes); c.call(call); };
    // a plain map, then a second one with the same axes
    axis(0x8800, 0xF564, 2, rows2); axis(0x8820, 0xF4E8, 2, columns2);
    c.point(12, 0xA000); c.call(map1); c.point(12, 0xC100); c.call(map2); c.ret();
    // two variants, one lookup
    axis(0x8840, 0xC58A, 1, rows1);
    const int branch = c.at; c.word(0); c.point(12, 0xA100);
    const int over = c.at; c.word(0);
    c.jump(branch, 3, c.at); c.point(12, 0xA110);
    c.jump(over, 0, c.at); c.call(curve1); c.ret();
    // the address survives a call in r6, not in r1; a calculated one is unknown
    c.point(6, 0xA200); c.point(1, 0xA280);
    axis(0x8850, 0xC58A, 1, rows1);
    c.op(0xF0, 0xC6); c.call(curve1);
    c.op(0xF0, 0xC1); c.call(curve1);
    c.point(12, 0xA2C0); c.op(0x00, 0xC4); c.call(curve1); c.ret();
    // axes that are or are not usable, an address outside, a loop
    axis(0x8870, 0xC600, 1, rows1); c.point(12, 0xA300); c.call(curve1);
    axis(0x8878, 0xC602, 1, rows1); c.point(12, 0xA310); c.call(curve1);
    const int loop = c.at;
    axis(0x8880, 0xC604, 1, rows1); axis(0x8860, 0xF4E9, 1, columns1); c.point(12, 0xA320); c.call(map1);
    c.op(0xE6, 0xFC, 0x5000); c.call(map1);
    const int back = c.at; c.word(0); c.jump(back, 2, loop); c.ret();
    // paths with different axes meet; most lookups name the right one
    for (int i = 0; i < 2; ++i) { axis(0x8840, 0xC58A, 1, rows1); c.point(12, 0xA400); c.call(curve1); c.ret(); }
    const int skip = c.at; c.word(0); axis(0x8840, 0xC58A, 1, rows1);
    const int join = c.at; c.word(0);
    c.jump(skip, 2, c.at); axis(0x8880, 0xC604, 1, rows1);
    c.jump(join, 0, c.at); c.point(12, 0xA400); c.call(curve1); c.ret();

    const auto maps = Simk4xMaps::find(d, routines);
    const auto at = [&](int address) { for (const auto &m : maps) if (m.address == address) return m; return Simk4xMaps::Map{}; };
    const Simk4xMaps::Axis rpm{0x8802, 8, 2, 0xF564}, load{0x8822, 4, 2, 0xF4E8}, cold{0x8841, 6, 1, 0xC58A};
    CHECK(at(0xA000) == (Simk4xMaps::Map{0xA000, 1, load, rpm}), "map");
    CHECK(at(0xC100) == (Simk4xMaps::Map{0xC100, 2, load, rpm}), "second map on another page");
    CHECK(at(0xA100) == (Simk4xMaps::Map{0xA100, 1, cold, {}}) && at(0xA110) == (Simk4xMaps::Map{0xA110, 1, cold, {}}), "variants");
    CHECK(at(0xA200).columns.count == 8 && !at(0xA280).address && !at(0xA2C0).address, "registers");
    CHECK(!at(0xA300).address && at(0xA310).columns.count == 3, "order of the axis");
    CHECK(at(0xA320).columns.count == 3 && at(0xA320).rows.count == 5, "loop");
    CHECK(at(0xA400).columns == cold, "majority");
    CHECK(maps.size() == 8, "nothing else" << maps.size());
    CHECK(Simk4xMaps::find(d).isEmpty() && ols::MapAutoDetect::scan(d, 0).isEmpty(), "unknown program: no maps rather than wrong ones");

    // The same program, seen from the maps
    using How = Simk4xProgram::How;
    const Simk4xProgram program(d, routines);
    const auto uses = [&](int address) { QVector<How> h; for (const auto &u : program.usesOf(address, 1)) h.append(u.how); return h; };
    CHECK(program.isValid() && uses(0xA000) == QVector<How>{How::Lookup} && uses(0xA400).size() == 3, "who reads a map" << uses(0xA400).size());
    CHECK(program.usesOf(0xA000, 32).size() == 1 && uses(0xA001).isEmpty(), "only from the start");
    CHECK(uses(0x8802).size() == 1 && uses(0xA280) == QVector<How>{How::Number}, "an axis found once for two maps; an address that is lost" << uses(0x8802).size() << uses(0xA280).size());
    const int reader = program.usesOf(0xA000, 1).first().at;
    CHECK(program.line(program.rowAt(reader)).target == map1 && program.lookupAt(reader)->addresses == QVector<int>{0xA000}, "the call itself");
    CHECK(program.isRoutine(map1) && program.callers(map1).contains(reader) && program.routineOf(map1 + 2) == map1, "callers");
    CHECK(program.rows()[program.rowAt(map1)].sure && !program.rows()[program.rowAt(reader)].sure, "called or not");
    CHECK(program.rowAt(0x7FFFE) == -1 && !Simk4xProgram(QByteArray(0x80000, 'x')).isValid(), "nothing there");

    // Units
    const auto unit = [&](const QVector<MapInfo> &defined, const Simk4xMaps::Axis &a) { return Simk4xMaps::Units(d, maps, defined).of(a); };
    CHECK(unit({}, cold).scaling.unit == QString::fromUtf8("°C") && !unit({}, cold).sure, "temperature from round numbers" << unit({}, cold).scaling.unit);
    CHECK(unit({}, rpm).name == "RPM" && !unit({}, at(0xA320).rows).isKnown(), "rpm; nothing for odd numbers");
    MapInfo known = table("Ignition", 0xB000, 4, 8, 1);
    known.xAxis.hasPtsAddress = known.xAxis.hasScaling = true;
    known.xAxis.ptsAddress = 0x8822; known.xAxis.ptsDataSize = 2; known.xAxis.ptsDataType = 3;
    known.xAxis.scaling.type = CompuMethod::Type::Linear; known.xAxis.scaling.linA = 0.02; known.xAxis.scaling.unit = "mg/stroke";
    const auto u = unit({known}, load), upper = unit({known}, at(0xA320).columns);
    CHECK(u.sure && u.scaling.unit == "mg/stroke" && u.scaling.linA == 0.02, "from a definition");
    CHECK(upper.sure && qFuzzyCompare(upper.scaling.linA, 5.12) && upper.scaling.unit == "mg/stroke", "upper half" << upper.scaling.linA);
    const Simk4xMaps::Axis elsewhere{0x9000, 4, 2, 0xF4E8};
    CHECK(unit({known}, elsewhere).scaling.linA == 0.02, "same variable, other axis");
    // Two axes of one variable, defined differently: unknown for all others
    MapInfo a = known, b = known;
    a.xAxis.ptsAddress = 0x8841; b.xAxis.ptsAddress = 0x8851;
    a.xAxis.ptsDataSize = b.xAxis.ptsDataSize = 1; a.xAxis.ptsDataType = b.xAxis.ptsDataType = 1;
    b.xAxis.scaling.linA = 3;
    CHECK(!unit({a, b}, {0x9000, 4, 1, 0xC58A}).isKnown() && unit({a, b}, cold).scaling.linA == 0.02, "contradiction");

    // Definitions that do not match the program
    MapInfo right = table("Right", 0xA000, 4, 8, 1), wrong = right, longer = table("Two in one", 0xA320, 3, 10, 1),
            curve = table("Curve", 0xA100, 1, 6, 1), axisTable = table("Temperature axis", 0x8840, 6, 1, 1);
    const auto point = [](AxisInfo &x, int address, int bytes) {
        x.hasPtsAddress = true; x.ptsAddress = uint32_t(address); x.ptsDataSize = bytes; x.ptsDataType = bytes == 1 ? 1 : 3;
    };
    point(right.xAxis, 0x8822, 2); point(right.yAxis, 0x8802, 2);
    wrong.name = "Wrong"; point(wrong.xAxis, 0x8822, 2); point(wrong.yAxis, 0x8841, 1);
    point(curve.yAxis, 0x8840, 1);
    curve.yAxis.hasScaling = true; curve.yAxis.scaling.unit = "K";
    QVector<MapInfo> defined = {right, wrong, longer, curve, axisTable, table("Elsewhere", 0xB800, 5, 5, 1)};
    const QStringList changed = Simk4xMaps::correct(d, maps, defined);
    CHECK(changed == QStringList({"Temperature axis", "Wrong", "Two in one", "Curve"}), "corrected" << changed);
    CHECK(defined[1].yAxis.ptsAddress == 0x8802 && defined[1].yAxis.ptsDataSize == 2 && defined[1].yAxis.scaling.unit == "1/min", "axis replaced");
    CHECK(defined[2].dimensions.y == 5 && defined[2].length == 15 && defined[2].yAxis.ptsAddress == 0x8881, "size and missing axes");
    CHECK(defined[3].dimensions.y == 6 && defined[3].yAxis.ptsAddress == 0x8841 && defined[3].yAxis.scaling.unit == "K", "off by one keeps the unit");
    CHECK(defined[4].address == 0x8841 && defined[5].address == 0xB800, "axis table");
    CHECK(Simk4xMaps::correct(d, maps, defined).isEmpty(), "nothing left to correct");

    // Any bytes must be survived.
    QRandomGenerator rnd(3);
    for (int round = 0; round < 20; ++round) {
        QByteArray x = d;
        for (int i = 0; i < 4000; ++i) x[int(rnd.bounded(round % 2 ? 0x8060 : 0x20000, 0x20400))] = char(rnd.bounded(256));
        if (round % 5 == 0) for (int i = 0x20000; i < 0x60000; ++i) x[i] = char(rnd.bounded(256));
        for (const auto &m : Simk4xMaps::find(x, routines))
            CHECK(m.address >= 0x8060 && m.address + m.bytes * m.columns.count * qMax(1, m.rows.count) <= 0x10000, "inside the calibration");
        if (round % 4) continue;
        const Simk4xProgram p(x, routines);
        for (int i = 0, end = 0; i < p.rows().size(); ++i) {
            const auto l = p.line(i);
            CHECK(l.at >= end && (l.at < 0x8000 || l.at >= 0x10000), "one after the other");
            end = l.at + l.length;
        }
    }
}

} // namespace

// ── Names from another software version ──────────────────────────────────────

void testNames()
{
    using Names = Simk4xNames;
    using Certainty = Names::Certainty;
    const quint16 rpm = 0xF564, load = 0xF4E8, cold = 0xC58A, throttle = 0xC590, unused = 0xC5FF;
    const auto axis = [](int count, quint16 variable) { return Simk4xMaps::Axis{0x8800, count, 1, variable}; };
    // rows first, as in the names; 0 rows for a curve
    const auto map = [&](int address, int bytes, int columns, quint16 x, int rows = 0, quint16 y = 0) {
        Simk4xMaps::Map m;
        m.address = address; m.bytes = bytes; m.columns = axis(columns, x);
        if (rows) m.rows = axis(rows, y);
        return m;
    };
    const auto name = [](const char *n, int bytes, int columns, int rows = 0) {
        Names::Reference r; r.name = n; r.bytes = bytes; r.columns = columns; r.rows = rows; return r;
    };
    const QVector<Names::Reference> refs = {
        name("IP_CPPWM__N__MAF", 1, 8, 6),      name("IP_FAC_LAM__N__MAF", 1, 10, 6), name("IP_IGAB__N__MAF", 1, 12, 16),
        name("IP_IGA_KNK__N", 1, 8),            name("IP_IGA_TCO__TCO", 1, 8),       name("IP_ISAPWM_DHP__TPS", 1, 6),
        name("IP_ISAPWM_DRI__TCO", 1, 6),       name("IP_LAM_AFS__N", 1, 8),         name("IP_LAM_AFT__N", 1, 8),
        name("IP_MAF_MAX__N__TPS", 2, 6, 6),    name("IP_TI_ADD__TCO", 2, 8)};
    const QVector<Simk4xMaps::Map> maps = {
        map(0xA000, 1, 8, load, 6, rpm),        // 0 CPPWM
        map(0xA040, 1, 5, unused),              // 1 new in this version
        map(0xA050, 1, 12, load, 16, rpm),      // 2 IGAB; FAC_LAM is gone
        map(0xA120, 1, 8, rpm),                 // 3 IGA_KNK
        map(0xA130, 1, 8, cold),                // 4 IGA_TCO: same size, only the variable tells
        map(0xA140, 1, 6, throttle),            // 5 ISAPWM_DHP
        map(0xA150, 1, 9, cold),                // 6 ISAPWM_DRI has grown
        map(0xA160, 1, 8, rpm),                 // 7 LAM_AFS or LAM_AFT ...
        map(0xA170, 1, 8, rpm),                 // 8 ... both there
        map(0xB000, 2, 6, throttle, 6, rpm),    // 9 MAF_MAX
        map(0xB080, 2, 8, cold)};               // 10 TI_ADD
    const auto named = Names::assign(maps, refs);
    const auto of = [&](int m) { for (const auto &n : named) if (n.map == m) return refs[n.reference].name; return QString(); };
    const auto how = [&](int m) { for (const auto &n : named) if (n.map == m) return n.certainty; return Certainty::Group; };
    CHECK(of(0) == "IP_CPPWM__N__MAF" && of(2) == "IP_IGAB__N__MAF" && of(1).isEmpty(), "order and size" << of(0) << of(1) << of(2));
    CHECK(of(3) == "IP_IGA_KNK__N" && of(4) == "IP_IGA_TCO__TCO" && of(5) == "IP_ISAPWM_DHP__TPS", "axes" << of(3) << of(4) << of(5));
    CHECK(of(6) == "IP_ISAPWM_DRI__TCO" && how(6) == Certainty::Resized, "another size" << of(6));
    CHECK(of(7) == "IP_LAM_AFS__N" && of(8) == "IP_LAM_AFT__N" && how(7) == Certainty::Sure, "two alike" << of(7) << of(8));
    CHECK(of(9) == "IP_MAF_MAX__N__TPS" && of(10) == "IP_TI_ADD__TCO", "16 bits" << of(9) << of(10));
    // One of two maps that look the same is gone: which one, nobody can tell.
    auto fewer = maps;
    fewer.removeAt(8);
    for (const auto &n : Names::assign(fewer, refs))
        if (n.map == 7) CHECK(n.certainty == Certainty::Group && n.possible == QStringList({"IP_LAM_AFS__N", "IP_LAM_AFT__N"}), "either" << n.possible);
    CHECK(Names::assign({}, refs).isEmpty() && Names::assign(maps, {}).isEmpty(), "nothing to do");

    MapInfo m = table("IP_IGAB__N__MAF", 0xA050, 12, 16, 1), user = table("My ignition", 0xA050, 12, 16, 1), curve = table("ip_ti_add__tco", 0xB080, 1, 8, 2);
    const auto r = Names::references({curve, m, user});
    CHECK(r.size() == 2 && r[0].name == m.name && r[0].rows == 16 && r[1].name == "IP_TI_ADD__TCO" && r[1].columns == 8 && r[1].rows == 0, "references" << r.size());

    // In words
    CHECK(SiemensNames::words("IP_ISAPWM_DHP_AT__N__TPS") == QStringList({"ISAPWM", "DHP", "AT"})
          && SiemensNames::axes("IP_ISAPWM_DHP_AT__N__TPS") == QStringList({"N", "TPS"}), "parts");
    CHECK(SiemensNames::of(m) == m.name && SiemensNames::of(user).isEmpty(), "own name");
    user.description = "Named after x\nIP_IGAB__N__MAF";
    CHECK(SiemensNames::of(user) == m.name, "name in the description");
    user.description = "IP_IGAB__N__MAF or IP_TI__N";
    CHECK(SiemensNames::of(user).isEmpty(), "two names say nothing");
    const QString text = SiemensNames::explain("IP_ISAPWM_DHP_AT__N__TPS");
    CHECK(!text.isEmpty() && !text.contains("ISAPWM") && !text.contains('_'), "explained" << text);
    CHECK(SiemensNames::group("IP_IGAB__N__MAF") != SiemensNames::group("IP_TI_ADD__TCO"), "folders");
    const auto n32 = SiemensNames::axis("N", 1), coolant = SiemensNames::axis("TCO", 1);
    CHECK(n32.hasScaling && n32.scaling.linA == 32 && n32.scaling.unit == "RPM", "rpm" << n32.scaling.linA);
    CHECK(coolant.hasScaling && coolant.scaling.linA == 0.75 && coolant.scaling.linB == -48, "coolant" << coolant.scaling.linA << coolant.scaling.linB);
    CHECK(SiemensNames::axis("NO_SUCH_THING", 1).name.isEmpty(), "unknown quantity" << SiemensNames::axis("NO_SUCH_THING", 1).name);
    const auto cell = [](const char *n, double factor) {
        CompuMethod c; c.type = CompuMethod::Type::Linear; c.linA = factor; return SiemensNames::cellUnit(n, c);
    };
    CHECK(cell("IP_IGAB__N__MAF", 0.375) == QString::fromUtf8("°CRK") && cell("IP_LAM_MAX__TCO", 0.000587) == "%"
          && cell("IP_FAC_LAM__N", 0.0078125) == QString::fromUtf8("×") && cell("IP_IGAB__N__MAF", 7).isEmpty(), "cells");

    // A map without a name between two that share the start of theirs
    MapInfo open = table("KFC_00A120", 0xA120, 8, 1, 1), after = table("IP_IGA_TCO__TCO", 0xA130, 8, 1, 1), before = table("IP_IGA_KNK__N", 0xA110, 8, 1, 1);
    CHECK(ols::MapAutoDetect::isAutoName(open.name), "found name");
    const auto guesses = MapPurpose::guess(QByteArray(0x10000, 0), {after, open, before}, ByteOrder::LittleEndian, "SIMK4x");
    CHECK(guesses.size() == 1 && guesses.contains(0xA120) && guesses[0xA120].options.size() == 1, "between" << guesses.size());
    CHECK(MapPurpose::guess(QByteArray(0x10000, 0), {open, before}, ByteOrder::LittleEndian, "SIMK4x").isEmpty(), "only one side");
}

static void testFixes()
{
    const auto linear = [](double a, double b, const char *unit) {
        CompuMethod c; c.type = CompuMethod::Type::Linear; c.linA = a; c.linB = b; c.unit = QString::fromUtf8(unit); return c;
    };
    const auto table = [&](const char *name, int columns, int rows, int bytes, const CompuMethod &scaling) {
        MapInfo m;
        m.name = name;
        m.address = m.rawAddress = 0x9000;
        m.dimensions = {columns, rows};
        m.dataSize = bytes;
        m.cellDataType = bytes == 1 ? 1 : 3;
        m.length = columns * rows * bytes;
        m.scaling = scaling;
        m.hasScaling = true;
        return m;
    };
    const auto axis = [](int address, int count, int bytes, const CompuMethod &c, const char *input) {
        AxisInfo a;
        a.hasPtsAddress = true; a.ptsAddress = uint32_t(address); a.ptsCount = count; a.ptsDataSize = bytes; a.ptsDataType = bytes == 1 ? 1 : 3;
        a.scaling = c; a.hasScaling = !c.unit.isEmpty(); a.inputName = QString::fromUtf8(input);
        return a;
    };
    const QString degrees = QString::fromUtf8("°");

    // -2 from a signed byte, 10 cycles instead of 10.0007, a threshold that is not negative
    MapInfo add = table("ID_TPS_GRD_ADD_PUR_AT__TCO", 6, 1, 1, linear(23.5276, -1500, "°/s")),
            cycles = table("ID_CYCNR_IS__N", 4, 1, 1, linear(0.0398431, 0.04, "")),
            rough = table("IP_THD_ER_AT__N__MAF", 6, 10, 2, linear(-0.999969, -1, "")),
            fan = table("Radiator Fan Duty Cycle Map", 6, 10, 2, {}),
            limit = table("IP_LAM_MIN__TCO", 6, 1, 2, linear(0.000953674, -31.25, "%")),
            dashpot = table("IP_ISAPWM_DHP__N__TPS", 5, 7, 1, linear(0.390625, 0, "PWM percent")),
            mine = table("ID_CYCNR_IS_MINE__N", 4, 1, 1, linear(3, 0.04, "x")),
            own = table("Fan", 6, 10, 2, {}),
            speed = table("IP_TPS_CYCNR_AE__N_32__TPS_GRD", 6, 6, 1, linear(0.996078, 1, ""));
    speed.xAxis = axis(0x8c00, 6, 1, linear(11.7176, 0, "°/s"), "TPS_GRD");
    dashpot.xAxis = axis(0x8b05, 5, 1, linear(0.390625, 0, "%"), "%");
    dashpot.yAxis = axis(0x8afd, 7, 1, linear(32, 0, "RPM"), "RPM");
    MapInfo level = table("ID_TCO_LAM_MIN__TCO_ST", 6, 1, 1, linear(0.75, -48, "°C")), start = level;
    level.xAxis = axis(0x8f70, 6, 2, {}, "TCO_ST");
    start.xAxis = axis(0x8f70, 6, 1, linear(0.75, -48, "°C"), "TCO_ST");
    MapInfo hot = table("Launch Control Enable 1", 1, 1, 1, {}), time = table("Launch Control Enable 2", 1, 2, 1, {});
    time.cellBigEndian = true;
    QVector<MapInfo> maps{add, cycles, rough, fan, limit, dashpot, mine, own, level, start, speed, hot, time};
    const QStringList fixed = Simk4xFixes::apply(maps);
    CHECK(fixed.size() == 11, "corrected" << fixed);
    CHECK(maps[0].dataSigned && maps[0].scaling.toPhysical(0) == 0 && std::fabs(maps[0].scaling.toPhysical(-2) + 23.4352) < 1e-6, "signed");
    CHECK(std::fabs(maps[1].scaling.toPhysical(250) - 10) < 1e-9, "cycles" << maps[1].scaling.toPhysical(250));
    CHECK(maps[2].scaling.toPhysical(5600) == 5600, "threshold" << maps[2].scaling.toPhysical(5600));
    CHECK(maps[3].name == "IP_THD_ER__N__MAF" && !maps[3].description.isEmpty() && SiemensNames::of(maps[3]) == maps[3].name, "not a fan" << maps[3].name);
    CHECK(std::fabs(maps[4].scaling.toPhysical(32768)) < 1e-9 && std::fabs(maps[4].scaling.toPhysical(19661) + 20) < 0.01, "limits" << maps[4].scaling.toPhysical(19661));
    CHECK(maps[5].xAxis.scaling.unit == degrees && maps[5].xAxis.scaling.toPhysical(128) == 60 && maps[5].scaling.unit == "%", "throttle" << maps[5].xAxis.scaling.unit);
    CHECK(maps[5].xAxis.inputName != "%" && maps[5].yAxis.inputName != "RPM" && maps[5].yAxis.scaling.linA == 32, "axis names" << maps[5].xAxis.inputName);
    CHECK(maps[6].scaling.linA == 3 && maps[6].scaling.unit == "x" && maps[7].name == "Fan", "own ones stay");
    CHECK(maps[8].name != start.name && maps[8].xAxis.scaling.unit == "%" && maps[9].name == start.name, "fuel level" << maps[8].name);
    CHECK(maps[10].xAxis.scaling.unit == QString::fromUtf8("°/s") && maps[10].scaling.toPhysical(39) == 39, "throttle speed" << maps[10].xAxis.scaling.unit);
    for (const MapInfo &m : maps) CHECK(m.address == 0x9000 && m.length == m.dimensions.x * m.dimensions.y * m.dataSize, "place of" << m.name);
    CHECK(maps[11].name == "C_TCO_N_MAX_FCUT" && maps[11].scaling.toPhysical(177) == 84.75 && maps[11].scaling.unit == QString::fromUtf8("°C"), "a temperature" << maps[11].name);
    CHECK(maps[12].name == "C_T_N_MAX_FCUT" && maps[12].dataSize == 2 && maps[12].dimensions.x == 1 && maps[12].dimensions.y == 1 && !maps[12].cellBigEndian, "one time" << maps[12].name);
    CHECK(maps[12].description.contains("Launch Control Enable 2") && !SiemensNames::purpose(maps[12], "zh").text.isEmpty(), "old name");
    CHECK(Simk4xFixes::apply(maps).isEmpty(), "twice changes nothing");

    // Counts up, unlike the other shares; projects have it with the name of those.
    QVector<MapInfo> shares{table("IP_FAC_TQI_REAC_LGRD_CYCNR__CYC_REAC", 6, 1, 1, {}), table("IP_TI_FAC_1_AE_RST__CYC", 6, 1, 1, {})};
    shares[0].xAxis = axis(0x8A00, 6, 1, {}, "Share still to go");
    shares[1].xAxis = axis(0x8A06, 6, 1, {}, "");
    Simk4xFixes::apply(shares);
    CHECK(shares[0].xAxis.inputName == "Share already done" && shares[1].xAxis.inputName == "Share still to go", "share" << shares[0].xAxis.inputName << shares[1].xAxis.inputName);
    CHECK(Simk4xFixes::apply(shares).isEmpty(), "share twice");

    // What they are for
    const auto automatic = SiemensNames::purpose(rough, "zh"), manual = SiemensNames::purpose(maps[3], "zh");
    CHECK(!automatic.title.isEmpty() && automatic.title != manual.title && automatic.text.left(10) == manual.text.left(10), "gearboxes" << automatic.title << manual.title);
    CHECK(!SiemensNames::purpose(table("RPM Hard Limit", 1, 1, 1, {}), "zh").text.isEmpty(), "own name");
    CHECK(!SiemensNames::purpose(maps[8], "zh").text.isEmpty() && SiemensNames::purpose(maps[8], "zh").title != SiemensNames::purpose(limit, "zh").title, "renamed");
    CHECK(SiemensNames::purpose(own, "zh").title.isEmpty() && SiemensNames::purpose(rough, "xx").title.isEmpty() && SiemensNames::purpose(rough).title.isEmpty(), "no text");
    QFile f(":/maps_zh.tsv");
    CHECK(f.open(QIODevice::ReadOnly), "texts");
    QSet<QString> seen;
    const auto lines = QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        if (line.startsWith('#')) continue;
        const QStringList fields = line.split('\t');
        CHECK(fields.size() == 3 && !fields[1].isEmpty() && !fields[2].isEmpty() && !seen.contains(fields[0]), "line" << line);
        seen.insert(fields[0]);
    }
    for (const QString &key : std::as_const(seen)) if (key.startsWith('=')) CHECK(seen.contains(key.mid(1)), "text for" << key);
}

static void testKnown()
{
    const auto axis = [](int address, int count, int bytes) { return Simk4xMaps::Axis{address, count, bytes, 0xC58A}; };
    Simk4xMaps::Map curve, map, other;
    curve.address = 0x9000; curve.bytes = 1; curve.columns = axis(0x8800, 6, 1);
    map.address = 0x9100; map.bytes = 2; map.columns = axis(0x8810, 4, 2); map.rows = axis(0x8820, 3, 1);
    other.address = 0x9200; other.bytes = 1; other.columns = axis(0x8800, 6, 1);
    const QString text = QString::fromUtf8("# comment\n"
        "9000\t6x1\t1\tIP_TEG__TCO\t\tTCO\t0.5\t-10\t°C\t\tsame\t\tWrong|Also wrong\n"
        "9100\t4x3\t2\tIP_… 9100\tN\tTEG_DYN;0.0625;0;°C\t1\t0\t\ts\tread\tLSH\t\n"
        "9200\t5x1\t1\tIP_OTHER_SIZE\t\tTCO\t1\t0\t\t\tread\t\t\n"
        "9300\t6x1\t1\tIP_NOT_THERE\t\tTCO\t1\t0\t\t\tread\t\t\n");
    QVector<MapInfo> maps;
    CHECK(Simk4xKnown::apply(text, {curve, map, other}, maps) == QStringList({"IP_TEG__TCO", QString::fromUtf8("IP_… 9100")}) && maps.size() == 2, "added" << maps.size());
    if (maps.size() != 2) return;
    CHECK(maps[0].address == 0x9000 && maps[0].length == 6 && maps[0].dataSize == 1 && maps[0].dimensions.x == 6 && maps[0].dimensions.y == 1, "curve");
    CHECK(maps[0].scaling.toPhysical(100) == 40 && maps[0].xAxis.scaling.toPhysical(64) == 0 && maps[0].xAxis.ptsAddress == 0x8800, "scalings");
    CHECK(maps[1].length == 24 && maps[1].dataSigned && !maps[1].hasScaling && maps[1].yAxis.scaling.linA == 32 && maps[1].yAxis.ptsAddress == 0x8820
          && maps[1].xAxis.scaling.toPhysical(160) == 10 && maps[1].xAxis.ptsDataSize == 2 && maps[1].folderPath == SiemensNames::group("IP_LSH"), "map");
    CHECK(Simk4xKnown::apply(text, {curve, map, other}, maps).isEmpty() && maps.size() == 2, "twice changes nothing");
    // The name of the user stays, a wrong one goes, and with it its scaling.
    maps[0].name = "My map";
    maps[0].scaling.linA = 7;
    CHECK(Simk4xKnown::apply(text, {curve, map}, maps).isEmpty() && maps[0].name == "My map" && maps[0].scaling.linA == 7, "own one");
    maps[0].name = "Also wrong";
    maps[0].userNotes = "note";
    CHECK(Simk4xKnown::apply(text, {curve, map}, maps).size() == 1 && maps.size() == 2 && maps[0].name == "IP_TEG__TCO" && maps[0].scaling.linA == 0.5
          && maps[0].userNotes == "note" && maps[0].description.contains("Also wrong") && SiemensNames::of(maps[0]) == maps[0].name, "renamed" << maps[0].name);
    CHECK(Simk4xKnown::apply(QByteArray(0x80000, 0), maps).isEmpty(), "another ECU");

    QFile f(":/simk4x_ca655018.tsv");
    CHECK(f.open(QIODevice::ReadOnly), "table");
    int last = 0;
    QSet<QString> names;
    const auto lines = QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        if (line.startsWith('#')) continue;
        const QStringList v = line.split('\t');
        CHECK(v.size() == 13, "fields" << line);
        if (v.size() != 13) continue;
        const int at = v[0].toInt(nullptr, 16);
        CHECK(at > last && !names.contains(v[3]) && (v[2] == "1" || v[2] == "2") && v[6].toDouble() != 0, "line" << line);
        CHECK(v[10] == "same" || v[10] == "shared" || v[10] == "read", "why" << v[10]);
        MapInfo m;
        m.name = v[3];
        CHECK(!SiemensNames::purpose(m, "zh").text.isEmpty(), "no text for" << m.name);
        CHECK(!v[12].split('|').contains(m.name), "wrong and right" << m.name);
        last = at;
        names.insert(v[3]);
    }
    CHECK(names.size() > 100, "maps" << names.size());
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    ChecksumManager *cm = ChecksumManager::instance();

    const Shape shapes[] = {{0x80000, 0x8000, 0xEEE0, 0x10010, 0x80000}, {0x80000, 0x8000, 0xDEE0, 0x10010, 0x80000},
                            {0x80000, 0x10000, 0x17EE0, 0x20010, 0x80000}, {0x40000, 0x8000, 0xFEE0, 0x10010, 0x40000},
                            {0x100000, 0x90000, 0x97EE0, 0xA0010, 0}};
    for (const Shape &s : shapes) {
        const QByteArray good = build(s);
        const auto info = Simk4x::identify(good);
        CHECK(info.ok && info.software == "ca655018" && info.vehicle == "X1C7VT0A" && info.program == "KR77035140"
              && info.calibration == s.cal, "identify" << info.software << info.vehicle << info.program);
        const auto e = detectECU(good);
        CHECK(e.family == "SIMK4x" && e.byteOrder == ByteOrder::LittleEndian && e.baseAddr == 0 && e.confident, "detectECU");

        QString msg;
        const auto dll = cm->autoDetect(good, "EDC16");
        CHECK(dll.description.contains("SIMK4x") && dll.hasNative, "algorithm" << dll.description);
        CHECK(cm->verify(good, dll, msg) == ChecksumResult::OK, "valid as built" << msg);

        QByteArray tuned = good;
        tuned[s.cal + 0x2466] = char(tuned[s.cal + 0x2466] + 1);
        CHECK(cm->verify(tuned, dll, msg) == ChecksumResult::Mismatch && msg.contains("should be"), "edit is noticed" << msg);
        QByteArray fixed = tuned;
        CHECK(cm->correct(fixed, dll, msg) == ChecksumResult::OK && cm->verify(fixed, dll, msg) == ChecksumResult::OK, "corrected" << msg);
        int changed = 0;
        for (int i = 0; i < fixed.size(); ++i) changed += fixed[i] != tuned[i] && (i < s.calTable || i > s.calTable + 1);
        CHECK(changed == 0 && fixed.size() == tuned.size(), "only the checksum was written");
        QByteArray undone = fixed;
        undone[s.cal + 0x2466] = good[s.cal + 0x2466];
        CHECK(Simk4x::correct(undone) && undone == good, "undoing the edit gives the original");

        QByteArray code = good;
        code[s.progTable + 0x4000] = char(code[s.progTable + 0x4000] ^ 0x55);
        CHECK(Simk4x::verify(code) == Simk4x::Status::Mismatch && Simk4x::correct(code)
              && Simk4x::verify(code) == Simk4x::Status::OK, "program code");

        // Both wrong: nothing proves the algorithm, so nothing is written.
        QByteArray both = tuned;
        both[s.progTable + 0x4000] = char(both[s.progTable + 0x4000] ^ 0x55);
        const QByteArray before = both;
        CHECK(cm->correct(both, dll, msg) == ChecksumResult::Error && both == before && !msg.isEmpty(), "refuses to guess");
    }

    // Damaged or foreign files
    QByteArray d = build(shapes[0]);
    CHECK(!Simk4x::identify({}).ok && !Simk4x::identify(d.first(0x8010)).ok, "short");
    CHECK(!Simk4x::identify(QByteArray(0x80000, 'x')).ok, "foreign");
    CHECK(detectECU(QByteArray(0x80000, 'x')).family != "SIMK4x", "foreign, detectECU");
    QByteArray t = d;
    put(t, 0x8008, "655019");
    CHECK(!Simk4x::identify(t).ok, "versions disagree");
    for (const auto &[at, value] : {std::pair{0xEEE2, 0x00}, {0xEEE2, 0xFF}, {0xEEE7, 0x7F}, {0xEEFE, 0x00}, {0x10012, 0x40}}) {
        t = d;
        t[at] = char(value);
        const QByteArray before = t;
        CHECK(Simk4x::identify(t).ok && Simk4x::verify(t) == Simk4x::Status::Unknown && !Simk4x::correct(t) && t == before,
              "damaged table" << Qt::hex << at);
    }

    // XDF: an axis that is a link takes values, type and unit from its table
    const auto res = xdf::importFromXml(R"(<XDFFORMAT version="1.80"><XDFHEADER><deftitle> Car 655022 </deftitle><BASEOFFSET offset="16" subtract="0" /></XDFHEADER>
<XDFTABLE uniqueid="0x87D"><title>Ignition</title>
 <XDFAXIS id="x"><EMBEDDEDDATA mmedaddress="0x40" mmedelementsizebits="8" /><units>mg/stroke</units><indexcount>3</indexcount>
  <embedinfo type="3" linkobjid="0x137E" /><MATH equation="X" /></XDFAXIS>
 <XDFAXIS id="y"><indexcount>2</indexcount><embedinfo type="3" linkobjid="0xBAD" /><LABEL index="0" value="5" /><LABEL index="1" value="6" /><MATH equation="X" /></XDFAXIS>
 <XDFAXIS id="z"><EMBEDDEDDATA mmedaddress="0x100" mmedelementsizebits="8" mmedrowcount="2" mmedcolcount="3" /><MATH equation="X" /></XDFAXIS>
</XDFTABLE>
<XDFTABLE uniqueid="0x137e"><title>load axis</title>
 <XDFAXIS id="z"><EMBEDDEDDATA mmedtypeflags="0x02" mmedaddress="0x40" mmedelementsizebits="16" mmedrowcount="4" /><MATH equation="0.5*X" /></XDFAXIS>
</XDFTABLE>
<XDFTABLE uniqueid="0x2"><title>Too long</title>
 <XDFAXIS id="x"><EMBEDDEDDATA mmedaddress="0x44" mmedelementsizebits="8" /><indexcount>9</indexcount><embedinfo type="3" linkobjid="0x137E" /></XDFAXIS>
 <XDFAXIS id="z"><EMBEDDEDDATA mmedaddress="0x120" mmedelementsizebits="8" mmedrowcount="1" mmedcolcount="9" /></XDFAXIS>
</XDFTABLE></XDFFORMAT>)");
    CHECK(res.maps.size() == 3 && res.warnings.size() == 2, "imported" << res.maps.size() << res.warnings << res.error);
    CHECK(res.title == "Car 655022", "title" << res.title);
    if (res.maps.size() == 3) {
        const AxisInfo &x = res.maps[0].xAxis, &y = res.maps[0].yAxis;
        CHECK(x.hasPtsAddress && x.ptsAddress == 0x50 && x.ptsCount == 3 && x.ptsDataSize == 2 && !x.ptsBigEndian
              && x.ptsDataType == 3, "linked type");
        CHECK(x.hasScaling && x.scaling.linA == 0.5 && x.scaling.unit == "mg/stroke" && x.inputName == "mg/stroke", "linked scale");
        CHECK(!y.hasPtsAddress && y.fixedValues == QVector<double>({5, 6}), "missing table: the axis keeps its own data");
        CHECK(res.maps[2].xAxis.ptsAddress == 0x54 && res.maps[2].xAxis.ptsDataSize == 1, "short table: the same");
    }
    testMove();
    testMaps();
    testNames();
    testFixes();
    testKnown();
    return finish();
}
