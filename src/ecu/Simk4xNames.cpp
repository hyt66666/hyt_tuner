/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Simk4xNames.h"
#include "SiemensNames.h"
#include "Simk4xFixes.h"
#include "edit/MapGrid.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {

using Map = Simk4xMaps::Map;
using Axis = Simk4xMaps::Axis;
using Reference = Simk4xNames::Reference;

constexpr double kNever = -std::numeric_limits<double>::infinity();
constexpr double kClear = 0.3;                       // lead over any other way to place a name

struct Grid {                                        // names × maps
    int maps = 0;
    QVector<double> v;
    Grid(int names, int m, double fill) : maps(m), v(qsizetype(names) * m, fill) {}
    double &at(int n, int m) { return v[qsizetype(n) * maps + m]; }
    double at(int n, int m) const { return v[qsizetype(n) * maps + m]; }
};

// The best way to give names to maps without changing the order of either.
struct Fit {
    double best = 0;
    QVector<int> mapOf;                              // by name, -1: none
    Grid before, after;                              // scores of the parts around a pair
    const Grid &score;

    Fit(const Grid &s, int names, int maps)
        : mapOf(names, -1), before(names + 1, maps + 1, 0), after(names + 1, maps + 1, 0), score(s)
    {
        for (int n = names - 1; n >= 0; --n)
            for (int m = maps - 1; m >= 0; --m)
                after.at(n, m) = std::max({after.at(n + 1, m), after.at(n, m + 1), s.at(n, m) + after.at(n + 1, m + 1)});
        for (int n = 1; n <= names; ++n)
            for (int m = 1; m <= maps; ++m)
                before.at(n, m) = std::max({before.at(n - 1, m), before.at(n, m - 1), s.at(n - 1, m - 1) + before.at(n - 1, m - 1)});
        best = after.at(0, 0);
        for (int n = 0, m = 0; n < names && m < maps;) {
            if (s.at(n, m) != kNever && std::fabs(s.at(n, m) + after.at(n + 1, m + 1) - after.at(n, m)) < 1e-9) mapOf[n++] = m++;
            else if (after.at(n, m) == after.at(n + 1, m)) ++n;
            else ++m;
        }
    }
    // Best result if this name goes to this map.
    double through(int n, int m) const { return before.at(n, m) + score.at(n, m) + after.at(n + 1, m + 1); }
    double lead(int n) const
    {
        const int m = mapOf[n];
        double other = best - score.at(n, m);
        for (int i = 0; i < score.maps; ++i) if (i != m) other = qMax(other, through(n, i));
        for (int i = 0; i < mapOf.size(); ++i) if (i != n) other = qMax(other, through(i, m));
        return best - other;
    }
};

struct Shape { int columns, rows; };
Shape shapeOf(const Map &m) { return {m.columns.count, m.rows.count}; }

QVector<Axis> axesOf(const Map &m)                   // in the order of the name
{
    return m.rows.count ? QVector<Axis>{m.rows, m.columns} : QVector<Axis>{m.columns};
}

// Which variable each quantity is read from, as learnt from the pairs so far.
class Variables {
public:
    void learn(const QStringList &quantities, const Map &map)
    {
        const auto axes = axesOf(map);
        if (axes.size() != quantities.size()) return;
        for (qsizetype i = 0; i < axes.size(); ++i) {
            const quint32 v = variable(axes[i]);
            ++m_quantity[quantities[i]];
            ++m_variable[v];
            ++m_both[{quantities[i], v}];
        }
    }
    int count(const QString &q) const { return m_quantity.value(q); }
    int count(const Axis &a) const { return m_variable.value(variable(a)); }
    int both(const QString &q, const Axis &a) const { return m_both.value({q, variable(a)}); }
private:
    static quint32 variable(const Axis &a) { return quint32(a.input) << 8 | quint32(a.bytes); }
    QHash<QString, int> m_quantity;
    QHash<quint32, int> m_variable;
    QHash<QPair<QString, quint32>, int> m_both;
};

// Same quantity, other resolution.
QStringList quantitiesOf(const QString &name)
{
    static const QRegularExpression resolution(QStringLiteral("_32$"));
    QStringList out = SiemensNames::axes(name);
    for (QString &q : out) q.remove(resolution);
    return out;
}

// First round: only maps of the same size.
double sameSize(const Reference &r, const QStringList &q, const Map &m, const Variables &known)
{
    if (r.bytes != m.bytes || r.columns != m.columns.count || r.rows != m.rows.count) return kNever;
    double s = r.rows ? 1.8 : 1.3;
    const auto axes = axesOf(m);
    if (q.size() != axes.size()) return s;
    for (qsizetype i = 0; i < axes.size(); ++i) {
        if (!axes[i].input || !known.count(q[i])) continue;
        if (const int both = known.both(q[i], axes[i])) s += 1.5 * both / known.count(q[i]);
        else s -= known.count(axes[i]) >= 2 && known.count(q[i]) >= 2 ? 1.0 : 0.2;
    }
    return s;
}

// Second round, between the names that are settled: maps grow and shrink from
// version to version, and curves become maps.
double anySize(const Reference &r, const QStringList &q, const Map &m, const Variables &known)
{
    if (r.bytes != m.bytes) return kNever;
    const Shape s = shapeOf(m);
    const bool same = r.columns == s.columns && r.rows == s.rows;
    const auto axes = axesOf(m);
    if (q.size() == axes.size() && (r.rows > 0) == (s.rows > 0)) {
        int agree = 0, differ = 0;
        for (qsizetype i = 0; i < axes.size(); ++i) {
            if (known.both(q[i], axes[i])) ++agree;
            else if (axes[i].input && known.count(axes[i]) >= 2) ++differ;
        }
        if (same) return 2 + agree - 1.5 * differ;
        if (differ) return kNever;
        const int alike = (r.columns == s.columns) + (r.rows == s.rows);
        if (agree == axes.size()) return 1 + 0.4 * agree + 0.2 * alike;
        return agree ? 0.3 + 0.3 * agree : r.rows && alike ? 0.5 : kNever;
    }
    if (same) return 1.2;
    if (q.size() == 1 && axes.size() == 2 && known.both(q[0], axes[0])) return 1.0;
    return kNever;
}

QString sharedStart(const QStringList &names)
{
    const QStringList first = SiemensNames::words(names.first());
    qsizetype n = first.size();
    for (const QString &name : names) {
        const QStringList w = SiemensNames::words(name);
        qsizetype i = 0;
        while (i < n && i < w.size() && w[i] == first[i]) ++i;
        n = i;
    }
    return n ? names.first().left(3) + first.mid(0, n).join(QLatin1Char('_')) : QString();
}

AxisInfo axisInfo(const Axis &a, const QString &quantity, const Simk4xMaps::Units &units)
{
    AxisInfo out;
    out.hasPtsAddress = true;
    out.ptsAddress = uint32_t(a.address);
    out.ptsCount = a.count;
    out.ptsDataSize = a.bytes;
    out.ptsDataType = a.bytes == 1 ? 1 : 3;                              // 8 bits, 16 bits low byte first
    const auto named = quantity.isEmpty() ? SiemensNames::Quantity() : SiemensNames::axis(quantity, a.bytes);
    const Simk4xMaps::Unit unit = units.of(a);
    out.inputName = !named.name.isEmpty() ? named.name : !quantity.isEmpty() ? quantity : unit.name.isEmpty() ? unit.scaling.unit : unit.name;
    const auto factor = [](const CompuMethod &c) { return c.type == CompuMethod::Type::Linear ? c.linA : 1.0; };
    // Definitions may use another unit, percent instead of degrees say.
    if (unit.isKnown() && !unit.scaling.unit.isEmpty()
        && (!named.hasScaling || (unit.sure && std::fabs(factor(unit.scaling) - factor(named.scaling)) > 0.02 * std::fabs(factor(named.scaling))))) {
        out.scaling = unit.scaling;
        out.hasScaling = true;
    } else if (named.hasScaling) {
        out.scaling = named.scaling;
        out.hasScaling = true;
    }
    return out;
}

} // namespace

QVector<Simk4xNames::Reference> Simk4xNames::references(const QVector<MapInfo> &maps)
{
    static const QRegularExpression name(QStringLiteral("^I[PD]_\\w+$"), QRegularExpression::CaseInsensitiveOption);
    QVector<Reference> out;
    for (const MapInfo &m : maps) {
        if (!name.match(m.name).hasMatch()) continue;
        const int x = mapgrid::columns(m), y = mapgrid::rows(m);
        const bool curve = x == 1 || y == 1;
        out.append({m.name.toUpper(), int(m.cellDataStart()), mapgrid::cellWidth(m), curve ? qMax(x, y) : x, curve ? 0 : y,
                    m.scaling, m.hasScaling});
    }
    std::stable_sort(out.begin(), out.end(), [](const Reference &a, const Reference &b) { return a.address < b.address; });
    return out;
}

QVector<Simk4xNames::Named> Simk4xNames::assign(const QVector<Map> &maps, const QVector<Reference> &references)
{
    const int N = int(references.size()), M = int(maps.size());
    if (!N || !M) return {};
    QVector<QStringList> quantities;
    for (const Reference &r : references) quantities << quantitiesOf(r.name);

    Variables known;
    QVector<int> settled(N, -1);
    for (int round = 0; round < 6; ++round) {
        Grid score(N, M, kNever);
        for (int n = 0; n < N; ++n)
            for (int m = 0; m < M; ++m) score.at(n, m) = sameSize(references[n], quantities[n], maps[m], known);
        const Fit fit(score, N, M);
        known = {};
        settled.fill(-1);
        for (int n = 0; n < N; ++n) {
            if (fit.mapOf[n] < 0) continue;
            const double lead = fit.lead(n);
            if (round == 0 || lead > kClear) known.learn(quantities[n], maps[fit.mapOf[n]]);
            if (lead > 0.9) settled[n] = fit.mapOf[n];
        }
    }
    known = {};
    for (int n = 0; n < N; ++n) if (settled[n] >= 0) known.learn(quantities[n], maps[settled[n]]);

    Grid score(N, M, kNever);
    QSet<int> taken;
    for (const int m : std::as_const(settled)) if (m >= 0) taken.insert(m);
    for (int n = 0; n < N; ++n)
        for (int m = 0; m < M; ++m) {
            if (settled[n] >= 0 ? settled[n] != m : taken.contains(m)) continue;
            score.at(n, m) = anySize(references[n], quantities[n], maps[m], known) + 2 * (settled[n] == m);
        }
    const Fit fit(score, N, M);

    QVector<Named> out;
    for (int n = 0; n < N; ++n) {
        const int m = fit.mapOf[n];
        if (m < 0) continue;
        const Shape s = shapeOf(maps[m]);
        const bool same = references[n].columns == s.columns && references[n].rows == s.rows;
        Named named{m, n, same ? Certainty::Sure : Certainty::Resized, {}};
        if (fit.lead(n) < kClear) {
            // Equally good for several.  If there are as many names as maps,
            // it is one of them.
            QSet<int> names{n}, places{m};
            for (bool grew = true; grew;) {
                grew = false;
                for (int i = 0; i < N; ++i)
                    for (int j = 0; j < M; ++j) {
                        if (names.contains(i) == places.contains(j) || score.at(i, j) == kNever || fit.through(i, j) < fit.best - kClear) continue;
                        names.insert(i);
                        places.insert(j);
                        grew = true;
                    }
            }
            if (places.size() > names.size()) continue;
            QList<int> order = names.values();
            std::sort(order.begin(), order.end());
            for (const int i : std::as_const(order)) named.possible << references[i].name;
            if (sharedStart(named.possible).isEmpty()) continue;
            named.certainty = Certainty::Group;
        }
        out.append(named);
    }
    return out;
}

Simk4xNames::Applied Simk4xNames::apply(const QByteArray &rom, const QVector<MapInfo> &from, const QString &version,
                                        QVector<MapInfo> &defined)
{
    Applied out;
    const QVector<Map> maps = Simk4xMaps::find(rom);
    const QVector<Reference> refs = references(from);
    const Simk4xMaps::Units units(rom, maps, defined);
    QHash<int, int> existing;
    for (int i = 0; i < defined.size(); ++i) existing.insert(int(defined[i].cellDataStart()), i);
    const QVector<Named> all = assign(maps, refs);
    // What the variables hold, for axes whose name is not known otherwise.
    QHash<quint32, QHash<QString, int>> votes;
    const auto variable = [](const Axis &a) { return quint32(a.input) << 8 | quint32(a.bytes); };
    for (const Named &n : all) {
        const QStringList by = quantitiesOf(refs[n.reference].name);
        const auto axes = axesOf(maps[n.map]);
        if (n.certainty != Certainty::Sure || by.size() != axes.size()) continue;
        for (qsizetype i = 0; i < axes.size(); ++i) if (axes[i].input) ++votes[variable(axes[i])][by[i]];
    }
    const auto usual = [&](const Axis &a) {
        const auto v = votes.constFind(variable(a));
        if (v == votes.cend() || !a.input) return QString();
        QString best;
        for (auto q = v->cbegin(); q != v->cend(); ++q)
            if (best.isEmpty() || *q > v->value(best) || (*q == v->value(best) && q.key() < best)) best = q.key();
        return best;
    };
    QSet<int> named;
    for (const Named &n : all) {
        const Map &map = maps[n.map];
        const Reference &r = refs[n.reference];
        const bool group = n.certainty == Certainty::Group;
        const QString name = group ? QStringLiteral("%1_… %2").arg(sharedStart(n.possible), QString::number(map.address, 16).toUpper()) : r.name;
        const QStringList by = group ? QStringList() : SiemensNames::axes(r.name);
        const bool curve = map.rows.count == 0;
        const auto quantity = [&](bool column) {
            return by.size() == (curve ? 1 : 2) ? by[column && !curve ? 1 : 0] : usual(column ? map.columns : map.rows);
        };
        named.insert(map.address);

        MapInfo m;
        m.xAxis = axisInfo(map.columns, quantity(true), units);
        if (!curve) m.yAxis = axisInfo(map.rows, quantity(false), units);
        m.scaling = r.scaling;
        m.hasScaling = r.hasScaling;
        m.scaling.unit = SiemensNames::cellUnit(name, r.scaling);

        if (const auto old = existing.constFind(map.address); old != existing.cend()) {
            MapInfo &have = defined[*old];
            if (group || mapgrid::cellWidth(have) != map.bytes) continue;
            bool filled = false;
            const auto fill = [&](AxisInfo &axis, const AxisInfo &known) {
                if (axis.ptsAddress != known.ptsAddress || !axis.hasPtsAddress || known.inputName.isEmpty()) return;
                if (axis.hasScaling && !axis.scaling.unit.isEmpty()) return;
                const AxisInfo before = axis;
                axis.inputName = known.inputName;
                if (known.hasScaling) { axis.scaling = known.scaling; axis.hasScaling = true; }
                filled |= before.inputName != axis.inputName || before.scaling.unit != axis.scaling.unit;
            };
            const bool upright = curve && have.dimensions.x == 1;
            fill(upright ? have.yAxis : have.xAxis, m.xAxis);
            if (!curve) fill(have.yAxis, m.yAxis);
            const auto factor = [](const CompuMethod &c) { return c.type == CompuMethod::Type::Linear ? c.linA : 1.0; };
            if (!have.hasScaling && have.scaling.unit.isEmpty() && m.hasScaling) {
                have.scaling = m.scaling;
                filled = have.hasScaling = true;
            } else if (have.scaling.unit.isEmpty() && !m.scaling.unit.isEmpty()
                       && std::fabs(factor(have.scaling) - factor(m.scaling)) <= 0.01 * std::fabs(factor(m.scaling))) {
                have.scaling.unit = m.scaling.unit;
                filled = true;
            }
            if (SiemensNames::of(have).isEmpty()) {
                have.description += (have.description.isEmpty() ? QString() : QStringLiteral("\n")) + r.name;
                filled = true;
            }
            if (filled) out.completed << have.name;
            continue;
        }

        m.name = name;
        m.type = curve ? QStringLiteral("CURVE") : QStringLiteral("MAP");
        m.address = m.rawAddress = uint32_t(map.address);
        m.dimensions = {map.columns.count, qMax(1, map.rows.count)};
        m.dataSize = map.bytes;
        m.length = m.dimensions.x * m.dimensions.y * map.bytes;
        m.cellDataType = map.bytes == 1 ? 1 : 3;
        m.folderPath = SiemensNames::group(name);
        const auto size = [](int columns, int rows) { return QStringLiteral("%1×%2").arg(columns).arg(qMax(1, rows)); };
        switch (n.certainty) {
        case Certainty::Sure:
            m.linkConfidence = 95;
            m.description = tr("Named after %1; order, size and axes agree").arg(version);
            ++out.sure;
            break;
        case Certainty::Resized:
            m.linkConfidence = 80;
            m.description = tr("Named after %1 by order and axes; its size there is %2").arg(version, size(r.columns, r.rows));
            ++out.resized;
            break;
        case Certainty::Group:
            m.linkConfidence = 50;
            m.description = tr("Named after %1; one of: %2").arg(version, n.possible.join(QStringLiteral(", ")));
            ++out.group;
            break;
        }
        defined.append(m);
    }
    out.fixed = Simk4xFixes::apply(defined);
    for (const Map &m : maps) out.unnamed += !named.contains(m.address) && !existing.contains(m.address);
    return out;
}
