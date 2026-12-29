/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "MapOverlay.h"
#include "UnitNormalizer.h"

#include <cmath>
#include <limits>

namespace datalog {

namespace {

double sample(const LogTable &log, const MapOverlay::Channel &ch, int row)
{
    double best = std::numeric_limits<double>::quiet_NaN();
    for (int col : ch.columns) {
        if (col < 0 || col >= log.data.size() || row >= log.data[col].size()) continue;
        const double v = log.data[col][row];
        if (std::isfinite(v) && !(std::fabs(v) <= std::fabs(best))) best = v;
    }
    return best * ch.factor;
}

int nearest(const QVector<double> &axis, double v)
{
    int best = 0;
    for (int i = 1; i < axis.size(); ++i)
        if (std::fabs(axis[i] - v) < std::fabs(axis[best] - v)) best = i;
    return best;
}

bool beyond(const QVector<double> &axis, double v)
{
    return axis.size() > 1 && (v < qMin(axis.first(), axis.last())
                               || v > qMax(axis.first(), axis.last()));
}

} // namespace

MapOverlay::Result MapOverlay::compute(const LogTable &log, const QVector<double> &xs,
                                       const QVector<double> &ys, const Channel &x,
                                       const Channel &y, const Channel &value,
                                       const QVector<Pull> *pulls)
{
    Result res;
    if (xs.isEmpty() || !x.isValid() || (!ys.isEmpty() && !y.isValid())) return res;
    res.cols = int(xs.size());
    res.rows = qMax(1, int(ys.size()));
    res.cells.resize(res.cols * res.rows);

    auto range = [&](int from, int to) {
        for (int i = qMax(0, from); i <= to && i < log.rowCount(); ++i) {
            const double vx = sample(log, x, i);
            const double vy = ys.isEmpty() ? 0.0 : sample(log, y, i);
            const double v  = value.isValid() ? sample(log, value, i) : 0.0;
            if (!std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(v)) continue;
            ++res.used;
            if (beyond(xs, vx) || beyond(ys, vy)) ++res.outside;
            Cell &c = res.cells[(ys.isEmpty() ? 0 : nearest(ys, vy)) * res.cols + nearest(xs, vx)];
            if (!c.count || v < c.min) { c.min = v; c.timeMin = log.timeMs[i]; }
            if (!c.count || v > c.max) { c.max = v; c.timeMax = log.timeMs[i]; }
            c.sum += v;
            ++c.count;
        }
    };
    if (pulls)
        for (const Pull &p : *pulls) range(p.rowStart, p.rowEnd);
    else
        range(0, log.rowCount() - 1);
    return res;
}

Signal MapOverlay::guessSignal(const QString &inputName, const QString &unit)
{
    const QString n = inputName.toLower();
    auto has = [&](std::initializer_list<const char *> parts) {
        for (const char *p : parts)
            if (n.contains(QLatin1String(p))) return true;
        return false;
    };
    // Names first: they are more specific than units.
    if (has({"nmot", "n_mot", "neng", "epm_n", "rpm", "drehzahl"})) return Signal::EngineRpm;
    if (has({"lambda", "lamsoni", "lamsbg"}))                 return Signal::LambdaActual;
    if (has({"prail", "p_rail", "railp", "rail_p"}))          return Signal::RailPressureActual;
    if (has({"pvdkds", "psr_w", "plsol", "pvd", "boost", "pim", "ladedr"}))
        return Signal::IntakeManifoldPressure;
    if (n == QLatin1String("rl") || has({"rl_w", "rlsol", "load", "last"})) return Signal::RelativeLoad;
    if (has({"wdk", "throttle"}))                             return Signal::ThrottlePosition;
    if (has({"wped", "pedal"}))                               return Signal::AcceleratorPedal;
    if (has({"tans", "tint", "ansaug"}))                      return Signal::IntakeAirTemp;
    if (has({"tmot", "tkw", "coolant"}))                      return Signal::CoolantTemp;
    if (has({"vfzg", "v_fzg", "speed", "geschw"}))            return Signal::VehicleSpeed;

    // A unit alone is only conclusive for engine speed.
    return normalizeUnit(unit).canonical == CanonicalUnit::Rpm ? Signal::EngineRpm
                                                               : Signal::Unknown;
}

double MapOverlay::unitFactor(const QString &from, const QString &to)
{
    const UnitInfo a = normalizeUnit(from), b = normalizeUnit(to);
    if (a.canonical != b.canonical || a.canonical == CanonicalUnit::Unknown || b.scale == 0.0)
        return 1.0;
    return a.scale / b.scale;
}

} // namespace datalog
