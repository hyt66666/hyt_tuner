/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "deflib/DefLibrary.h"
#include "io/ols/MapAutoDetect.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QRandomGenerator>
#include <QTemporaryDir>

namespace {

// One firmware family: code, maps with inline axes, maps on shared axes and
// single values.  `version` moves code around and retunes some of the maps.
struct Firmware {
    QByteArray rom;
    QVector<MapInfo> maps;
    int retuned = 0;
};

Firmware build(quint32 family, int version, int groups = 150)
{
    Firmware f;
    QRandomGenerator rnd(family), other(family * 1000 + version);
    auto word = [&](int v) { f.rom += char(v >> 8); f.rom += char(v); };
    auto code = [&](QRandomGenerator &g, int n) { for (; n > 0; --n) word(g.bounded(65536)); };
    auto axis = [&](int n, int lo, int step) {
        AxisInfo a = axisAt(uint32_t(f.rom.size()), n, 0.25);
        for (int i = 0; i < n; ++i) { word(lo); lo += 1 + rnd.bounded(step); }
        return a;
    };
    for (int g = 0; g < groups; ++g) {
        code(rnd, 20 + rnd.bounded(200));
        if (version && g % 10 == 3) code(other, 1 + other.bounded(40));       // inserted code
        const int nx = 6 + rnd.bounded(11), ny = 5 + rnd.bounded(12);
        const AxisInfo sharedX = axis(nx, rnd.bounded(500), 900);
        for (int k = 0; k < 4; ++k) {
            const bool own = k < 2;
            const uint32_t begin = uint32_t(f.rom.size());
            AxisInfo x = sharedX, y;
            if (own) { word(nx); word(ny); x = axis(nx, rnd.bounded(500), 900); }
            y = axis(ny, rnd.bounded(100), 1500);
            MapInfo m = mapAt(QStringLiteral("KF%1_%2").arg(g).arg(k), uint32_t(f.rom.size()), nx, ny, 0.1);
            if (own) { m.mapDataOffset = m.address - begin; m.address = begin; m.length += int(m.mapDataOffset); }
            m.xAxis = x;
            m.yAxis = y;
            m.scaling.unit = "mg";
            m.description = QStringLiteral("map %1").arg(g);
            const bool retune = version && (g * 4 + k) % 7 == 2;
            f.retuned += retune;
            const double a = 2000 + rnd.bounded(20000), bx = rnd.bounded(9000), by = rnd.bounded(9000);
            for (int c = 0; c < nx; ++c)
                for (int r = 0; r < ny; ++r) {
                    const double v = a + bx * c / nx + by * std::sin(r * 0.4) + rnd.bounded(200);
                    word(int(retune ? v * 1.08 + 40 : v));
                }
            m.columnMajor = true;
            f.maps << m;
        }
        MapInfo value = mapAt(QStringLiteral("V%1").arg(g), uint32_t(f.rom.size()), 1, 1, 0.5);
        word(rnd.bounded(4000));
        f.maps << value;
    }
    code(rnd, 500);
    return f;
}

DefLibrary::Source source(const Firmware &f, const QString &label)
{
    DefLibrary::Source s;
    s.label = label;
    s.ecu = "EDC16";
    s.rom = f.rom;
    s.maps = f.maps;
    return s;
}

// How many matches are right, wrong, and right with both axes?
struct Tally { int certain = 0, wrong = 0, axes = 0, right = 0; };
Tally check(const DefLibrary::MatchResult &r, const Firmware &target)
{
    QHash<QString, const MapInfo *> truth;
    for (const MapInfo &m : target.maps) truth.insert(m.name, &m);
    Tally t;
    for (const auto &h : r.maps) {
        const MapInfo *m = truth.value(h.map.name);
        const bool ok = m && m->cellDataStart() == h.map.cellDataStart();
        t.right += ok;
        if (h.score < DefLibrary::kSafeScore) continue;
        ++t.certain;
        t.wrong += !ok;
        if (ok) t.axes += m->xAxis.ptsAddress == h.map.xAxis.ptsAddress
                       && m->yAxis.ptsAddress == h.map.yAxis.ptsAddress;
    }
    return t;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    const Firmware a = build(1, 0), a2 = build(1, 1), a3 = build(1, 2), b = build(2, 0);

    // Empty library
    DefLibrary lib(dir.filePath("lib"));
    CHECK(lib.entries().isEmpty() && lib.match(a.rom, 0).maps.isEmpty(), "empty library");

    CHECK(lib.add(source(a, "A")) == DefLibrary::Added::New, "first entry");
    CHECK(lib.add(source(a, "A")) == DefLibrary::Added::Unchanged, "same again");
    CHECK(DefLibrary(dir.filePath("lib")).add(source(a, "A")) == DefLibrary::Added::Unchanged, "same after a restart");
    {
        const auto list = lib.entries();
        CHECK(list.size() == 1 && list[0].label == "A" && list[0].maps == a.maps.size(), "entry is listed");
    }

    // The very same ROM, some of it tuned
    {
        QByteArray tuned = a.rom;
        for (int i = 0; i < a.maps.size(); i += 40)
            if (a.maps[i].dimensions.x > 1)
                for (int c = 0; c < a.maps[i].dimensions.x; ++c)
                    put(tuned, a.maps[i], 1, c, get(tuned, a.maps[i], 1, c) * 1.1);
        const auto r = lib.match(tuned, 0x80000000);
        const Tally t = check(r, a);
        qInfo() << "same ROM, tuned:" << t.certain << "certain of" << a.maps.size() << "wrong" << t.wrong << "axes" << t.axes;
        CHECK(t.certain > 0.97 * a.maps.size() && t.wrong == 0 && t.axes == t.certain, "same ROM");
        CHECK(r.from == QStringList{"A"}, "says where it comes from");
        const MapInfo &m = r.maps[0].map;
        CHECK(m.rawAddress == m.address + 0x80000000 && m.scaling.unit == "mg" && m.hasScaling, "unit and address");
        // Must read correctly whatever byte order the project has.
        CHECK(near(get(tuned, m, 0, 1, ByteOrder::LittleEndian), get(tuned, a.maps[0], 0, 1)), "keeps its byte order");
        CHECK(mapgrid::axisValues(tuned, m.xAxis, m.dimensions.x, ByteOrder::LittleEndian)
              == mapgrid::axisValues(tuned, a.maps[0].xAxis, m.dimensions.x, ByteOrder::BigEndian), "axis too");
    }

    // The very same file
    {
        const Tally t = check(lib.match(a.rom, 0), a);
        CHECK(t.certain == a.maps.size() && t.wrong == 0 && t.axes == t.certain, "same file: everything is certain");
    }

    // Another software version: moved, 1 in 7 maps retuned
    {
        QElapsedTimer clock; clock.start();
        const auto r = lib.match(a2.rom, 0);
        const Tally t = check(r, a2);
        qInfo() << "other version:" << t.right << "right," << t.certain << "certain of" << a2.maps.size()
                << "(" << a2.retuned << "retuned), wrong" << t.wrong << "axes" << t.axes << clock.elapsed() << "ms";
        CHECK(t.certain > 0.9 * a2.maps.size(), "other version: certain" << t.certain);
        CHECK(t.wrong == 0, "other version: wrong" << t.wrong);
        CHECK(t.axes > 0.98 * t.certain, "other version: axes" << t.axes);
        bool noted = true;
        for (const auto &h : r.maps) if (h.score < 90 && h.notes.isEmpty() && h.score != 85) noted = false;
        CHECK(noted, "uncertain maps say why");
    }

    // Unrelated firmware and noise
    CHECK(lib.match(b.rom, 0).maps.isEmpty(), "unrelated firmware matches nothing");
    {
        QByteArray noise(300000, '\0');
        QRandomGenerator rnd(5);
        for (char &c : noise) c = char(rnd.bounded(256));
        CHECK(lib.match(noise, 0).maps.isEmpty(), "noise matches nothing");
        CHECK(lib.match(QByteArray(300000, char(0xff)), 0).maps.isEmpty(), "blank ROM matches nothing");
        CHECK(lib.match(QByteArray("abc"), 0).maps.isEmpty(), "tiny file");
    }

    // The closest relative wins, others fill the gaps
    {
        Firmware half = a3;
        half.maps = half.maps.first(half.maps.size() / 2);
        CHECK(lib.add(source(half, "A v2, half")) == DefLibrary::Added::New, "second entry");
        CHECK(lib.add(source(b, "B")) == DefLibrary::Added::New, "third entry");
        const auto r = lib.match(a3.rom, 0);
        const Tally t = check(r, a3);
        QSet<uint32_t> cells;
        for (const auto &h : r.maps) cells.insert(h.map.cellDataStart());
        qInfo() << "two sources:" << t.certain << "of" << a3.maps.size() << "wrong" << t.wrong << r.from;
        CHECK(r.from.size() == 2 && !r.from.contains("B"), "both relatives are used");
        CHECK(cells.size() == r.maps.size(), "every place is used once");
        CHECK(t.wrong == 0 && t.certain > 0.9 * a3.maps.size(), "combined result");
    }

    // Definitions of one ROM from several files are merged
    {
        DefLibrary m(dir.filePath("merge"));
        Firmware first = a, second = a;
        first.maps = a.maps.first(20);
        second.maps = a.maps.mid(15, 20);
        for (MapInfo &x : second.maps) x.name.prepend("new_");
        m.add(source(first, "one"));
        CHECK(m.add(source(second, "two")) == DefLibrary::Added::Updated, "updated");
        const auto list = m.entries();
        CHECK(list.size() == 1 && list[0].maps == 35 && list[0].label == "two", "merged" << list[0].maps);
        int renamed = 0;
        for (const auto &h : m.match(a.rom, 0).maps) renamed += h.map.name.startsWith("new_");
        CHECK(renamed == 20, "the newer definition wins" << renamed);
        CHECK(m.remove(list[0].id) && m.entries().isEmpty(), "removed");
        CHECK(m.add(source(first, "one")) == DefLibrary::Added::New, "can be added again");
    }

    // Only real definitions are kept
    {
        DefLibrary m(dir.filePath("filter"));
        Firmware x = a;
        x.maps = a.maps.first(6);
        x.maps[0].name = "KFR_001A30";
        x.maps[1].name = "  ";
        x.maps[2].linkConfidence = 85;
        x.maps[3].linkConfidence = 100;
        x.maps[4].address = uint32_t(x.rom.size());
        m.add(source(x, "x"));
        CHECK(m.entries().value(0).maps == 3, "scan names, unnamed and broken maps are left out" << m.entries().value(0).maps);
        x.maps = {x.maps[0], x.maps[2]};
        CHECK(m.add(source(x, "x")) == DefLibrary::Added::NothingUseful, "nothing useful");
        CHECK(m.add({}) == DefLibrary::Added::NothingUseful, "no ROM");
    }

    // The same software version: everything is at its place, also what is unsure
    {
        const auto numbered = [](QByteArray rom, const char *number) {
            rom.resize(0x80000, char(0xFF));
            rom.replace(0x8000, 14, QByteArray("X1C7VT0A") + number);
            rom.replace(0x8040, 12, QByteArray("ca") + number + ".DAT");
            return rom;
        };
        Firmware x = build(1, 0, 60), next = build(1, 1, 60), alien = build(3, 0, 60);
        x.maps.removeIf([](const MapInfo &m) { return m.address < 0x8100 && m.address + uint32_t(m.length) > 0x7F00; });
        x.rom = numbered(x.rom, "655018");
        int unsure = 0;
        for (int i = 0; i < x.maps.size(); i += 5, ++unsure) x.maps[i].linkConfidence = 65;
        MapInfo twin = x.maps[1], lost = x.maps[2];
        twin.name = "In other units"; twin.scaling.linA = 0.2;
        lost.name = "Not found"; lost.linkConfidence = 40;
        x.maps << twin;
        DefLibrary::Source s = source(x, "X");
        s.software = "CA655018"; s.path = "/x.rx14proj";
        s.maps << lost;
        DefLibrary m(dir.filePath("version"));
        CHECK(m.add(s) == DefLibrary::Added::New && m.add(s) == DefLibrary::Added::Unchanged
              && DefLibrary(dir.filePath("version")).add(s) == DefLibrary::Added::Unchanged, "added once");
        CHECK(m.entries()[0].maps == x.maps.size(), "unsure ones are counted" << m.entries()[0].maps << x.maps.size());

        QByteArray tuned = x.rom;
        for (int i = 2; i < x.maps.size(); i += 4) for (int c = 0; c < x.maps[i].dimensions.x; ++c) put(tuned, x.maps[i], 0, c, 77);
        for (const QByteArray &rom : {x.rom, tuned}) {
            const auto r = m.match(rom, 0x1000);
            int marked = 0, moved = 0;
            for (const auto &h : r.maps) {
                marked += h.score == 65 && h.map.linkConfidence == 65 && !h.notes.isEmpty();
                moved += !h.inPlace || h.map.rawAddress != h.map.address + 0x1000;
            }
            CHECK(r.maps.size() == x.maps.size() && marked == unsure && moved == 0, "all of them" << r.maps.size() << x.maps.size() << marked << unsure << moved);
            QVector<MapInfo> maps;
            CHECK(DefLibrary::apply(r.maps, maps) == x.maps.size() && DefLibrary::apply(r.maps, maps) == 0 && DefLibrary::news(r.maps, maps).isEmpty(), "applied" << maps.size());
            maps = {mapAt(QStringLiteral("KFR_%1").arg(twin.cellDataStart(), 6, 16, QLatin1Char('0')).toUpper(), twin.cellDataStart(), twin.dimensions.x, twin.dimensions.y)};
            CHECK(DefLibrary::apply(r.maps, maps) == x.maps.size() && maps.size() == x.maps.size(), "both units replace a scan result" << maps.size());
        }
        // Not in other versions, nor if only the number is the same
        const auto other = m.match(numbered(next.rom, "655019"), 0);
        int spread = 0;
        for (const auto &h : other.maps) for (const MapInfo &u : std::as_const(x.maps)) spread += u.linkConfidence == 65 && u.name == h.map.name;
        CHECK(!other.maps.isEmpty() && spread == 0 && !other.maps[0].inPlace, "unsure ones do not spread" << other.maps.size() << spread);
        CHECK(m.match(numbered(alien.rom, "655018"), 0).maps.isEmpty(), "same number, other firmware");

        // Unsure names of another file do not push out certain ones, those of the same file do
        DefLibrary::Source guess = s;
        guess.maps = {x.maps[1], x.maps[3]};
        guess.maps[0].name = "Guess"; guess.maps[0].linkConfidence = 60;
        const auto names = [&] { QStringList n; for (const auto &h : m.match(x.rom, 0).maps) n << h.map.name; return n; };
        guess.path = "/y.rx14proj";
        m.add(guess);
        CHECK(!names().contains("Guess") && names().contains(x.maps[1].name) && names().size() == x.maps.size(), "certain name stays" << names().size());
        guess.path = "/z.rx14proj"; guess.maps[0].linkConfidence = 0; m.add(guess);
        CHECK(names().contains("Guess") && !names().contains(x.maps[1].name), "certain name replaces");
        guess.maps[0].name = "Second thought"; guess.maps[0].linkConfidence = 60; m.add(guess);
        CHECK(names().contains("Second thought") && !names().contains("Guess"), "same file changed its mind");
    }

    // The firmware itself is not stored
    {
        QFile f(dir.filePath("lib") + '/' + lib.entries().last().id + ".rxdef");
        CHECK(f.open(QFile::ReadOnly), "library file");
        CHECK(f.size() < a.rom.size(), "smaller than the ROM");
#ifndef Q_OS_WIN                                     // the user folder protects it there
        CHECK(!(f.permissions() & (QFile::ReadOther | QFile::ReadGroup)), "private file");
#endif
        QByteArray secret = a.rom;
        const int end = int(a.maps.last().cellDataStart()) + 2;      // code behind the last map
        for (int i = end; i < secret.size(); ++i) secret[i] = char(~secret[i]);
        DefLibrary p(dir.filePath("p1")), q(dir.filePath("p2"));
        Firmware s = a; s.rom = secret;
        p.add(source(a, "same")); q.add(source(s, "same"));
        QFile fp(dir.filePath("p1") + '/' + p.entries()[0].id + ".rxdef"), fq(dir.filePath("p2") + '/' + q.entries()[0].id + ".rxdef");
        CHECK(fp.open(QFile::ReadOnly) && fq.open(QFile::ReadOnly), "library files");
        const QByteArray bp = fp.readAll(), bq = fq.readAll();
        CHECK(bp.right(bp.size() / 2) == bq.right(bq.size() / 2), "code outside the maps leaves no trace");
    }

    // Damaged files are skipped, kept, and do not block a new entry
    {
        const QString folder = dir.filePath("bad");
        DefLibrary m(folder);
        m.add(source(a, "A"));
        const QString path = folder + '/' + m.entries()[0].id + ".rxdef";
        QFile f(path);
        CHECK(f.open(QFile::ReadOnly), "entry file");
        const QByteArray good = f.readAll();
        f.close();
        auto store = [&](const QByteArray &x) { const bool ok = f.open(QFile::WriteOnly) && f.write(x) == x.size(); f.close(); return ok; };
        for (int size : {0, 3, 40, 200, int(good.size()) / 2, int(good.size()) - 1}) {
            CHECK(store(good.first(size)) && m.match(a.rom, 0).maps.isEmpty(), "cut off at" << size);
        }
        QRandomGenerator rnd(3);
        for (int i = 0; i < 60; ++i) {
            QByteArray x = good;
            for (int k = 0; k < 4; ++k) x[rnd.bounded(k < 2 ? 400 : int(x.size()))] = char(rnd.bounded(256));
            store(x);
            m.match(a.rom, 0);                                       // must not crash
        }
        store("garbage");
        int damaged = 0;
        CHECK(m.entries(&damaged).isEmpty() && damaged == 1, "damaged file is counted");
        CHECK(DefLibrary(folder).add(source(a, "A")) == DefLibrary::Added::New, "stored anew");
        CHECK(QDir(folder).entryList({"*.damaged-*"}).size() == 1, "damaged file is kept");
    }

    // Applying: own definitions stay, scan results are replaced
    {
        const auto r = lib.match(a.rom, 0);
        QVector<MapInfo> maps{a.maps[0], a.maps[1], a.maps[2]};
        maps[0].name = "my name";
        maps[1].name = QStringLiteral("KFR_%1").arg(maps[1].cellDataStart(), 6, 16, QLatin1Char('0')).toUpper();
        maps[1].address = maps[1].cellDataStart(); maps[1].mapDataOffset = 0; maps[1].userNotes = "note";
        CHECK(DefLibrary::news(r.maps, maps).size() == r.maps.size() - 2, "news");
        const int added = DefLibrary::apply(r.maps, maps);
        CHECK(maps[0].name == "my name" && maps[1].name == "KF0_1" && maps[1].userNotes == "note", "own names stay" << maps[1].name);
        CHECK(maps.size() == r.maps.size() && added == r.maps.size() - 2, "added" << added << maps.size() << r.maps.size());
        CHECK(DefLibrary::apply(r.maps, maps) == 0, "nothing is added twice");
        QVector<MapInfo> scan{mapAt("KFR_1", a.maps[0].cellDataStart() + 4, 4, 4), mapAt("KFR_2", 0, 4, 4)};
        DefLibrary::dropCovered(scan, maps);
        CHECK(scan.size() == 1 && scan[0].name == "KFR_2", "covered scan results disappear");
    }
    return finish();
}
