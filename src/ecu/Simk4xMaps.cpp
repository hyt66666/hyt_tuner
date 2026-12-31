/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Simk4xMaps.h"
#include "Simk4x.h"
#include "Simk4xCode.h"
#include "edit/MapGrid.h"

#include <QHash>
#include <QMap>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <utility>

namespace {

using simk4x::Instruction;
using Role = Simk4xMaps::Role;
using Routine = Simk4xMaps::Routine;

// ── Values in registers ──────────────────────────────────────────────────────
// Several values are possible where paths through the program meet.
using Values = QVector<quint64>;                     // sorted
constexpr quint64 kConstant = quint64(1) << 60, kVariable = quint64(2) << 60;
constexpr int kMaxValues = 12;

class Pool {                                         // number ↔ values; 0 = unknown
public:
    Pool() : m_sets(1) {}
    int add(const Values &v)
    {
        if (v.isEmpty()) return 0;
        const auto it = m_index.constFind(v);
        if (it != m_index.cend()) return *it;
        m_sets.append(v);
        m_index.insert(v, int(m_sets.size()) - 1);
        return int(m_sets.size()) - 1;
    }
    int add(quint64 v) { return add(Values{v}); }
    const Values &operator[](int i) const { return m_sets[i]; }
    int join(int a, int b)
    {
        if (!a || !b || a == b) return a ? a : b;
        Values v;
        std::set_union(m_sets[a].cbegin(), m_sets[a].cend(), m_sets[b].cbegin(), m_sets[b].cend(), std::back_inserter(v));
        return v.size() > kMaxValues ? a : add(v);
    }
private:
    QVector<Values>    m_sets;
    QHash<Values, int> m_index;
};

struct State {
    int reg[16] = {};
    int rows = 0, columns = 0;                       // axes whose position is stored
    bool operator==(const State &o) const
    { return std::equal(std::begin(reg), std::end(reg), std::begin(o.reg)) && rows == o.rows && columns == o.columns; }
};

int valueAt(const QByteArray &rom, int at, int bytes)
{
    return bytes == 1 ? quint8(rom[at]) : qFromLittleEndian<quint16>(rom.constData() + at);
}

class Tracer {
public:
    Tracer(const QByteArray &rom, const QVector<Routine> &routines);
    Simk4xMaps::Trace run();

private:
    void findPages();
    void step(const Instruction &in, State &s);
    void lookup(const Routine &r, const State &s);
    QVector<Simk4xMaps::Axis> axes(const Routine &r, const State &s) const;
    int  pointer(quint64 v) const;                   // file offset in the calibration or -1
    std::optional<Simk4xMaps::Axis> axis(int header, int bytes, quint16 input) const;
    int  file(quint32 cpu) const { return int(cpu & quint32(m_rom.size() - 1)); }

    const QByteArray    &m_rom;
    int                  m_from = 0, m_to = 0;       // calibration
    QVector<Instruction> m_code;
    QVector<int>         m_at;                       // file offset / 2 → index in m_code or -1
    QHash<int, const Routine *> m_routines;          // by file offset
    int                  m_page[4] = {-1, -1, -1, -1};
    Pool                 m_pool;
    QVector<Simk4xMaps::Axis> m_axes;                // axis values in m_pool are indexes here
    struct Votes { QVector<std::pair<Simk4xMaps::Map, double>> maps; };
    QMap<int, Votes>     m_found;
};

Tracer::Tracer(const QByteArray &rom, const QVector<Routine> &routines) : m_rom(rom)
{
    const auto info = Simk4x::identify(rom);
    if (!info.ok) return;
    m_from = info.calibration;
    m_to = m_from == 0x8000 ? 0x10000 : m_from + 0x10000;
    m_code = simk4x::decode(rom, 0, m_from) + simk4x::decode(rom, m_to, int(rom.size()));
    m_at.fill(-1, rom.size() / 2 + 2);
    for (int i = 0; i < m_code.size(); ++i) m_at[m_code[i].at / 2] = i;
    QSet<int> seen;
    for (const Instruction &in : std::as_const(m_code)) {
        if (in.op != 0xDA) continue;
        const int target = file(quint32(in.arg) << 16 | in.operand);
        if (target % 2 || seen.contains(target)) continue;
        seen.insert(target);
        for (const Routine &r : routines)
            if (target + r.length <= rom.size() && Simk4xMaps::fingerprint(rom, target, r.length) == r.fingerprint)
                m_routines.insert(target, &r);
    }
    findPages();
}

// The program loads its data page pointers with constants.  Those that show
// the calibration are the ones its addresses refer to.
void Tracer::findPages()
{
    QHash<int, int> votes[4];
    for (const Instruction &in : std::as_const(m_code)) {
        if (in.op != 0xE6 || in.arg > 3 || in.operand > 0x3FF) continue;
        const int page = file(quint32(in.operand) << 14);
        if (page + 0x4000 > m_from && page < m_to) ++votes[in.arg][page];
    }
    for (int d = 0; d < 4; ++d) {
        int best = 0;
        for (auto v = votes[d].cbegin(); v != votes[d].cend(); ++v)
            if (*v > best) { best = *v; m_page[d] = v.key(); }
    }
}

int Tracer::pointer(quint64 v) const
{
    if (!(v & kConstant)) return -1;
    const int a = int(v & 0xFFFF), page = m_page[a >> 14];
    const int at = page + (a & 0x3FFF);
    return page >= 0 && at >= m_from + 0x60 && at < m_to ? at : -1;
}

std::optional<Simk4xMaps::Axis> Tracer::axis(int header, int bytes, quint16 input) const
{
    if (header + bytes > m_to) return std::nullopt;
    const int count = valueAt(m_rom, header, bytes);
    if (count < 1 || count > 64 || header + (count + 1) * bytes > m_to) return std::nullopt;
    // Sorted; a few axes that are not in use run downwards.
    bool rises = true, falls = true;
    for (int i = 2; i <= count; ++i) {
        const int step = valueAt(m_rom, header + i * bytes, bytes) - valueAt(m_rom, header + (i - 1) * bytes, bytes);
        rises &= step >= 0;
        falls &= step <= 0;
    }
    if (!rises && !falls) return std::nullopt;
    return Simk4xMaps::Axis{header + bytes, count, bytes, input};
}

void Tracer::lookup(const Routine &r, const State &s)
{
    for (const quint64 v : m_pool[s.reg[12]]) {
        const int at = pointer(v);
        if (at < 0) continue;
        const Values &rows = m_pool[s.rows], &columns = m_pool[s.columns];
        const auto vote = [&](const Simk4xMaps::Map &m, double weight) {
            if (at + m.bytes * m.columns.count * qMax(1, m.rows.count) > m_to) return;
            auto &all = m_found[at].maps;
            const auto it = std::find_if(all.begin(), all.end(), [&](const auto &x) { return x.first == m; });
            if (it != all.end()) it->second += weight;
            else all.append({m, weight});
        };
        // Where paths meet, only some of the combinations are real.
        if (r.role == Role::Curve)
            for (const quint64 x : rows) vote({at, r.bytes, m_axes[int(x)], {}}, 1.0 / rows.size());
        else
            for (const quint64 y : rows)
                for (const quint64 x : columns)
                    vote({at, r.bytes, m_axes[int(x)], m_axes[int(y)]}, 1.0 / (rows.size() * columns.size()));
    }
}

// The axes a routine for rows or columns may be called with.
QVector<Simk4xMaps::Axis> Tracer::axes(const Routine &r, const State &s) const
{
    const Values &from = m_pool[s.reg[13]];
    const quint16 input = from.size() == 1 && (from[0] & kVariable) ? quint16(from[0]) : quint16(0);
    QVector<Simk4xMaps::Axis> out;
    for (const quint64 v : m_pool[s.reg[12]])
        if (const int at = pointer(v); at >= 0)
            if (const auto a = axis(at, r.bytes, input)) out.append(*a);
    return out;
}

void Tracer::step(const Instruction &in, State &s)
{
    const int high = in.op >> 4, low = in.op & 15, n = in.arg >> 4, m = in.arg & 15;
    const bool isReg = in.arg >= 0xF0;               // operand "reg" of long instructions
    const auto forgetScratch = [&] {                 // r6 to r9 survive a call
        for (int r = 0; r < 16; ++r) if (r < 6 || r > 9) s.reg[r] = 0;
    };
    switch (in.op) {
    case 0xE6: if (isReg) s.reg[m] = m_pool.add(kConstant | in.operand); return;             // MOV reg, #word
    case 0xE0: s.reg[m] = m_pool.add(kConstant | quint64(n)); return;                        // MOV Rn, #4 bits
    case 0xF0: s.reg[n] = s.reg[m]; return;                                                  // MOV Rn, Rm
    case 0xF2: case 0xC2: case 0xD2:                                                         // MOV/MOVBZ/MOVBS reg, mem
        if (isReg) s.reg[m] = m_pool.add(kVariable | in.operand);
        return;
    case 0xF3: if (isReg) s.reg[m / 2] = m_pool.add(kVariable | in.operand); return;         // MOVB reg, mem
    case 0xF1: s.reg[n / 2] = s.reg[m / 2]; return;                                          // MOVB Rn, Rm
    case 0xC0: s.reg[m] = s.reg[n / 2]; return;                                              // MOVBZ Rn, Rm
    case 0xA8: case 0x98: case 0xD4: case 0x4C: case 0x6C: s.reg[n] = 0; return;
    case 0xA9: case 0x99: case 0xF4: s.reg[n / 2] = 0; return;
    case 0xD0: case 0x5C: case 0x7C: case 0xBC: s.reg[m] = 0; return;
    case 0xE7: if (isReg) s.reg[m / 2] = 0; return;
    case 0xE1: s.reg[m / 2] = 0; return;
    case 0xCA: case 0xBB: forgetScratch(); return;                                           // near calls
    case 0xDA: break;
    default:
        if (high >= 8 || high == 4) return;                                                  // no arithmetic, or a comparison
        if (low == 0 || low == 8) s.reg[n] = 0;
        else if (low == 1 || low == 9) s.reg[n / 2] = 0;
        else if ((low == 2 || low == 6) && isReg) s.reg[m] = 0;
        else if ((low == 3 || low == 7) && isReg) s.reg[m / 2] = 0;
        return;
    }
    // CALLS
    if (const Routine *r = m_routines.value(file(quint32(in.arg) << 16 | in.operand))) {
        if (r->role == Role::Rows || r->role == Role::Columns) {
            Values found;
            for (const Simk4xMaps::Axis &a : axes(*r, s)) {
                qsizetype i = m_axes.indexOf(a);
                if (i < 0) { i = m_axes.size(); m_axes.append(a); }
                found.append(quint64(i));
            }
            std::sort(found.begin(), found.end());
            found.erase(std::unique(found.begin(), found.end()), found.end());
            (r->role == Role::Rows ? s.rows : s.columns) = m_pool.add(found);
        }
    }
    forgetScratch();
}

Simk4xMaps::Trace Tracer::run()
{
    Simk4xMaps::Trace out;
    std::copy(std::begin(m_page), std::end(m_page), out.page);
    if (m_routines.isEmpty()) return out;
    for (auto r = m_routines.cbegin(); r != m_routines.cend(); ++r) out.routines.insert(r.key(), **r);
    const int size = int(m_code.size());
    QVector<State> before(size);
    QVector<bool> reached(size, false);
    QVector<int> work;
    const auto index = [&](int at) { return at >= 0 && at / 2 < m_at.size() && at % 2 == 0 ? m_at[at / 2] : -1; };
    for (const Instruction &in : std::as_const(m_code))
        if (in.op == 0xDA)
            if (const int i = index(file(quint32(in.arg) << 16 | in.operand)); i >= 0 && !reached[i]) {
                reached[i] = true;
                work.append(i);
            }
    const auto arrive = [&](int i, const State &s) {
        if (i < 0) return;
        State &old = before[i];
        if (!reached[i]) {
            reached[i] = true;
            old = s;
            work.append(i);
            return;
        }
        State merged = old;
        for (int r = 0; r < 16; ++r) merged.reg[r] = m_pool.join(old.reg[r], s.reg[r]);
        merged.rows = m_pool.join(old.rows, s.rows);
        merged.columns = m_pool.join(old.columns, s.columns);
        if (merged == old) return;
        old = merged;
        work.append(i);
    };
    for (int seed = 0;;) {
        if (work.isEmpty()) {
            // Code that is only reached through tables of addresses.
            while (seed < size && reached[seed]) ++seed;
            if (seed == size) break;
            reached[seed] = true;
            work.append(seed);
        }
        const int i = work.takeLast();
        const Instruction &in = m_code[i];
        State s = before[i];
        step(in, s);
        const int next = in.next();
        const auto relative = [&](quint8 words) { return next + 2 * qint8(words); };
        if (in.op == 0xDB || in.op == 0xCB || in.op == 0xFB || in.op == 0x9C) continue;      // returns, computed jump
        bool goesOn = true;
        if (in.op == 0xFA) {                                                                 // JMPS
            arrive(index(file(quint32(in.arg) << 16 | in.operand)), s);
            goesOn = false;
        } else if (in.op == 0xEA) {                                                          // JMPA
            arrive(index((in.at & ~0xFFFF) | in.operand), s);
            goesOn = in.arg >> 4;
        } else if ((in.op & 15) == 13) {                                                     // JMPR
            arrive(index(relative(in.arg)), s);
            goesOn = in.op >> 4;
        } else if (in.op == 0x8A || in.op == 0x9A || in.op == 0xAA || in.op == 0xBA) {       // JB, JNB, JBC, JNBS
            arrive(index(relative(quint8(in.operand))), s);
        }
        if (goesOn) arrive(index(next), s);
    }
    // Now that all paths are known, see what each lookup reads.
    for (int i = 0; i < size; ++i) {
        const Instruction &in = m_code[i];
        const Routine *r = in.op == 0xDA ? m_routines.value(file(quint32(in.arg) << 16 | in.operand)) : nullptr;
        if (!r) continue;
        Simk4xMaps::Lookup l{in.at, r->role, r->bytes, {}, {}};
        if (r->role == Role::Curve || r->role == Role::Map) {
            lookup(*r, before[i]);
            for (const quint64 v : m_pool[before[i].reg[12]])
                if (const int at = pointer(v); at >= 0) l.addresses.append(at);
        } else {
            l.axes = axes(*r, before[i]);
            for (const Simk4xMaps::Axis &a : std::as_const(l.axes)) l.addresses.append(a.address);
        }
        out.lookups.append(l);
    }
    for (const Votes &v : std::as_const(m_found)) {
        double best = 0;
        const Simk4xMaps::Map *winner = nullptr;
        for (const auto &[map, weight] : v.maps)
            if (weight > best + 1e-9) { best = weight; winner = &map; }
        if (winner) out.maps.append(*winner);
    }
    return out;
}

// ── Units ────────────────────────────────────────────────────────────────────

quint32 key(quint16 input, int bytes) { return quint32(input) << 8 | quint32(bytes); }

// Scalings of these ECUs.  Breakpoints are chosen by people: with the right
// scaling, far more of them are round than chance allows.
struct Common { int bytes; double factor, offset; const char *name, *unit; double step, from, to; };
constexpr Common kCommon[] = {
    {1, 0.75,      -48, "",    "°C",        10,  -48, 150},
    {1, 32,          0, "RPM", "1/min",     100,   0, 8200},
    {2, 1,           0, "RPM", "1/min",     100, 300, 8500},
    {2, 0.0211938,   0, "",    "mg/stroke", 10,    0, 1400},
    {1, 0.1016,      0, "",    "V",         0.5,   0, 26},
};
constexpr double kChance = 1e-6;

Simk4xMaps::Unit fromRoundNumbers(int bytes, const QSet<int> &raw)
{
    Simk4xMaps::Unit best;
    double bestChance = kChance;
    for (const Common &c : kCommon) {
        if (c.bytes != bytes) continue;
        const double tolerance = 1.02 * qMax(c.factor / 2, bytes == 2 && c.factor == 1 ? 0 : c.step / 100);
        const double p = qMin(1.0, 2 * tolerance / c.step);
        int all = 0, round = 0;
        double top = 0;
        bool possible = true;
        for (const int v : raw) {
            if (v == 0 || v == (bytes == 1 ? 0xFF : 0xFFFF)) continue;           // unused ends
            const double x = v * c.factor + c.offset;
            possible &= x >= c.from && x <= c.to;
            top = qMax(top, x);
            ++all;
            round += std::fabs(x - c.step * std::round(x / c.step)) <= tolerance;
        }
        // Whole numbers are round by nature; the range has to fit as well.
        if (!possible || all < 5 || (c.factor == 1 && top < 4500)) continue;
        double chance = 0;
        for (int k = round; k <= all; ++k)
            chance += std::exp(std::lgamma(all + 1) - std::lgamma(k + 1) - std::lgamma(all - k + 1)
                               + k * std::log(p) + (all - k) * std::log1p(-qMin(p, 1 - 1e-12)));
        if (chance >= bestChance) continue;
        bestChance = chance;
        best.name = QString::fromLatin1(c.name);
        best.scaling.type = CompuMethod::Type::Linear;
        best.scaling.linA = c.factor;
        best.scaling.linB = c.offset;
        best.scaling.unit = QString::fromUtf8(c.unit);
    }
    return best;
}

} // namespace

const QVector<Simk4xMaps::Routine> &Simk4xMaps::knownRoutines()
{
    static const QVector<Routine> all = {
        { 72, 0x6050928219B2A999ull, Role::Rows, 2},
        { 74, 0x32D343A35DBB4D7Bull, Role::Rows, 1},
        { 82, 0xEC3C6B65D9EE85B7ull, Role::Columns, 1},
        { 82, 0x5CD641AC919937A4ull, Role::Columns, 2},
        {186, 0xAB16472774F2530Full, Role::Map, 1},
        { 50, 0x0E6DEE2E7972D41Aull, Role::Curve, 2},
        { 50, 0xA20B1B510CA33C26ull, Role::Curve, 1},
        {182, 0x2A5DC614ECE0AE9Dull, Role::Map, 2},
        { 52, 0x8057EFFAA8460713ull, Role::Columns, 1},
        { 12, 0xF9BD163B67654BB6ull, Role::Curve, 2},
        { 26, 0x0E5FE42007D9B9AEull, Role::Map, 2},
        { 44, 0x4AEE1B23B6F513ADull, Role::Rows, 1},
        { 44, 0x13BC585068D70A07ull, Role::Rows, 2},
        { 24, 0x0380BA177E6F96FFull, Role::Map, 1},
        { 10, 0xA8671C72AF35B9A1ull, Role::Curve, 1},
    };
    return all;
}

quint64 Simk4xMaps::fingerprint(const QByteArray &rom, int from, int length)
{
    quint64 h = 14695981039346656037ull;
    const auto add = [&](quint8 b) { h = (h ^ b) * 1099511628211ull; };
    int i = from;
    while (i < from + length && i + 1 < rom.size()) {
        const quint8 op = quint8(rom[i]), low = op & 15;
        const bool flag = low >= 14;                 // clears or sets one
        add(flag ? low : op);
        add(flag || op == 0x8A || op == 0x9A || op == 0xAA || op == 0xBA ? 0 : quint8(rom[i + 1]));
        i += simk4x::isLong(op) ? 4 : 2;
    }
    return i == from + length ? h : 0;
}

Simk4xMaps::Trace Simk4xMaps::trace(const QByteArray &rom, const QVector<Routine> &routines)
{
    return Tracer(rom, routines).run();
}

Simk4xMaps::Units::Units(const QByteArray &rom, const QVector<Map> &maps, const QVector<MapInfo> &defined)
{
    QHash<int, QSet<quint32>> inputs;                // by address of the axis
    QHash<quint32, QSet<int>> values;
    for (const Map &m : maps)
        for (const Axis *a : {&m.columns, &m.rows}) {
            if (!a->count || !a->input) continue;
            inputs[a->address].insert(key(a->input, a->bytes));
            for (int i = 0; i < a->count; ++i) values[key(a->input, a->bytes)].insert(valueAt(rom, a->address + i * a->bytes, a->bytes));
        }

    // What the definitions say.  Those with a unit count more, and variables
    // with contradicting definitions stay unknown.
    struct Claim { Unit unit; int weight = 0; bool contradicted = false, table = false; };
    QHash<quint32, Claim> claims;
    QHash<quint32, QString> names;                   // of quantities without a known unit
    const auto claim = [&](int address, int bytes, const CompuMethod &c, QString name, bool table = false) {
        if (c.type == CompuMethod::Type::RationalFunction) return;
        const double a = c.type == CompuMethod::Type::Linear ? c.linA : 1, b = c.type == CompuMethod::Type::Linear ? c.linB : 0;
        const int weight = 2 * !c.unit.isEmpty() + (a != 1 || b != 0);
        if (!weight || a == 0) return;
        if (name == c.unit) name.clear();
        Unit u{c, name, true};
        if (!m_axes.contains(address) || (m_axes[address].scaling.unit.isEmpty() && !c.unit.isEmpty())) m_axes.insert(address, u);
        for (const quint32 k : inputs.value(address)) {
            if (int(k & 0xFF) != bytes) continue;
            Claim &old = claims[k];
            if (weight > old.weight) {
                const QString before = old.table ? QString() : old.unit.name;
                old = {u, weight, false, table};
                if (u.name.isEmpty()) old.unit.name = before;
                continue;
            }
            if (old.unit.name.isEmpty() && !table) old.unit.name = u.name;      // "rpm 16 axis" names the table
            if (weight < old.weight) continue;
            const CompuMethod &o = old.unit.scaling;
            const double oa = o.type == CompuMethod::Type::Linear ? o.linA : 1, ob = o.type == CompuMethod::Type::Linear ? o.linB : 0;
            old.contradicted |= std::fabs(oa - a) > 0.01 * std::fabs(a) || std::fabs(ob - b) > 0.01 * qMax(1.0, std::fabs(b));
        }
    };
    for (const MapInfo &m : defined) {
        if (m.hasScaling || !m.scaling.unit.isEmpty())           // the axis itself may be defined as a table
            claim(int(m.cellDataStart()), mapgrid::cellWidth(m), m.scaling, m.scaling.unit.isEmpty() ? m.name : QString(), true);
        for (const AxisInfo *a : {&m.xAxis, &m.yAxis})
            if (a->hasPtsAddress && !a->hasScaling && !a->inputName.isEmpty()) {
                for (const quint32 k : inputs.value(int(a->ptsAddress)))
                    if (!names.contains(k)) names.insert(k, a->inputName);
            } else if (a->hasPtsAddress && a->hasScaling)
                claim(int(a->ptsAddress), mapgrid::cellWidth(mapgrid::axisAsMap(*a, 1)), a->scaling, a->inputName);
    }
    for (auto c = claims.cbegin(); c != claims.cend(); ++c)
        if (!c->contradicted) m_units.insert(c.key(), c->unit);
    for (auto v = values.cbegin(); v != values.cend(); ++v) {
        if (claims.contains(v.key())) continue;
        if (const Unit u = fromRoundNumbers(int(v.key() & 0xFF), *v); u.isKnown()) m_units.insert(v.key(), u);
    }
    for (auto n = names.cbegin(); n != names.cend(); ++n)
        if (!m_units.contains(n.key())) m_units.insert(n.key(), {{}, *n, true});
    // The byte behind a known word is its upper half.
    for (auto v = values.cbegin(); v != values.cend(); ++v) {
        const quint16 input = quint16(v.key() >> 8);
        if ((v.key() & 0xFF) != 1 || input % 2 == 0 || m_units.contains(v.key())) continue;
        Unit u = m_units.value(key(input - 1, 2));
        if (!u.isKnown()) continue;
        u.scaling.linA = 256 * (u.scaling.type == CompuMethod::Type::Linear ? u.scaling.linA : 1);
        u.scaling.type = CompuMethod::Type::Linear;
        m_units.insert(v.key(), u);
    }
}

Simk4xMaps::Unit Simk4xMaps::Units::of(const Axis &axis) const
{
    const Unit all = axis.input ? m_units.value(key(axis.input, axis.bytes)) : Unit();
    if (const auto a = m_axes.constFind(axis.address); a != m_axes.cend()) {
        Unit u = *a;
        if (u.name.isEmpty()) u.name = all.name;
        return u;
    }
    return all;
}

QStringList Simk4xMaps::correct(const QByteArray &rom, const QVector<Map> &maps, QVector<MapInfo> &defined)
{
    QStringList changed;
    QHash<int, const Map *> byAddress;
    QHash<int, const Axis *> byHeader;
    for (const Map &m : maps) {
        byAddress.insert(m.address, &m);
        for (const Axis *a : {&m.columns, &m.rows}) if (a->count) byHeader.insert(a->address - a->bytes, a);
    }
    // Axes defined as a table: the number of points in front is not a point.
    for (MapInfo &m : defined) {
        const Axis *a = byHeader.value(int(m.cellDataStart()));
        if (!a || a->bytes != mapgrid::cellWidth(m) || m.dimensions.x * m.dimensions.y != a->count) continue;
        m.address += uint32_t(a->bytes);
        m.rawAddress += uint32_t(a->bytes);
        changed << m.name;
    }
    const Units units(rom, maps, defined);
    for (MapInfo &m : defined) {
        const Map *real = byAddress.value(int(m.cellDataStart()));
        if (!real || real->bytes != mapgrid::cellWidth(m) || m.columnMajor) continue;
        const bool curve = real->rows.count == 0;
        const int columns = m.dimensions.x, rows = m.dimensions.y;
        const bool upright = curve && columns == 1 && rows > 1;              // points below each other
        if (!curve && columns != real->columns.count) continue;              // a layout that is not understood
        bool same = curve ? columns * rows == real->columns.count : rows == real->rows.count;
        if (curve && columns > 1 && rows > 1) continue;
        const auto use = [&](AxisInfo &axis, const Axis &a) {
            const int width = mapgrid::cellWidth(mapgrid::axisAsMap(axis, 1));
            if (axis.hasPtsAddress && int(axis.ptsAddress) == a.address && width == a.bytes) {
                axis.ptsCount = a.count;
                return;
            }
            same = false;
            // Off by the number of points only: unit and scaling are right.
            const bool near = axis.hasPtsAddress && int(axis.ptsAddress) == a.address - a.bytes && width == a.bytes;
            const Unit u = units.of(a);
            AxisInfo fixed;
            if (near) fixed = axis;
            else if (u.isKnown() || u.sure) {
                fixed.inputName = u.name.isEmpty() ? u.scaling.unit : u.name;
                fixed.scaling = u.scaling;
                fixed.hasScaling = true;
            }
            fixed.hasPtsAddress = true;
            fixed.ptsAddress = uint32_t(a.address);
            fixed.ptsCount = a.count;
            fixed.ptsDataSize = a.bytes;
            fixed.ptsDataType = a.bytes == 1 ? 1 : 3;                        // 8 bits, 16 bits low byte first
            fixed.ptsSigned = fixed.ptsBigEndian = false;
            axis = fixed;
        };
        use(upright ? m.yAxis : m.xAxis, real->columns);
        if (!curve) use(m.yAxis, real->rows);
        if (same) continue;
        if (curve) (upright ? m.dimensions.y : m.dimensions.x) = real->columns.count;
        else m.dimensions.y = real->rows.count;
        m.length = m.dimensions.x * m.dimensions.y * real->bytes;
        changed << m.name;
    }
    return changed;
}
