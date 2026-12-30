/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "checksummanager.h"
#include "ecu/Simk4x.h"
#include "ecu/Simk4xMaps.h"
#include "ecu/Simk4xMover.h"
#include "io/ols/MapAutoDetect.h"
#include "ecudetector.h"
#include "io/XdfIo.h"
#include <QCoreApplication>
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
    }
}

} // namespace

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
    return finish();
}
