/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "SafetyCheck.h"
#include "mapvaluecodec.h"

#include <QBitArray>
#include <QJsonObject>
#include <QPoint>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace {

using mapgrid::Grid;
constexpr double kBigChangePercent = 50.0;

// Largest distance between a cell and the mean of its direct neighbours.
double bump(const Grid &g, int r, int c)
{
    double sum = 0;
    int n = 0;
    auto add = [&](int rr, int cc) {
        if (rr < 0 || cc < 0 || rr >= g.rows || cc >= g.cols) return;
        if (std::isfinite(g.at(rr, cc))) { sum += g.at(rr, cc); ++n; }
    };
    add(r - 1, c); add(r + 1, c); add(r, c - 1); add(r, c + 1);
    return n ? std::fabs(g.at(r, c) - sum / n) : 0.0;
}

// Does the cell sit at the very end of what its data type can hold?
bool atTypeLimit(const QByteArray &rom, const MapInfo &m, int r, int c, ByteOrder bo)
{
    if (MapValueCodec::isFloatingPoint(m)) return false;
    const double raw = MapValueCodec::decode(rom, mapgrid::cellOffset(m, r, c), m, bo).rawValue;
    const int bits = mapgrid::cellWidth(m) * 8;
    return m.dataSigned ? raw <= -std::ldexp(1.0, bits - 1) || raw >= std::ldexp(1.0, bits - 1) - 1
                        : raw >= std::ldexp(1.0, bits) - 1;
}

QString show(const MapInfo &m, double v)
{
    const QString s = m.hasScaling ? m.scaling.formatValue(v) : QString::number(v, 'g', 8);
    return m.hasScaling && !m.scaling.unit.isEmpty() ? s + QLatin1Char(' ') + m.scaling.unit : s;
}

} // namespace

QJsonArray SafetyCheck::rulesToJson(const QVector<Rule> &rules)
{
    QJsonArray out;
    for (const Rule &r : rules) {
        QJsonObject o{{QStringLiteral("name"), r.name}};
        if (r.hasMin)    o[QStringLiteral("min")] = r.min;
        if (r.hasMax)    o[QStringLiteral("max")] = r.max;
        if (r.hasChange) o[QStringLiteral("change")] = r.change;
        out.append(o);
    }
    return out;
}

QVector<SafetyCheck::Rule> SafetyCheck::rulesFromJson(const QJsonArray &json)
{
    QVector<Rule> out;
    for (const auto &v : json) {
        const QJsonObject o = v.toObject();
        Rule r;
        r.name = o.value(QStringLiteral("name")).toString();
        if (r.name.isEmpty()) continue;
        auto read = [&](const char *key, bool &has, double &value) {
            const auto x = o.value(QLatin1String(key));
            has = x.isDouble();
            value = x.toDouble();
        };
        read("min", r.hasMin, r.min);
        read("max", r.hasMax, r.max);
        read("change", r.hasChange, r.change);
        out.append(r);
    }
    return out;
}

void SafetyCheck::sort(QVector<Finding> &f)
{
    std::stable_sort(f.begin(), f.end(), [](const Finding &a, const Finding &b) {
        return int(a.severity) < int(b.severity);
    });
}

QVector<SafetyCheck::Finding> SafetyCheck::run(const QByteArray &original, const QByteArray &tuned,
                                               const QVector<MapInfo> &maps, ByteOrder bo,
                                               const QVector<Rule> &rules)
{
    QVector<Finding> out;
    const bool comparable = !original.isEmpty() && original.size() == tuned.size();
    if (original.isEmpty())
        out.append({Severity::Warning, tr("There is no original ROM to compare with")});
    else if (!comparable)
        out.append({Severity::Error, tr("The size differs from the original ROM (%1 instead of %2 bytes)")
                                         .arg(tuned.size()).arg(original.size())});

    QVector<QRegularExpression> patterns;
    for (const Rule &r : rules)
        patterns.append(QRegularExpression::fromWildcard(r.name, Qt::CaseInsensitive));

    QBitArray known(int(tuned.size()));              // bytes that belong to a map or an axis
    auto mark = [&](qint64 from, qint64 bytes) {
        for (qint64 i = qMax<qint64>(0, from); i < from + bytes && i < tuned.size(); ++i)
            known.setBit(int(i));
    };

    QSet<QPair<uint32_t, QString>> seen;
    QSet<uint32_t> axesSeen;
    for (const MapInfo &m : maps) {
        const auto key = qMakePair(m.address, m.name);
        if (seen.contains(key) || !mapgrid::fits(tuned, m)) continue;
        seen.insert(key);
        const int cols = mapgrid::columns(m), rows = mapgrid::rows(m), width = mapgrid::cellWidth(m);
        const int start = int(m.cellDataStart()), bytes = cols * rows * width;
        mark(m.address, qint64(start) - m.address + bytes);

        auto add = [&](Severity s, const QString &text, int r = -1, int c = -1) {
            out.append({s, text, m.name, m.address, r, c});
        };

        // ── Axes: out-of-order breakpoints break the lookup in the ECU ───
        auto checkAxis = [&](const AxisInfo &a, int n, const QString &letter) {
            if (!a.hasPtsAddress || !a.fixedValues.isEmpty() || n < 2) return;
            mark(a.ptsAddress, qint64(n) * mapgrid::cellWidth(mapgrid::axisAsMap(a, 1)));
            if (!comparable || axesSeen.contains(a.ptsAddress)) return;
            axesSeen.insert(a.ptsAddress);
            const auto before = mapgrid::axisValues(original, a, n, bo);
            const auto after  = mapgrid::axisValues(tuned, a, n, bo);
            if (before != after && mapgrid::direction(before)
                && mapgrid::direction(after) != mapgrid::direction(before))
                add(Severity::Error, tr("The breakpoints of the %1 axis are no longer in order").arg(letter));
        };
        checkAxis(m.xAxis, cols, QStringLiteral("X"));
        checkAxis(m.yAxis, rows, QStringLiteral("Y"));

        const bool edited = comparable
            && !std::equal(tuned.cbegin() + start, tuned.cbegin() + start + bytes,
                           original.cbegin() + start);
        bool hasRule = false;
        for (int i = 0; i < rules.size() && !hasRule; ++i)
            hasRule = patterns[i].match(m.name).hasMatch();
        if (!edited && !hasRule) continue;

        const Grid g = mapgrid::load(tuned, m, bo);
        const Grid o = comparable ? mapgrid::load(original, m, bo) : Grid();

        // ── User limits: checked whether or not the map was edited ───────
        for (int i = 0; i < rules.size(); ++i) {
            if (!patterns[i].match(m.name).hasMatch()) continue;
            const Rule &rule = rules[i];
            int high = 0, low = 0, much = 0;
            double worstHigh = 0, worstLow = 0, worstMuch = 0;
            QPoint pHigh, pLow, pMuch;
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c) {
                    const double v = g.at(r, c);
                    if (!std::isfinite(v)) continue;
                    if (rule.hasMax && v > rule.max && (!high++ || v > worstHigh)) { worstHigh = v; pHigh = {c, r}; }
                    if (rule.hasMin && v < rule.min && (!low++ || v < worstLow))   { worstLow = v; pLow = {c, r}; }
                    if (rule.hasChange && o.isValid() && o.at(r, c) != 0.0) {
                        const double pct = std::fabs((v - o.at(r, c)) / o.at(r, c)) * 100.0;
                        if (pct > rule.change && (!much++ || pct > worstMuch)) { worstMuch = pct; pMuch = {c, r}; }
                    }
                }
            if (high) add(Severity::Error, tr("%1 cells are above your limit of %2 (highest: %3)")
                              .arg(high).arg(show(m, rule.max), show(m, worstHigh)), pHigh.y(), pHigh.x());
            if (low)  add(Severity::Error, tr("%1 cells are below your limit of %2 (lowest: %3)")
                              .arg(low).arg(show(m, rule.min), show(m, worstLow)), pLow.y(), pLow.x());
            if (much) add(Severity::Error, tr("%1 cells changed by more than your limit of %2 % (largest: %3 %)")
                              .arg(much).arg(rule.change).arg(worstMuch, 0, 'f', 1), pMuch.y(), pMuch.x());
        }
        if (!edited) continue;

        // ── Values that look like a slip ─────────────────────────────────
        int bad = 0, limit = 0, big = 0, spikes = 0;
        double worst = 0;
        QPoint pBad, pLimit, pBig, pSpike;
        double roughest = 0, lo = INFINITY, hi = -INFINITY;
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) {
                if (!std::isfinite(o.at(r, c))) continue;
                roughest = qMax(roughest, bump(o, r, c));
                lo = qMin(lo, o.at(r, c));
                hi = qMax(hi, o.at(r, c));
            }
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) {
                const int off = int(mapgrid::cellOffset(m, r, c));
                if (tuned.mid(off, width) == original.mid(off, width)) continue;
                const double v = g.at(r, c), was = o.at(r, c);
                if (!std::isfinite(v)) { if (!bad++) pBad = {c, r}; continue; }
                if (atTypeLimit(tuned, m, r, c, bo) && !limit++) pLimit = {c, r};
                if (std::isfinite(was) && was != 0.0) {
                    const double pct = std::fabs((v - was) / was) * 100.0;
                    if (pct > kBigChangePercent && (!big++ || pct > worst)) { worst = pct; pBig = {c, r}; }
                }
                // Sticks out of its surroundings far more than anything did before.
                if (cols * rows >= 6 && bump(g, r, c) > 3.0 * roughest
                    && bump(g, r, c) > 0.1 * qMax(hi - lo, std::fabs(v) * 0.5) && !spikes++)
                    pSpike = {c, r};
            }
        if (bad)    add(Severity::Error, tr("%1 cells do not hold a valid number").arg(bad), pBad.y(), pBad.x());
        if (limit)  add(Severity::Warning, tr("%1 changed cells are at the limit of the data type")
                            .arg(limit), pLimit.y(), pLimit.x());
        if (spikes) add(Severity::Warning, tr("%1 changed cells stick out from their neighbours")
                            .arg(spikes), pSpike.y(), pSpike.x());
        if (big)    add(Severity::Warning, tr("%1 cells changed by more than %2 % (largest: %3 %)")
                            .arg(big).arg(kBigChangePercent).arg(worst, 0, 'f', 0), pBig.y(), pBig.x());
    }

    if (comparable) {
        int stray = 0;
        uint32_t first = 0;
        for (int i = 0; i < tuned.size(); ++i)
            if (tuned[i] != original[i] && !known.testBit(i) && !stray++) first = uint32_t(i);
        if (stray)
            out.append({Severity::Info,
                        tr("%1 bytes outside the known maps differ from the original, first at 0x%2. "
                           "Checksums are normally among them.").arg(stray).arg(first, 0, 16)});
    }
    sort(out);
    return out;
}
