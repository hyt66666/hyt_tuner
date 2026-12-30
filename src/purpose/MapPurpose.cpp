/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapPurpose.h"
#include "ecu/SiemensNames.h"
#include "edit/MapGrid.h"
#include "io/ols/MapAutoDetect.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr double kNever = 0.0;

struct Range { double lo, hi; };

// ── Physical quantities ──────────────────────────────────────────────────────

enum Q { Rpm, Rpm8, Quantity, Torque, Pedal, PedalAlt, Temperature, AmbientPressure, Pressure, AirMass,
         RailPressure, Speed, Load, Load8, TorqueShare, TorqueShareHalf, PedalShare, Temperature8,
         Angle, Micros, Duty, DutyAlt, Ignition, Lambda8, QCount };
enum Engine { Diesel = 1, Petrol = 2, Both = 3 };

struct QuantityInfo {
    const char *name, *unit;
    double factor, offset;           // factor 0: taken from the convention
    int    bytes, engines;
    Range  possible, first, last;    // physical; typical first and last breakpoint
    QVector<double> steps;           // breakpoints are often multiples of these
};

// Breakpoint ranges matter only for quantities that occur on axes.
const QVector<QuantityInfo> &quantities()
{
    static const QVector<QuantityInfo> q = {
        /* Rpm             */ {QT_TRANSLATE_NOOP("MapPurpose", "Engine speed"), "rpm", 0, 0, 2, Both, {0, 9000}, {0, 1300}, {2800, 8000}, {250, 100, 50, 40, 10}},
        /* Rpm8            */ {QT_TRANSLATE_NOOP("MapPurpose", "Engine speed"), "rpm", 40, 0, 1, Petrol, {0, 9000}, {400, 1300}, {4500, 8000}, {}},
        /* Quantity        */ {QT_TRANSLATE_NOOP("MapPurpose", "Injection quantity"), "mg/stroke", 0.01, 0, 2, Diesel, {-1, 330}, {0, 10}, {25, 130}, {10, 5, 1, 0.5}},
        /* Torque          */ {QT_TRANSLATE_NOOP("MapPurpose", "Torque"), "Nm", 0.1, 0, 2, Diesel, {-500, 1500}, {-60, 100}, {150, 900}, {50, 10, 5}},
        /* Pedal           */ {QT_TRANSLATE_NOOP("MapPurpose", "Accelerator pedal"), "%", 100.0 / 8192, 0, 2, Diesel, {0, 100.5}, {0, 6}, {88, 100.1}, {10, 5, 1}},
        /* PedalAlt        */ {QT_TRANSLATE_NOOP("MapPurpose", "Accelerator pedal"), "%", 0.01, 0, 2, Diesel, {0, 100.1}, {0, 6}, {99.5, 100.1}, {10, 5, 1}},
        /* Temperature     */ {QT_TRANSLATE_NOOP("MapPurpose", "Temperature"), "°C", 0.1, -273.1, 2, Both, {-70, 1100}, {-50, 30}, {40, 170}, {10, 5}},
        /* AmbientPressure */ {QT_TRANSLATE_NOOP("MapPurpose", "Atmospheric pressure"), "hPa", 1, 0, 2, Diesel, {400, 1200}, {500, 900}, {940, 1100}, {100, 50, 10}},
        /* Pressure        */ {QT_TRANSLATE_NOOP("MapPurpose", "Boost pressure"), "hPa", 1, 0, 2, Diesel, {0, 5000}, {500, 1200}, {1700, 4000}, {100, 50, 10}},
        /* AirMass         */ {QT_TRANSLATE_NOOP("MapPurpose", "Air mass"), "mg/stroke", 0.1, 0, 2, Diesel, {0, 3000}, {100, 450}, {600, 1800}, {100, 50, 10}},
        /* RailPressure    */ {QT_TRANSLATE_NOOP("MapPurpose", "Rail pressure"), "bar", 0.1, 0, 2, Diesel, {0, 3000}, {0, 350}, {1200, 2200}, {100, 50, 10}},
        /* Speed           */ {QT_TRANSLATE_NOOP("MapPurpose", "Vehicle speed"), "km/h", 0.01, 0, 2, Both, {0, 400}, {0, 20}, {100, 330}, {10, 5}},
        /* Load            */ {QT_TRANSLATE_NOOP("MapPurpose", "Engine load"), "%", 3.0 / 128, 0, 2, Petrol, {0, 400}, {3, 30}, {70, 260}, {10, 5, 0.75}},
        /* Load8           */ {QT_TRANSLATE_NOOP("MapPurpose", "Engine load"), "%", 0.75, 0, 1, Petrol, {0, 192}, {5, 30}, {70, 191}, {}},
        /* TorqueShare     */ {QT_TRANSLATE_NOOP("MapPurpose", "Torque"), "%", 100.0 / 65536, 0, 2, Petrol, {0, 100}, {0, 12}, {75, 100}, {10, 5, 1}},
        /* TorqueShareHalf */ {QT_TRANSLATE_NOOP("MapPurpose", "Torque"), "%", 200.0 / 65536, 0, 2, Petrol, {0, 200}, {0, 60}, {90, 110}, {10, 5, 1}},
        /* PedalShare      */ {QT_TRANSLATE_NOOP("MapPurpose", "Accelerator pedal"), "%", 100.0 / 65535, 0, 2, Petrol, {0, 100}, {0, 6}, {70, 100}, {10, 5, 1}},
        /* Temperature8    */ {QT_TRANSLATE_NOOP("MapPurpose", "Temperature"), "°C", 0.75, -48, 1, Petrol, {-48, 143}, {-48, 10}, {70, 143}, {}},
        // values only
        /* Angle           */ {QT_TRANSLATE_NOOP("MapPurpose", "Crank angle"), "°", 0.0234375, 0, 2, Diesel, {-60, 90}, {}, {}, {}},
        /* Micros          */ {QT_TRANSLATE_NOOP("MapPurpose", "Injection duration"), "µs", 1, 0, 2, Diesel, {0, 12000}, {}, {}, {}},
        /* Duty            */ {QT_TRANSLATE_NOOP("MapPurpose", "Duty cycle"), "%", 100.0 / 8192, 0, 2, Diesel, {0, 100.1}, {}, {}, {}},
        /* DutyAlt         */ {QT_TRANSLATE_NOOP("MapPurpose", "Duty cycle"), "%", 0.01, 0, 2, Diesel, {0, 100.1}, {}, {}, {}},
        /* Ignition        */ {QT_TRANSLATE_NOOP("MapPurpose", "Ignition angle"), "°", 0.75, 0, 1, Petrol, {-40, 72}, {}, {}, {}},
        /* Lambda8         */ {QT_TRANSLATE_NOOP("MapPurpose", "Lambda"), "", 1.0 / 128, 0, 1, Petrol, {0.4, 1.99}, {}, {}, {}},
    };
    Q_ASSERT(q.size() == QCount);
    return q;
}

// ── Purposes ─────────────────────────────────────────────────────────────────

constexpr int kNone = -1;            // no such axis
struct Purpose {
    const char *name;
    int    engine;
    int    x, y, cells;              // Q; y == kNone for curves
    Range  min, max;                 // of the values, physical
    int    trendX, trendY;           // +1 rises, -1 falls, 0 either
    double weight;                   // how common
};

const QVector<Purpose> &purposes()
{
    static const QVector<Purpose> p = {
        {QT_TRANSLATE_NOOP("MapPurpose", "Driver's wish"), Diesel, Rpm, Pedal, Torque, {-120, 30}, {200, 900}, -1, 1, 2},
        {QT_TRANSLATE_NOOP("MapPurpose", "Driver's wish"), Diesel, Rpm, PedalAlt, Torque, {-120, 30}, {200, 900}, -1, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Driver's wish"), Diesel, Rpm, Pedal, Quantity, {-1, 3}, {35, 120}, -1, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Boost pressure setpoint"), Diesel, Rpm, Torque, Pressure, {700, 1350}, {1600, 3800}, 1, 1, 2},
        {QT_TRANSLATE_NOOP("MapPurpose", "Boost pressure setpoint"), Diesel, Rpm, Quantity, Pressure, {700, 1350}, {1600, 3800}, 1, 1, 2},
        {QT_TRANSLATE_NOOP("MapPurpose", "Boost pressure limit"), Diesel, Rpm, AmbientPressure, Pressure, {900, 2300}, {1700, 3800}, 0, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Torque limit"), Diesel, Rpm, AmbientPressure, Torque, {0, 250}, {200, 1000}, 0, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Torque limit"), Diesel, Rpm, kNone, Torque, {0, 300}, {200, 1000}, 0, 0, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Torque / injection quantity conversion"), Diesel, Rpm, Torque, Quantity, {-1, 6}, {35, 130}, 0, 1, 1.5},
        {QT_TRANSLATE_NOOP("MapPurpose", "Torque / injection quantity conversion"), Diesel, Rpm, Quantity, Torque, {-60, 30}, {200, 1000}, 0, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Smoke limit by boost pressure"), Diesel, Rpm, Pressure, Quantity, {1, 40}, {40, 130}, 0, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Smoke limit by air mass"), Diesel, Rpm, AirMass, Quantity, {1, 40}, {40, 130}, 0, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Rail pressure setpoint"), Diesel, Rpm, Quantity, RailPressure, {180, 500}, {1100, 2200}, 1, 1, 1.5},
        {QT_TRANSLATE_NOOP("MapPurpose", "Rail pressure setpoint"), Diesel, Rpm, Torque, RailPressure, {180, 500}, {1100, 2200}, 1, 1, 0.7},
        {QT_TRANSLATE_NOOP("MapPurpose", "Start of injection"), Diesel, Rpm, Quantity, Angle, {-15, 8}, {8, 35}, 1, 0, 3},
        {QT_TRANSLATE_NOOP("MapPurpose", "Start of injection"), Diesel, Rpm, Torque, Angle, {-15, 8}, {8, 35}, 1, 0, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Injection duration"), Diesel, Rpm, Quantity, Angle, {0, 3}, {15, 50}, 1, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Injection duration"), Diesel, RailPressure, Quantity, Micros, {0, 300}, {1000, 6000}, -1, 1, 2},
        {QT_TRANSLATE_NOOP("MapPurpose", "Air mass setpoint (EGR)"), Diesel, Rpm, Quantity, AirMass, {150, 450}, {700, 1800}, 0, 1, 1.5},
        {QT_TRANSLATE_NOOP("MapPurpose", "Turbo actuator duty"), Diesel, Rpm, Quantity, Duty, {5, 45}, {60, 100}, 0, 0, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Turbo actuator duty"), Diesel, Rpm, Quantity, DutyAlt, {5, 45}, {60, 100}, 0, 0, 0.7},

        {QT_TRANSLATE_NOOP("MapPurpose", "Ignition angle"), Petrol, Rpm, Load, Ignition, {-30, 8}, {25, 55}, 1, -1, 3},
        {QT_TRANSLATE_NOOP("MapPurpose", "Ignition angle"), Petrol, Rpm8, Load8, Ignition, {-30, 8}, {25, 55}, 1, -1, 3},
        {QT_TRANSLATE_NOOP("MapPurpose", "Lambda setpoint"), Petrol, Rpm, Load, Lambda8, {0.65, 0.98}, {0.95, 1.1}, 0, -1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Lambda setpoint"), Petrol, Rpm8, Load8, Lambda8, {0.65, 0.98}, {0.95, 1.1}, 0, -1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Lambda setpoint"), Petrol, Rpm8, TorqueShareHalf, Lambda8, {0.65, 0.98}, {0.95, 1.1}, 0, -1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Optimum torque from load"), Petrol, Rpm, Load, TorqueShare, {0, 20}, {60, 100}, 0, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Load from torque"), Petrol, Rpm, TorqueShare, Load, {0, 25}, {90, 270}, 0, 1, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Load limit"), Petrol, Rpm, kNone, Load, {50, 170}, {100, 270}, 0, 0, 1},
        {QT_TRANSLATE_NOOP("MapPurpose", "Driver's wish"), Petrol, Rpm, PedalShare, TorqueShareHalf, {0, 10}, {80, 101}, 0, 1, 1.5},
    };
    return p;
}

// Which engine and which speed scaling a ROM uses throughout.
struct Convention { int engine; double rpm; };
const Convention kConventions[] = {{Diesel, 1}, {Diesel, 0.5}, {Petrol, 0.25}, {Petrol, 0.5}};

bool allowed(const Convention &c, const QString &ecu)
{
    const QString e = ecu.toUpper();
    if (e.startsWith(QLatin1String("EDC15")) || e.startsWith(QLatin1String("EDC16")))
        return c.engine == Diesel && c.rpm == 1;
    if (e.startsWith(QLatin1String("EDC")) || e.startsWith(QLatin1String("MD1"))) return c.engine == Diesel;
    if (e.startsWith(QLatin1String("ME7")) || e.startsWith(QLatin1String("MED7"))
        || e.startsWith(QLatin1String("ME9")) || e.startsWith(QLatin1String("MED9")))
        return c.engine == Petrol && c.rpm == 0.25;
    if (e.startsWith(QLatin1String("ME")) || e.startsWith(QLatin1String("MG1"))) return c.engine == Petrol;
    return true;
}

// ── Weighing ─────────────────────────────────────────────────────────────────

// Share of arbitrary 16-bit numbers that fall into a raw range: small numbers
// are as common as big ones, order of magnitude for order of magnitude.
double chance(double lo, double hi, int bytes)
{
    double p = 0;
    if (lo > hi) std::swap(lo, hi);
    if (lo < 0) { p += 0.08; lo = 0; }
    if (lo < 0.5) p += 0.15;
    if (hi > lo) p += 0.77 * std::log2((hi + 1) / (lo + 1)) / (bytes * 8);
    return qBound(0.01, p, 1.0);
}

struct Info { double factor, offset; };

double raw(double physical, const Info &i) { return (physical - i.offset) / i.factor; }

double fitsRange(double value, const Range &typical, const Info &i, int bytes, double outside)
{
    const double slack = 0.51 * i.factor;
    if (value < typical.lo - slack || value > typical.hi + slack) {
        const auto magnitude = [&](double v) { return std::log2(std::fabs(raw(v, i)) + 16); };
        const double edge = value < typical.lo ? typical.lo : typical.hi;
        return outside * std::exp(-1.5 * std::fabs(magnitude(value) - magnitude(edge)));
    }
    return 0.9 / chance(raw(typical.lo, i), raw(typical.hi, i), bytes);
}

// How much more often do these raw numbers hit multiples of `steps` than
// arbitrary ones would?  Natural logarithm, one value per axis.
double roundness(const QVector<double> &rawValues, const Info &i, const QVector<double> &steps, double plain)
{
    double sum = 0;
    for (double r : rawValues) {
        double p = plain;
        for (double s : steps) {
            const double perStep = s / i.factor;            // raw numbers between two multiples
            if (perStep < 4) { p += (1 - plain) / steps.size(); continue; }
            const double exact = std::round((r * i.factor + i.offset) / s) * s;
            if (std::fabs(raw(exact, i) - r) <= 1.0) p += (1 - plain) / steps.size() * perStep / 3;
        }
        sum += std::log(p);
    }
    // Neighbouring breakpoints are not independent evidence.
    return sum * qMin(1.0, 6.0 / rawValues.size());
}

struct AxisData {
    QVector<double> v;               // raw
    int  bytes = 2;
    bool present = false, usable = false;
    double like[QCount] = {};        // likelihood against an arbitrary axis
    double other = 1;                // the same for "none of these"
    double total = 1;                // weighted sum
};

constexpr double kOtherAxis = 0.4;

// How often a quantity is on an axis, whatever the map is for.
double axisWeight(int q, const Convention &c)
{
    const auto common = [](int i) {
        return i == Rpm ? 6.0 : i == Quantity || i == Load || i == Load8 || i == Rpm8 ? 3.0
             : i == Temperature || i == Temperature8 || i == Torque ? 2.0 : 1.0;
    };
    const auto &qs = quantities();
    const auto used = [&](int i) { return (qs[i].engines & c.engine) && qs[i].last.hi > 0; };
    if (!used(q)) return 0;
    double sum = 0;
    for (int i = 0; i < QCount; ++i) if (used(i)) sum += common(i);
    return (1 - kOtherAxis) * common(q) / sum;
}

void weighAxis(AxisData &a, const Convention &c)
{
    const auto &qs = quantities();
    a.other = std::exp(roundness(a.v, {1, 0}, {500, 100, 50, 10}, 0.6));
    a.total = kOtherAxis * a.other;
    for (int i = 0; i < QCount; ++i) {
        const auto &q = qs[i];
        a.like[i] = 0;
        if (!(q.engines & c.engine) || q.last.hi <= 0 || q.bytes != a.bytes) continue;
        const Info s{q.factor > 0 ? q.factor : c.rpm, q.offset};
        const double first = a.v.first() * s.factor + s.offset, last = a.v.last() * s.factor + s.offset;
        const bool dieselSpeed = i == Rpm && c.engine == Diesel;
        const double limit = dieselSpeed ? 6500 : q.possible.hi;
        const Range  typicalLast = dieselSpeed ? Range{2800, 5800} : q.last;
        if (first < q.possible.lo - s.factor || last > limit + s.factor) continue;
        a.like[i] = fitsRange(first, q.first, s, a.bytes, 0.12) * fitsRange(last, typicalLast, s, a.bytes, 0.06)
                  * std::exp(roundness(a.v, s, q.steps, 0.4));
        a.total += axisWeight(i, c) * a.like[i];
    }
}

// -1 … +1: how consistently the values rise along a direction.
double trend(const mapgrid::Grid &g, bool alongX)
{
    int up = 0, down = 0;
    for (int r = 0; r < g.rows; ++r)
        for (int c = 0; c < g.cols; ++c) {
            if (alongX ? c == 0 : r == 0) continue;
            const double d = g.at(r, c) - (alongX ? g.at(r, c - 1) : g.at(r - 1, c));
            up += d > 0;
            down += d < 0;
        }
    // Mostly flat maps have no direction worth mentioning.
    const int steps = alongX ? g.rows * (g.cols - 1) : (g.rows - 1) * g.cols;
    if (steps == 0 || (up + down) * 10 < steps) return 0;
    return double(up - down) / (up + down);
}

double fitsTrend(double found, int expected)
{
    if (!expected) return 1;
    const double t = found * expected;
    return t > 0.5 ? 2.0 : t > 0.1 ? 1.3 : t > -0.2 ? 0.6 : t > -0.6 ? 0.2 : 0.04;
}

struct Item {
    const MapInfo *map = nullptr;
    bool     open = false;           // nobody has named it yet
    AxisData x, y;
    double   lo = 0, hi = 0, trendX = 0, trendY = 0;
    int      bytes = 2;
    bool     flipped = false;        // read as signed although the scan says unsigned
};

struct Weighed {
    QVector<double> purpose[2];      // by index; as listed and with the axes swapped
    double x[QCount] = {}, y[QCount] = {};   // clear axes, whatever the map is
    double total = 0, temperature = 0;
};

// Values count only where the map has a shape: a constant fits everything.
double weighCells(const Item &it, const Purpose &p, bool swapped, const Convention &c)
{
    const auto &q = quantities()[p.cells];
    if (q.bytes != it.bytes || it.lo == it.hi) return kNever;
    const Info s{q.factor > 0 ? q.factor : c.rpm, q.offset};
    const double lo = it.lo * s.factor + s.offset, hi = it.hi * s.factor + s.offset;
    if (lo < q.possible.lo - s.factor || hi > q.possible.hi + s.factor) return kNever;
    // The smallest value depends on how far the axes reach, so it counts less.
    return fitsRange(hi, p.max, s, it.bytes, 0.05) * std::sqrt(fitsRange(lo, p.min, s, it.bytes, 0.02))
         * fitsTrend(swapped ? it.trendY : it.trendX, p.trendX)
         * fitsTrend(swapped ? it.trendX : it.trendY, p.trendY);
}

Weighed weigh(Item &it, const Convention &c)
{
    weighAxis(it.x, c);
    if (it.y.present) weighAxis(it.y, c);
    const auto &ps = purposes();
    Weighed w;
    w.purpose[0].resize(ps.size());
    w.purpose[1].resize(ps.size());
    double sumWeights = 0;
    for (const Purpose &p : ps) if (p.engine == c.engine) sumWeights += p.weight;

    // Something else: any axes, any values.
    constexpr double kOther = 0.6, kTemperature = 0.08, kUnlisted = 1.5;
    const double anyY = it.y.present ? it.y.total : 1;
    double both = 0;                                 // no map has the same quantity on both axes
    for (int q = 0; q < QCount; ++q) {
        const double wx = axisWeight(q, c) * it.x.like[q], wy = axisWeight(q, c) * it.y.like[q];
        const double same = it.y.present ? wx * wy : 0;
        both += same;
        w.x[q] = kOther * (wx * anyY - same);
        if (it.y.present) w.y[q] = kOther * (wy * it.x.total - same);
    }
    w.total = kOther * (it.x.total * anyY - both);
    // Anything over temperature is a correction of some kind.
    for (int q : {int(Temperature), int(Temperature8)}) {
        const double tx = kTemperature * it.x.like[q] * anyY;
        const double ty = it.y.present ? kTemperature * it.y.like[q] * it.x.total : 0;
        w.temperature += tx + ty;
        w.x[q] += tx;
        w.y[q] += ty;
    }
    w.total += w.temperature;

    for (int i = 0; i < ps.size(); ++i) {
        const Purpose &p = ps[i];
        if (p.engine != c.engine || (p.y == kNone) == it.y.present) continue;
        const double prior = (1 - kOther - kTemperature) * p.weight / sumWeights;
        double v[2] = {it.x.like[p.x] * (p.y == kNone ? 1 : it.y.like[p.y]), 0};
        if (p.y != kNone) v[1] = it.y.like[p.x] * it.x.like[p.y];
        for (int k = 0; k < 2; ++k) {
            // Bosch usually stores the engine speed first.
            const bool speedFirst = p.x == Rpm || p.x == Rpm8;
            v[k] *= prior * (p.y == kNone ? 1 : !speedFirst ? 0.5 : k == 0 ? 0.85 : 0.15);
            // The usual axes also carry many corrections that are not listed here.
            const double unlisted = kUnlisted * v[k];
            w.total += unlisted;
            if (unlisted > 0) w.x[k ? p.y : p.x] += unlisted;
            if (p.y != kNone) w.y[k ? p.x : p.y] += unlisted;
            if (v[k] > 0) v[k] *= weighCells(it, p, k == 1, c);
        }
        w.purpose[0][i] = v[0];
        w.purpose[1][i] = v[1];
        w.total += v[0] + v[1];
        w.x[p.x] += v[0];
        if (p.y != kNone) { w.y[p.y] += v[0]; w.x[p.y] += v[1]; w.y[p.x] += v[1]; }
    }
    return w;
}

QVector<double> rawAxis(const QByteArray &rom, AxisInfo a, int count, ByteOrder order)
{
    if (!a.hasPtsAddress) return {};
    a.hasScaling = false;
    a.scaling = {};
    a.fixedValues.clear();
    return mapgrid::axisValues(rom, a, count, order);
}

QString number(double v) { return QString::number(std::fabs(v) < 10 ? std::round(v * 100) / 100 : std::round(v)); }

} // namespace

CompuMethod MapPurpose::Scale::toCompuMethod() const
{
    CompuMethod c;
    c.type = CompuMethod::Type::Linear;
    c.linA = factor;
    c.linB = offset;
    c.unit = unit;
    return c;
}

QString MapPurpose::Guess::label() const
{
    if (!isUseful()) return {};
    return QStringLiteral("≈ ") + options[0].name + (isLikely() ? QString() : QStringLiteral(" ?"));
}

bool MapPurpose::isOpen(const MapInfo &m)
{
    return !m.hasScaling && (m.name.trimmed().isEmpty() || ols::MapAutoDetect::isAutoName(m.name));
}

QStringList MapPurpose::names()
{
    QStringList out;
    for (const Purpose &p : purposes())
        if (const QString n = tr(p.name); !out.contains(n)) out << n;
    out << tr("Temperature-dependent value");
    return out;
}

// The maps of these ECUs lie in alphabetical order, so what the names on both
// sides have in common holds for everything between them.
MapPurpose::Guesses MapPurpose::guessByOrder(const QVector<MapInfo> &maps)
{
    struct Item { const MapInfo *map; QString name; };
    QVector<Item> items;
    for (const MapInfo &m : maps) {
        const QString name = SiemensNames::of(m);
        if (!name.isEmpty() || isOpen(m)) items.append({&m, name});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        return a.map->cellDataStart() < b.map->cellDataStart();
    });
    Guesses out;
    for (qsizetype i = 0; i < items.size(); ++i) {
        const MapInfo &m = *items[i].map;
        if (!items[i].name.isEmpty()) continue;
        const Item *side[2] = {nullptr, nullptr};
        for (const int way : {-1, 1})
            for (qsizetype k = i + way; k >= 0 && k < items.size(); k += way)
                if (!items[k].name.isEmpty()) { side[way > 0] = &items[k]; break; }
        if (!side[0] || !side[1]) continue;
        // 8-bit and 16-bit maps are sorted separately, and so are ID and IP.
        if (side[0]->map->dataSize != m.dataSize || side[1]->map->dataSize != m.dataSize
            || side[0]->name.left(3) != side[1]->name.left(3)) continue;
        const QStringList a = SiemensNames::words(side[0]->name), b = SiemensNames::words(side[1]->name);
        QStringList shared;
        while (shared.size() < qMin(a.size(), b.size()) && a[shared.size()] == b[shared.size()]) shared << a[shared.size()];
        Guess g;
        const QString name = side[0]->name.left(3) + shared.join(QLatin1Char('_'));
        if (!shared.isEmpty()) {
            Option o;
            o.name = SiemensNames::explain(name);
            o.probability = 0.9;
            g.options.append(o);
        }
        const auto told = [](const QString &n) { return tr("%1 [%2]").arg(n, SiemensNames::explain(n, false)); };
        g.reasons << tr("Lies between %1 and %2; the maps of this ECU are in alphabetical order").arg(told(side[0]->name), told(side[1]->name));
        out.insert(m.cellDataStart(), g);
    }
    return out;
}

MapPurpose::Guesses MapPurpose::guess(const QByteArray &rom, const QVector<MapInfo> &maps, ByteOrder order,
                                      const QString &ecu)
{
    // Siemens scalings differ; a match with the Bosch ones would be chance.
    if (ecu.startsWith(QLatin1String("SIMK"))) return guessByOrder(maps);
    QVector<Item> items;
    for (const MapInfo &m : maps) {
        if (!mapgrid::fits(rom, m)) continue;
        Item it;
        it.map = &m;
        it.open = MapPurpose::isOpen(m);
        it.bytes = mapgrid::cellWidth(m);
        const int cols = mapgrid::columns(m), rows = mapgrid::rows(m);
        it.x.v = rawAxis(rom, m.xAxis, cols, order);
        it.y.v = rawAxis(rom, m.yAxis, rows, order);
        it.x.bytes = mapgrid::cellWidth(mapgrid::axisAsMap(m.xAxis, 1));
        it.y.bytes = mapgrid::cellWidth(mapgrid::axisAsMap(m.yAxis, 1));
        it.x.present = cols > 1;
        it.y.present = rows > 1;
        it.x.usable = cols > 2 && mapgrid::direction(it.x.v) > 0;
        it.y.usable = !it.y.present || (rows > 2 && mapgrid::direction(it.y.v) > 0);
        items.append(it);
    }
    std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        return a.map->cellDataStart() < b.map->cellDataStart();
    });

    // All maps of a ROM share one convention, so they decide it together.
    QVector<int> open;
    for (int i = 0; i < items.size(); ++i) {
        Item &it = items[i];
        if (!it.open || !it.x.usable || !it.y.usable) continue;
        MapInfo m = *it.map;
        m.hasScaling = false;
        const mapgrid::Grid g = mapgrid::load(rom, m, order);
        if (!g.isValid()) continue;
        const auto [lo, hi] = std::minmax_element(g.v.cbegin(), g.v.cend());
        it.lo = *lo;
        it.hi = *hi;
        // Scans report the sign only when it is obvious; ignition angles need it.
        if (it.bytes == 1 && !m.dataSigned && it.hi > 200) {
            m.dataSigned = true;
            const mapgrid::Grid s = mapgrid::load(rom, m, order);
            const auto [slo, shi] = std::minmax_element(s.v.cbegin(), s.v.cend());
            if (*shi - *slo < it.hi - it.lo) {
                it.flipped = true;
                it.lo = *slo;
                it.hi = *shi;
                it.trendX = trend(s, true);
                it.trendY = trend(s, false);
            }
        }
        if (!it.flipped) {
            it.trendX = trend(g, true);
            it.trendY = trend(g, false);
        }
        open.append(i);
    }
    Guesses out;
    if (open.isEmpty()) return out;

    constexpr int kC = int(std::size(kConventions));
    QVector<Weighed> weighed[kC];
    double evidence[kC];
    for (int c = 0; c < kC; ++c) {
        evidence[c] = -std::numeric_limits<double>::infinity();
        if (!allowed(kConventions[c], ecu)) continue;
        evidence[c] = 0;
        for (int i : std::as_const(open)) {
            weighed[c].append(weigh(items[i], kConventions[c]));
            evidence[c] += std::log(weighed[c].last().total);
        }
    }
    const double best = *std::max_element(evidence, evidence + kC);
    if (!std::isfinite(best)) return out;

    const auto &ps = purposes();
    const auto &qs = quantities();
    const auto scaleOf = [&](int q, const Convention &c) {
        return Scale{tr(qs[q].name), QString::fromUtf8(qs[q].unit), qs[q].factor > 0 ? qs[q].factor : c.rpm,
                     qs[q].offset};
    };
    struct Result { Guess guess; };
    QVector<Result> results(open.size());
    for (int k = 0; k < open.size(); ++k) {
        // One purpose can have several readings: other quantities on the axes, or
        // the axes the other way round.  They add up for the name, but the
        // factors are only certain when one reading stands out.
        struct Reading { Scale x, y, cells; double p = 0; };
        struct Sum { double p = 0; QHash<QString, Reading> readings; };
        QHash<QString, Sum> sums;
        double axis[2] = {0, 0};
        int axisQ[2] = {-1, -1}, axisC[2] = {0, 0};
        const auto add = [&](const QString &name, double p, const Purpose *purpose, const Convention &c, bool swapped) {
            Sum &s = sums[name];
            s.p += p;
            if (!purpose) return;
            Reading r;
            r.x = scaleOf(purpose->x, c);
            if (purpose->y != kNone) r.y = scaleOf(purpose->y, c);
            if (swapped) std::swap(r.x, r.y);
            r.cells = scaleOf(purpose->cells, c);
            QString key;
            for (const Scale &i : {r.x, r.y, r.cells}) key += i.name + QLatin1Char('|') + QString::number(i.factor) + QLatin1Char('|');
            r.p = s.readings.value(key).p + p;
            s.readings.insert(key, r);
        };
        double norm = 0;
        for (int c = 0; c < kC; ++c) norm += std::exp(evidence[c] - best);
        for (int c = 0; c < kC; ++c) {
            const double share = std::exp(evidence[c] - best) / norm;
            if (share < 1e-4) continue;
            const Weighed &w = weighed[c][k];
            for (int i = 0; i < ps.size(); ++i)
                for (int way = 0; way < 2; ++way)
                    if (w.purpose[way][i] > 0)
                        add(tr(ps[i].name), share * w.purpose[way][i] / w.total, &ps[i], kConventions[c], way == 1);
            if (w.temperature > 0)
                add(tr("Temperature-dependent value"), share * w.temperature / w.total, nullptr, kConventions[c], false);
            for (int q = 0; q < QCount; ++q)
                for (int side = 0; side < 2; ++side) {
                    const double p = share * (side ? w.y[q] : w.x[q]) / w.total;
                    if (p > axis[side]) { axis[side] = p; axisQ[side] = q; axisC[side] = c; }
                }
        }
        Guess g;
        if (axis[0] >= kPossible) g.x = scaleOf(axisQ[0], kConventions[axisC[0]]);
        if (axis[1] >= kPossible) g.y = scaleOf(axisQ[1], kConventions[axisC[1]]);
        for (auto s = sums.cbegin(); s != sums.cend(); ++s) {
            if (s->p < 0.1) continue;
            Option o;
            o.name = s.key();
            o.probability = s->p;
            QVector<Reading> readings(s->readings.cbegin(), s->readings.cend());
            std::sort(readings.begin(), readings.end(), [](const Reading &a, const Reading &b) { return a.p > b.p; });
            if (readings.isEmpty()) {
                o.x = g.x;
                o.y = g.y;
            } else {
                const auto use = [&o](const Reading &r) { o.x = r.x; o.y = r.y; o.cells = r.cells; };
                o.scalesSure = readings[0].p >= 0.9 * s->p;
                if (!o.scalesSure && readings[1].p >= 0.1) {
                    use(readings[1]);
                    o.probability = readings[1].p;
                    g.options.append(o);
                    o.probability = s->p;
                }
                use(readings[0]);
            }
            g.options.append(o);
        }
        std::sort(g.options.begin(), g.options.end(),
                  [](const Option &a, const Option &b) { return a.probability > b.probability; });
        if (g.options.size() > 4) g.options.resize(4);
        results[k].guess = g;
    }

    // Banks of equal maps (injection timing at several temperatures, duration
    // for several injectors) lie next to each other and support one another.
    const auto sameShape = [&](const Item &a, const Item &b) {
        return a.map->dimensions.x == b.map->dimensions.x && a.map->dimensions.y == b.map->dimensions.y
            && a.bytes == b.bytes && a.x.v == b.x.v && a.y.v == b.y.v;
    };
    QVector<int> company(open.size(), 0);
    for (int from = 0; from < open.size();) {
        int to = from + 1;
        while (to < open.size() && open[to] == open[to - 1] + 1 && sameShape(items[open[from]], items[open[to]])) ++to;
        QHash<QString, int> votes;
        for (int k = from; k < to; ++k)
            if (results[k].guess.isUseful()) ++votes[results[k].guess.options[0].name];
        for (int k = from; k < to; ++k) {
            Guess &g = results[k].guess;
            if (g.options.isEmpty()) continue;
            const int others = votes.value(g.options[0].name) - (g.isUseful() ? 1 : 0);
            if (others < 1) continue;
            company[k] = others;
            const double p = g.options[0].probability, more = 1 - (1 - p) * (others > 1 ? 0.5 : 0.7);
            for (Option &o : g.options) o.probability *= (1 - more) / qMax(1e-9, 1 - p);
            g.options[0].probability = more;
        }
        from = to;
    }

    for (int k = 0; k < open.size(); ++k) {
        const Item &it = items[open[k]];
        Guess &g = results[k].guess;
        // A defined map next door with the very same axes says more than numbers.
        for (int d : {-1, 1, -2, 2}) {
            const int n = open[k] + d;
            if (n < 0 || n >= items.size() || isOpen(*items[n].map)
                || it.x.v.size() < 4 || !sameShape(it, items[n])) continue;
            const MapInfo &m = *items[n].map;
            const auto scale = [](const QString &name, bool has, const CompuMethod &c) {
                Scale s;
                if (!has || c.type == CompuMethod::Type::RationalFunction) return s;
                s.name = name.isEmpty() ? c.unit : name;
                s.unit = c.unit;
                if (c.type == CompuMethod::Type::Linear) { s.factor = c.linA; s.offset = c.linB; }
                return s;
            };
            g.like = m.name;
            Option o;
            o.name = tr("Like %1").arg(m.name);
            o.probability = 0.7;
            o.x = scale(m.xAxis.inputName, m.xAxis.hasScaling, m.xAxis.scaling);
            o.y = scale(m.yAxis.inputName, m.yAxis.hasScaling, m.yAxis.scaling);
            o.cells = scale(m.scaling.unit, m.hasScaling, m.scaling);
            for (Option &old : g.options) old.probability *= 0.3;
            g.options.prepend(o);
            break;
        }
        if (g.isEmpty()) continue;
        g.cellsSigned = it.flipped;

        const auto axisReason = [&](const QString &letter, const AxisData &a, const Scale &s) {
            if (!s.isKnown() || a.v.isEmpty()) return;
            g.reasons << tr("%1 axis looks like %2: %3 … %4 %5").arg(letter, s.name,
                number(a.v.first() * s.factor + s.offset), number(a.v.last() * s.factor + s.offset), s.unit).trimmed();
        };
        if (!g.like.isEmpty())
            g.reasons << tr("Same size and same axes as its neighbour %1").arg(g.like);
        const bool useful = g.isUseful();
        axisReason(QStringLiteral("X"), it.x, useful ? g.options[0].x : g.x);
        axisReason(QStringLiteral("Y"), it.y, useful ? g.options[0].y : g.y);
        if (useful && g.options[0].cells.isKnown()) {
            const Scale &s = g.options[0].cells;
            g.reasons << tr("Values would be %1 … %2 %3").arg(number(it.lo * s.factor + s.offset),
                             number(it.hi * s.factor + s.offset), s.unit).trimmed();
        }
        if (useful && !g.options[0].scalesSure) {
            const Option &first = g.options[0];
            const auto other = std::find_if(g.options.cbegin() + 1, g.options.cend(),
                                            [&](const Option &o) { return o.name == first.name; });
            if (other != g.options.cend() && (other->x.name != first.x.name || other->y.name != first.y.name))
                g.reasons << (other->y.isKnown() ? tr("Uncertain: the axes could also be %1 × %2").arg(other->x.name, other->y.name)
                                                 : tr("Uncertain: the axis could also be %1").arg(other->x.name));
            else
                g.reasons << tr("Uncertain: the factors may differ");
        }
        if (company[k]) g.reasons << tr("%n neighbouring map(s) with the same axes look alike", nullptr, company[k]);
        out.insert(it.map->cellDataStart(), g);
    }
    return out;
}
