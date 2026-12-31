/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Simk4xProgram.h"
#include "Simk4x.h"
#include "Simk4xCode.h"

#include <QtEndian>
#include <algorithm>
#include <tuple>

using Flow = C167::Flow;

Simk4xProgram::Simk4xProgram(const QByteArray &rom, const QVector<Simk4xMaps::Routine> &routines) : m_rom(rom)
{
    const auto info = Simk4x::identify(rom);
    if (!info.ok) return;
    m_from = info.calibration;
    m_to = m_from == 0x8000 ? 0x10000 : m_from + 0x10000;
    m_trace = Simk4xMaps::trace(rom, routines);
    for (int i = 0; i < m_trace.lookups.size(); ++i) {
        const auto &l = m_trace.lookups[i];
        m_lookupAt.insert(l.call, i);
        for (const auto &a : l.axes) m_headers.insert(a.address - a.bytes, a.address);
    }
    findRows();
    findUses();
}

void Simk4xProgram::findRows()
{
    // Follow the program from everything that is called, most often called
    // first.  Where data was misread as a call, the place is mostly taken.
    const int size = int(m_rom.size());
    enum : quint8 { Free, Start, Inside };
    QVector<quint8> used(size / 2 + 2, Free);
    QHash<int, int> called;
    QVector<std::pair<int, int>> calls;                      // place, target
    for (const auto &in : simk4x::decode(m_rom, 0, m_from) + simk4x::decode(m_rom, m_to, size))
        if (in.op == 0xDA) {
            const int target = int((quint32(in.arg) << 16 | in.operand) & quint32(size - 1));
            ++called[target];
            calls.append({in.at, target});
        }
    QVector<int> targets = called.keys();
    std::sort(targets.begin(), targets.end(), [&](int a, int b) { return std::pair(-called[a], a) < std::pair(-called[b], b); });
    const auto isProgram = [&](int at) { return at >= 0 && at % 2 == 0 && at + 2 <= size && (at < m_from || at >= m_to); };
    // Parts that are only reached through tables of addresses show themselves
    // by calling something: data does not look like that by chance.
    for (const auto &[at, target] : std::as_const(calls))
        if (called[target] > 3) targets.append(at);
    const auto isFill = [&](int at) { return at + 4 <= size && qFromLittleEndian<quint32>(m_rom.constData() + at) == 0xFFFFFFFFu; };
    for (const int target : std::as_const(targets)) {
        // A way that ends in something that is no program was none.
        QVector<int> work{target}, seen;
        bool real = true;
        const auto mark = [&](int at, quint8 what) { used[at / 2] = what; seen.append(at / 2); };
        while (!work.isEmpty() && real) {
            for (int at = work.takeLast(); real && isProgram(at) && used[at / 2] == Free;) {
                C167::Extend state;                          // does not matter for the way
                const C167::Line l = C167::decode(m_rom, at, state);
                real = !l.name.isEmpty() && !isFill(at) && (l.length == 2 || used[at / 2 + 1] == Free);
                if (!real) break;
                mark(at, Start);
                if (l.length == 4) mark(at + 2, Inside);
                if (l.target >= 0) work.append(l.target);
                if (l.flow == Flow::Jump || l.flow == Flow::Return) break;
                at += l.length;
            }
        }
        if (!real && called.value(target) <= 3)
            for (const int i : std::as_const(seen)) used[i] = Free;
    }
    // Between that, one instruction after the other.
    int ends[2] = {m_from, size};
    for (int &end : ends) while (end >= 2 && m_rom[end - 1] == char(0xFF) && used[(end - 1) / 2] == Free) --end;
    for (int part = 0; part < 2; ++part)
        for (int at = part ? m_to : 0; at + 2 <= ends[part];) {
            if (used[at / 2] == Start) {
                m_rows.append({at, true});
                at += simk4x::isLong(quint8(m_rom[at])) ? 4 : 2;
                continue;
            }
            // Filled with FF: nothing is there.
            int last = at;
            while (last + 2 <= ends[part] && used[last / 2] == Free && m_rom[last] == char(0xFF) && m_rom[last + 1] == char(0xFF)) last += 2;
            if (last - at >= 16) { at = last; continue; }
            m_rows.append({at, false});
            at += simk4x::isLong(quint8(m_rom[at])) && at + 4 <= ends[part] && used[at / 2 + 1] == Free ? 4 : 2;
        }
    // What runs into such a part belongs to it.
    for (int i = int(m_rows.size()) - 2; i >= 0; --i) {
        const int next = m_rows[i + 1].at;
        if (m_rows[i].sure || !m_rows[i + 1].sure || called.contains(next)) continue;
        C167::Extend state;
        const C167::Line l = C167::decode(m_rom, m_rows[i].at, state);
        m_rows[i].sure = !l.name.isEmpty() && l.at + l.length == next && l.flow != Flow::Jump && l.flow != Flow::Return;
    }
}

int Simk4xProgram::rowAt(int address) const
{
    const auto next = std::upper_bound(m_rows.cbegin(), m_rows.cend(), address, [](int a, const Row &r) { return a < r.at; });
    int i = int(next - m_rows.cbegin()) - 1;
    if (i < 0 || address >= m_rows[i].at + (simk4x::isLong(quint8(m_rom[m_rows[i].at])) ? 4 : 2)) ++i;
    return i < m_rows.size() ? i : -1;
}

C167::Line Simk4xProgram::line(int row) const
{
    // Up to four instructions in front may change how this one reads.
    int from = row;
    while (from > 0 && row - from < 4 && m_rows[from].at - m_rows[from - 1].at <= 4) --from;
    C167::Extend state;
    for (; from < row; ++from) C167::decode(m_rom, m_rows[from].at, state);
    C167::Line l = C167::decode(m_rom, m_rows[row].at, state);
    // The rest of a long one may already belong to the next.
    if (row + 1 < m_rows.size() && m_rows[row].at + l.length > m_rows[row + 1].at) {
        const int at = l.at;
        l = {};
        l.at = at;
    }
    return l;
}

int Simk4xProgram::calibration(int page, int segment, int address) const
{
    int at = -1;
    if (page >= 0)         at = page >= 0x20 ? (page << 14 | (address & 0x3FFF)) & int(m_rom.size() - 1) : -1;
    else if (segment >= 0) at = segment >= 8 ? (segment << 16 | address) & int(m_rom.size() - 1) : -1;
    else if (page == -1 && segment == -1 && m_trace.page[address >> 14] >= 0)
        at = m_trace.page[address >> 14] + (address & 0x3FFF);
    return at >= m_from && at < m_to ? at : -1;
}

int Simk4xProgram::data(const C167::Line &l) const
{
    int at = -1;
    if (l.memory >= 0) at = calibration(l.extend.page, l.extend.segment, l.memory);
    else if (l.index >= 0) at = calibration(l.extend.page, l.extend.segment, l.index);
    else if (l.constant >= 0 && l.reg >= 0) at = calibration(-1, -1, l.constant);
    return l.memory < 0 && at >= 0 ? firstValue(at) : at;
}

int Simk4xProgram::variable(const C167::Line &l) const
{
    if (l.memory < 0 || data(l) >= 0) return -1;
    if (l.extend.page >= 0) return l.extend.page < 4 ? l.extend.page << 14 | (l.memory & 0x3FFF) : -1;
    return l.extend.page == -1 && l.extend.segment == -1 ? l.memory : -1;
}

void Simk4xProgram::findUses()
{
    C167::Extend state;
    int expected = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        const Row &r = m_rows[i];
        if (r.at != expected) state = {};
        const C167::Line l = C167::decode(m_rom, r.at, state);
        expected = r.at + l.length;
        if (l.target >= 0 && (r.sure || rowAt(l.target) >= 0)) {
            const int row = rowAt(l.target);
            if (row >= 0 && m_rows[row].at == l.target) (l.flow == Flow::Call ? m_callers : m_jumps)[l.target].append(r.at);
        }
        if (const int at = data(l); at >= 0)
            m_uses.append({at, r.at, l.memory >= 0 ? How::Read : l.index >= 0 ? How::Table : How::Number});
    }
    for (const auto &l : std::as_const(m_trace.lookups))
        for (const int a : l.addresses) m_uses.append({a, l.call, How::Lookup});
    std::sort(m_uses.begin(), m_uses.end(), [](const DataUse &a, const DataUse &b)
              { return std::tie(a.address, a.how, a.at) < std::tie(b.address, b.how, b.at); });
    m_starts = m_callers.keys();
    std::sort(m_starts.begin(), m_starts.end());
}

int Simk4xProgram::routineOf(int address) const
{
    const auto next = std::upper_bound(m_starts.cbegin(), m_starts.cend(), address);
    return next == m_starts.cbegin() ? -1 : *(next - 1);
}

int Simk4xProgram::routineEnd(int start) const
{
    const auto next = std::upper_bound(m_starts.cbegin(), m_starts.cend(), start);
    return next == m_starts.cend() ? int(m_rom.size()) : *next;
}

const Simk4xMaps::Lookup *Simk4xProgram::lookupAt(int call) const
{
    const auto i = m_lookupAt.constFind(call);
    return i == m_lookupAt.cend() ? nullptr : &m_trace.lookups[*i];
}

QVector<Simk4xProgram::Use> Simk4xProgram::usesOf(int from, int length) const
{
    QVector<Use> out;
    auto u = std::lower_bound(m_uses.cbegin(), m_uses.cend(), from, [](const DataUse &a, int b) { return a.address < b; });
    for (; u != m_uses.cend() && u->address < from + qMax(1, length); ++u)
        if (u->address == from || u->how == How::Read) out.append({u->at, u->how});
    std::stable_sort(out.begin(), out.end(), [](const Use &a, const Use &b) { return a.how < b.how; });
    // The address of a table is a number, too, on its way to the lookup.
    if (!out.isEmpty() && out.first().how == How::Lookup)
        out.erase(std::remove_if(out.begin(), out.end(), [](const Use &x) { return x.how == How::Number; }), out.end());
    return out;
}
