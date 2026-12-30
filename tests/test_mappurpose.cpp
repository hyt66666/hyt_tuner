/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "io/ols/MapAutoDetect.h"
#include "purpose/MapPurpose.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMap>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTranslator>
#include <atomic>
#include <functional>
#include <thread>
#include <utility>

// The layouts below (which axes, which scaling, which size) are those that
// public EDC16 and ME7.5 tuning guides document.  The numbers in the cells are
// made up in the usual ranges, so the rates printed here show that the weighing
// works; they say nothing certain about a real ROM.
namespace {

using Shape = std::function<double(double x, double y)>;       // 0…1 each → physical
struct Axis { QVector<double> points; double factor = 1, offset = 0; int bytes = 2; QString name; };
struct Truth { QString x, y; double fx, fy, cells; };

struct Rom {
    QByteArray data;
    QVector<MapInfo> maps;
    QHash<uint32_t, QString> truth;
    QHash<uint32_t, Truth> scales;
    double turned = 0.1;             // share of maps with the axes the unusual way round
    QRandomGenerator rnd;
    explicit Rom(quint32 seed) : rnd(seed) {}

    void write(double v, int bytes) { const int i = int(std::lround(v)); if (bytes == 2) data += char(i >> 8); data += char(i); }
    AxisInfo axis(const Axis &a)
    {
        AxisInfo i;
        i.hasPtsAddress = true;
        i.ptsAddress = uint32_t(data.size());
        i.ptsCount = int(a.points.size());
        i.ptsDataSize = a.bytes;
        for (double p : a.points) i.ptsSigned |= p - a.offset < 0;
        i.ptsDataType = a.bytes == 1 ? 1 : 2;
        i.ptsBigEndian = a.bytes == 2;
        for (double p : a.points) write((p - a.offset) / a.factor, a.bytes);
        return i;
    }
    MapInfo &add(const QString &purpose, const Axis &x, const Axis &y, double factor, int bytes, const Shape &f)
    {
        if (!y.points.isEmpty() && !purpose.isEmpty() && rnd.generateDouble() < turned) {
            const double keep = std::exchange(turned, 0);
            MapInfo &m = add(purpose, y, x, factor, bytes, [f](double a, double b) { return f(b, a); });
            turned = keep;
            return m;
        }
        while (data.size() % 2 || rnd.bounded(6)) data += char(rnd.bounded(256));
        MapInfo m;
        if (x.bytes == 2) {                      // the usual record: sizes, axes, cells
            write(double(x.points.size()), 2);
            if (!y.points.isEmpty()) write(double(y.points.size()), 2);
        }
        m.xAxis = axis(x);
        if (!y.points.isEmpty()) m.yAxis = axis(y);
        while (data.size() % 2) data += '\0';
        m.address = uint32_t(data.size());
        m.name = QStringLiteral("KFR_%1").arg(m.address, 6, 16, QLatin1Char('0')).toUpper();
        const int nx = int(x.points.size()), ny = qMax(1, int(y.points.size()));
        m.dimensions = {nx, ny};
        m.dataSize = bytes;
        m.length = nx * ny * bytes;
        m.cellDataType = bytes == 1 ? 1 : 2;
        m.cellBigEndian = bytes == 2;
        m.columnMajor = true;                    // cells run along y first
        m.linkConfidence = 100;
        for (int c = 0; c < nx; ++c)
            for (int r = 0; r < ny; ++r) {
                const double v = f(double(c) / qMax(1, nx - 1), double(r) / qMax(1, ny - 1)) / factor;
                m.dataSigned |= bytes == 2 && v < 0;
                write(v * (1 + (rnd.generateDouble() - 0.5) * 0.01), bytes);
            }
        truth.insert(m.address, purpose);
        scales.insert(m.address, {x.name, y.name, x.factor, y.factor, factor});
        maps.append(m);
        return maps.last();
    }

    double some(double lo, double hi) { return lo + rnd.generateDouble() * (hi - lo); }
    // Breakpoints, usually on multiples of `step`.
    Axis points(int n, double lo, double hi, double step, double factor, double offset = 0, int bytes = 2)
    {
        Axis a{{}, factor, offset, bytes};
        const bool odd = rnd.bounded(5) == 0;    // some engineers do not round
        double last = -1e9;
        for (int i = 0; i < n; ++i) {
            double p = lo + (hi - lo) * std::pow(double(i) / (n - 1), 1.1);
            if (!odd) p = std::round(p / step) * step;
            p = std::round((p - offset) / factor) * factor + offset;
            if (p <= last) p = last + factor * qMax(1.0, std::round(step / 2 / factor));
            a.points << p;
            last = p;
        }
        return a;
    }
    static Axis named(const char *name, Axis a) { a.name = QString::fromUtf8(name); return a; }
    int size() { static const int s[] = {8, 8, 10, 12, 16, 16}; return s[rnd.bounded(6)]; }
};

double sat(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// `f`: rpm per raw step
void diesel(Rom &r, double f, int rounds)
{
    for (int i = 0; i < rounds; ++i) {
        const auto rpm = [&] { return r.named("Engine speed", r.points(r.size(), r.some(0, 1) < 0.3 ? 0 : r.some(500, 1000), r.some(4000, 5500), 250, f)); };
        const auto qty = [&] { return r.named("Injection quantity", r.points(r.size(), 0, r.some(45, 80), 5, 0.01)); };
        const auto nm  = [&] { return r.named("Torque", r.points(r.size(), 0, r.some(300, 500), 25, 0.1)); };
        const Axis none;
        const double top = r.some(0.9, 1.15);
        r.add("Driver's wish", rpm(), r.named("Accelerator pedal", r.points(8, 0, 100, 10, 100.0 / 8192)), 0.1, 2,
              [&](double x, double y) { return 420 * top * sat(y * 1.3 - 0.35 * x * (1 - y)) - 20 * x * (1 - y); });
        r.add("Torque limit", rpm(), r.named("Atmospheric pressure", r.points(3, 700, 1000, 50, 1)), 0.1, 2,
              [&](double x, double y) { return top * (380 - 250 * std::pow(std::fabs(x - 0.45) * 1.6, 2)) * (0.8 + 0.2 * y); });
        r.add("Torque / injection quantity conversion", rpm(), nm(), 0.01, 2,
              [&](double x, double y) { return 65 * top * y * (0.9 + 0.12 * x); });
        r.add("Boost pressure setpoint", rpm(), r.rnd.bounded(2) ? qty() : nm(), 1, 2,
              [&](double x, double y) { return 1000 + 1350 * top * sat(1.5 * x) * sat(0.25 + y * 0.8) * y; });
        r.add("Boost pressure limit", rpm(), r.named("Atmospheric pressure", r.points(10, 600, 1020, 20, 1)), 1, 2,
              [&](double x, double y) { return 1500 + 900 * top * sat(2 * x) * (0.6 + 0.4 * y); });
        r.add("Smoke limit by boost pressure", rpm(), r.named("Boost pressure", r.points(12, 800, 2500, 100, 1)), 0.01, 2,
              [&](double x, double y) { return 20 + 48 * top * y * (1 - 0.15 * x); });
        r.add("Smoke limit by air mass", rpm(), r.named("Air mass", r.points(12, 250, 1100, 50, 0.1)), 0.01, 2,
              [&](double x, double y) { return 15 + 50 * top * y * (1 - 0.15 * x); });
        r.add("Rail pressure setpoint", rpm(), qty(), 0.1, 2,
              [&](double x, double y) { return 250 + 1300 * top * sat(0.6 * x + 0.6 * y) * (0.4 + 0.6 * y); });
        r.add("Start of injection", rpm(), qty(), 0.0234375, 2,
              [&](double x, double y) { return -3 + 22 * top * x + 4 * y - 3 * y * y; });
        r.add("Injection duration", r.named("Rail pressure", r.points(12, 200, 1600, 100, 0.1)), qty(), 1, 2,
              [&](double x, double y) { return y * 2600 * top * (1 - 0.55 * x) + 120 * (1 - x); });
        r.add("Air mass setpoint (EGR)", rpm(), qty(), 0.1, 2,
              [&](double x, double y) { return 270 + 700 * top * sat(y + 0.2 * std::sin(3 * x)); });
        r.add("Temperature-dependent value", r.named("Temperature", r.points(8, -40, 110, 10, 0.1, -273.1)), rpm(), 1.0 / 8192, 2,
              [&](double x, double y) { return 1.4 - 0.5 * x + 0.1 * y; });
    }
}

void petrol(Rom &r, int rounds)
{
    for (int i = 0; i < rounds; ++i) {
        const auto rpm  = [&] { return r.named("Engine speed", r.points(16, r.some(480, 1000), r.some(6000, 7000), 40, 0.25)); };
        const auto load = [&] { return r.named("Engine load", r.points(12, r.some(8, 20), r.some(100, 190), 5, 3.0 / 128)); };
        const double top = r.some(0.9, 1.1);
        const auto spark = [&](double x, double y) { return 48 * top * (0.55 + 0.45 * x) * (1 - 0.75 * y) - 14 * y; };
        r.add("Ignition angle", rpm(), load(), 0.75, 1, spark);
        r.add("Ignition angle", r.named("Engine speed", r.points(16, 520, 6600, 40, 40, 0, 1)), r.named("Engine load", r.points(12, 10, 150, 0.75, 0.75, 0, 1)), 0.75, 1, spark);
        r.add("Optimum torque from load", rpm(), load(), 100.0 / 65536, 2,
              [&](double x, double y) { return 95 * sat(0.06 + 0.88 * y) * (0.9 + 0.1 * std::sin(3 * x)); });
        r.add("Load from torque", rpm(), r.named("Torque", r.points(12, 0, 92, 5, 100.0 / 65536)), 3.0 / 128, 2,
              [&](double x, double y) { return 5 + 150 * top * y * (1.1 - 0.1 * std::sin(3 * x)); });
        r.add("Load limit", rpm(), {}, 3.0 / 128, 2,
              [&](double x, double) { return 100 + 70 * top * sat(3 * x) * (1 - 0.35 * x); });
        r.add("Driver's wish", r.named("Engine speed", r.points(16, 720, 6400, 40, 0.25)), r.named("Accelerator pedal", r.points(12, 0, 93, 5, 100.0 / 65535)), 200.0 / 65536, 2,
              [&](double x, double y) { return 100 * sat(y * 1.15 - 0.3 * x * (1 - y)); });
        r.add("Lambda setpoint", r.named("Engine speed", r.points(8, 800, 6400, 40, 40, 0, 1)), r.named("Torque", r.points(6, 40, 100, 5, 200.0 / 65536)), 1.0 / 128, 1,
              [&](double x, double y) { return 1.0 - 0.22 * y * x * top; });
    }
}

// Maps the class must not claim to know.
void strangers(Rom &r, double rpmFactor, double loadFactor, int rounds)
{
    for (int i = 0; i < rounds; ++i) {
        const auto rpm  = [&] { return r.points(r.size(), r.some(500, 1000), r.some(4000, 5500), 250, rpmFactor); };
        const auto load = [&] { return r.points(r.size(), 0, r.some(45, 80), 5, loadFactor); };
        const double a = r.some(-1, 1), b = r.some(-1, 1), size = r.some(100, 30000);
        const auto any = [&](double x, double y) { return size * (0.5 + 0.2 * a * x + 0.25 * b * y); };
        r.add({}, rpm(), load(), 1.0 / 8192, 2, [&](double x, double y) { return 1 + 0.15 * a * x + 0.1 * b * y; });      // factor
        r.add({}, rpm(), load(), 1.0 / 32768, 2, [&](double x, double y) { return 0.4 + 0.3 * a * x + 0.2 * b * y; });
        r.add({}, r.points(8, 0, r.some(3000, 5000), 500, 1), r.points(8, 0, r.some(10, 60000), 10, 1), 1, 2, any);        // voltage, time
        r.add({}, r.points(6, 1, 6, 1, 1), rpm(), 1, 2, any);                                                               // gear
        r.add({}, r.points(r.size(), r.some(1, 200), r.some(300, 60000), 1, 1), r.points(r.size(), r.some(1, 200), r.some(300, 60000), 1, 1), 1, 2, any);
        r.add({}, r.points(r.size(), r.some(1, 40), r.some(60, 250), 1, 1, 0, 1), {}, 1, 1, [&](double x, double) { return 100 + 90 * a * x; });
        r.add({}, r.points(r.size(), r.some(1, 200), r.some(300, 60000), 1, 1), {}, 1, 2, [&](double x, double) { return any(x, 0); });
    }
}

struct Score { int known = 0, named = 0, right = 0, likely = 0, likelyRight = 0, units = 0, unitsAll = 0, strangers = 0, claimed = 0, claimedLikely = 0; };
Score judge(const Rom &r, const QString &ecu, bool print)
{
    const auto guesses = MapPurpose::guess(r.data, r.maps, ByteOrder::BigEndian, ecu);
    Score s;
    QMap<QString, QPair<int, int>> rate;
    QMap<QString, int> wrong;
    for (const MapInfo &m : r.maps) {
        const QString truth = r.truth[m.address];
        const auto g = guesses.value(m.address);
        const QString found = g.isUseful() ? g.options[0].name : QString();
        const bool likely = g.isLikely();
        if (truth.isEmpty()) {
            ++s.strangers;
            s.claimed += !found.isEmpty();
            s.claimedLikely += likely;
            if (likely) ++wrong["(stranger) as " + found];
            continue;
        }
        ++s.known;
        s.named += !found.isEmpty();
        s.right += found == truth;
        s.likely += likely;
        s.likelyRight += likely && found == truth;
        const Truth t = r.scales[m.address];
        const auto fits = [](const MapPurpose::Scale &a, const QString &name, double factor) {
            return name.isEmpty() || !a.isKnown() || (a.name == name && std::fabs(a.factor / factor - 1) < 0.01);
        };
        const bool units = found == truth && fits(g.options[0].x, t.x, t.fx) && fits(g.options[0].y, t.y, t.fy)
            && (!g.options[0].cells.isKnown() || std::fabs(g.options[0].cells.factor / t.cells - 1) < 0.01);
        s.units += likely && units;
        s.unitsAll += units;
        if (found == truth && !units)
            ++wrong["scales of " + truth + ": " + g.options[0].x.name + " × " + g.options[0].y.name + " instead of " + t.x + " × " + t.y + (likely ? "!" : "")];
        ++rate[truth].second;
        rate[truth].first += found == truth;
        if (!found.isEmpty() && found != truth) ++wrong[truth + " as " + found + (likely ? "!" : "")];
    }
    if (print) {
        for (auto i = rate.cbegin(); i != rate.cend(); ++i) qInfo().noquote() << "   " << i.key() << i->first << "/" << i->second;
        for (auto i = wrong.cbegin(); i != wrong.cend(); ++i) qInfo().noquote() << "    wrong:" << i.key() << i.value();
    }
    qInfo().noquote() << QStringLiteral("  %1 known: %2 named, %3 right, %9 with scales; likely %4, right %5, %10 with scales | %6 strangers: %7 named, %8 likely")
        .arg(s.known).arg(s.named).arg(s.right).arg(s.likely).arg(s.likelyRight).arg(s.strangers).arg(s.claimed).arg(s.claimedLikely).arg(s.unitsAll).arg(s.units);
    return s;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const bool print = app.arguments().contains("-v");
    struct Case { const char *name, *ecu; std::function<void(Rom &)> fill; };
    const Case cases[] = {
        {"EDC16", "EDC16U34", [](Rom &r) { diesel(r, 1, 25); strangers(r, 1, 0.01, 40); }},
        {"diesel, ECU unknown", "", [](Rom &r) { diesel(r, 1, 25); strangers(r, 1, 0.01, 40); }},
        {"EDC17", "EDC17C46", [](Rom &r) { diesel(r, 0.5, 25); strangers(r, 0.5, 0.01, 40); }},
        {"ME7", "ME7.5", [](Rom &r) { petrol(r, 25); strangers(r, 0.25, 3.0 / 128, 40); }},
        {"petrol, ECU unknown", "", [](Rom &r) { petrol(r, 25); strangers(r, 0.25, 3.0 / 128, 40); }},
    };
    const int seed = qEnvironmentVariableIntValue("SEED");
    for (const Case &c : cases) {
        Rom r(quint32(seed ? seed : 11));
        c.fill(r);
        qInfo().noquote() << c.name;
        const Score s = judge(r, c.ecu, print);
        CHECK(s.right > (c.name == QLatin1String("EDC17") ? 0.55 : 0.9) * s.known, c.name << "purposes found");
        CHECK(s.likelyRight >= 0.95 * s.likely, c.name << "likely ones are right");
        CHECK(s.units >= 0.95 * s.likely, c.name << "likely ones have the right axes and factors");
        CHECK(s.claimedLikely <= 0.05 * s.strangers, c.name << "strangers are not claimed");
    }

    // A wrong ECU name must not lead to diesel names in a petrol ROM and vice versa.
    {
        Rom d(3);
        diesel(d, 1, 5);
        const auto g = MapPurpose::guess(d.data, d.maps, ByteOrder::BigEndian, "ME7.5");
        int likely = 0;
        for (const auto &x : g) likely += x.isLikely();
        CHECK(likely <= g.size() / 10, "diesel ROM called ME7" << likely << "of" << g.size());
    }

    // Reasons, scales and the text for lists
    Rom r(5);
    diesel(r, 1, 6);
    const auto all = MapPurpose::guess(r.data, r.maps, ByteOrder::LittleEndian, "EDC16");
    for (const MapInfo &m : r.maps) {
        if (r.truth[m.address] != "Injection duration") continue;
        const auto g = all[m.address];
        CHECK(g.isUseful() && g.label().startsWith("≈ Injection duration"), "label" << g.label());
        CHECK(g.options[0].x.name == "Rail pressure" && g.options[0].y.unit == "mg/stroke"
              && g.options[0].y.factor == 0.01, "axes");
        CHECK(g.reasons.size() >= 3 && g.reasons[0].contains("Rail pressure: 200 … 1600 bar"), "reasons" << g.reasons);
        break;
    }

    // Boost over torque or over quantity look the same: say so and offer both.
    int unsure = 0;
    for (const auto &g : all) {
        if (!g.isUseful() || g.options[0].scalesSure) continue;
        ++unsure;
        CHECK(!g.isLikely() && g.label().endsWith("?"), "unsure factors are not likely");
        CHECK(g.reasons.join(' ').contains("Uncertain"), "says why" << g.reasons);
        for (int i = 1; i < g.options.size(); ++i)
            if (g.options[i].name == g.options[0].name)
                CHECK(g.options[i].x.name != g.options[0].x.name || g.options[i].y.name != g.options[0].y.name
                      || g.options[i].cells.name != g.options[0].cells.name || g.options[i].x.factor != g.options[0].x.factor, "a different reading");
    }
    CHECK(unsure > 0, "some maps have two readings");

    // Temperature offset: 2731 is freezing point
    for (const MapInfo &m : r.maps)
        if (r.truth[m.address] == "Temperature-dependent value") {
            const auto c = all[m.address].options[0].x.toCompuMethod();
            CHECK(near(c.toPhysical(2731), 0, 0.05) && c.unit == "°C", "temperature scale");
            break;
        }

    // Named or scaled maps are left alone, and their twins point to them
    {
        Rom t(8);
        const Axis x = t.points(8, 3, 77, 1, 1), y = t.points(6, 11, 61, 1, 1);      // axes nobody knows
        const auto f = [](double a, double b) { return 100 + 50 * a + 20 * b; };
        for (int i = 0; i < 3; ++i) t.add({}, x, y, 1, 2, f);
        t.add({}, t.points(8, 3, 78, 1, 1), y, 1, 2, f);
        MapInfo &known = t.maps[1];
        known.name = "Pump correction";
        known.hasScaling = true;
        known.scaling.type = CompuMethod::Type::Linear;
        known.scaling.linA = 0.5;
        known.scaling.unit = "%";
        const auto g = MapPurpose::guess(t.data, t.maps, ByteOrder::BigEndian, {});
        CHECK(!g.contains(known.address), "named map is left alone");
        CHECK(g[t.maps[0].address].like == "Pump correction" && g[t.maps[2].address].like == "Pump correction", "twins");
        CHECK(g[t.maps[0].address].options[0].cells.factor == 0.5 && !g[t.maps[0].address].isLikely(), "twin keeps the scale");
        CHECK(!g.contains(t.maps[3].address) || g[t.maps[3].address].like.isEmpty(), "other axes: no twin");
    }

    // Signed 8-bit values read as unsigned
    {
        Rom p(9);
        petrol(p, 4);
        int flipped = 0;
        const auto g = MapPurpose::guess(p.data, p.maps, ByteOrder::BigEndian, "ME7");
        for (const auto &x : g) flipped += x.cellsSigned;
        CHECK(flipped > 0, "ignition retard needs a sign");
    }

    // Odd input
    CHECK(MapPurpose::guess({}, r.maps, ByteOrder::BigEndian, {}).isEmpty(), "no ROM");
    CHECK(MapPurpose::guess(r.data, {}, ByteOrder::BigEndian, {}).isEmpty(), "no maps");
    {
        QVector<MapInfo> odd(4, r.maps[0]);
        odd[0].dimensions = {1, 1};
        odd[1].xAxis = {};
        odd[2].dimensions = {8, 0};
        odd[3].address = uint32_t(r.data.size());
        MapPurpose::guess(r.data, odd, ByteOrder::BigEndian, {});
        MapPurpose::guess(r.data.first(200), r.maps, ByteOrder::BigEndian, {});
        CHECK(MapPurpose::names().size() > 10 && !MapPurpose::names().contains(QString()), "names");
    }
    {
        Rom big(1);
        diesel(big, 1, 420);
        QElapsedTimer t;
        t.start();
        MapPurpose::guess(big.data, big.maps, ByteOrder::BigEndian, {});
        qInfo() << big.maps.size() << "maps in" << t.elapsed() << "ms";
    }
    // A worker that looks for purposes and a window that opens meanwhile must
    // not take the translation away from each other.
    {
        // MapPurpose/"Temperature-dependent value" is "T", Window/"Confirm" is "C".
        const QByteArray qm = QByteArray::fromHex(
            "3cb86418caef9c95cd211cbf60a1bddda7000000057a685f434e420000001008144755000000000a64d0cd00"
            "00003c6900000060030000000200540800000000060000001b54656d70657261747572652d646570656e6465"
            "6e742076616c7565070000000a4d6170507572706f7365010300000002004308000000000600000007436f6e"
            "6669726d070000000657696e646f7701");
        QTemporaryDir dir;
        const QString file = dir.filePath("test.qm");
        QFile f(file);
        CHECK(f.open(QIODevice::WriteOnly) && f.write(qm) == qm.size(), "translation written");
        f.close();
        QTranslator window;
        CHECK(window.load(file), "translation loaded");
        QCoreApplication::installTranslator(&window);
        threadtr::use(file);
        std::atomic<bool> stop{false};
        int inWorker = 0, inWindow = 0;
        const auto translated = [] { return MapPurpose::names().contains(QStringLiteral("T")); };
        std::thread worker([&] { while (!stop) inWorker += !translated(); });
        for (int i = 0; i < 100000; ++i)
            inWindow += QCoreApplication::translate("Window", "Confirm") != QLatin1String("C");
        stop = true;
        worker.join();
        CHECK(inWindow == 0 && inWorker == 0, "texts stay translated");
        threadtr::use(QString());
        QCoreApplication::removeTranslator(&window);
        CHECK(!translated(), "without a translator: as written");
    }
    return finish();
}
