/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "VersionCombine.h"
#include "MapGrid.h"

#include <cstring>

namespace versions {

Combined combine(const QByteArray &original, const QByteArray &first, const QByteArray &second,
                 const QVector<MapInfo> &maps, Mode mode, bool identical, bool preferSecond)
{
    Combined out;
    const int size = int(original.size());
    if (!size || first.size() != size || second.size() != size) return out;

    // For each byte, the first byte of the value it belongs to.
    QVector<int> start(size);
    for (int i = 0; i < size; ++i) start[i] = i & ~1;
    const auto mark = [&](const MapInfo &m) {
        if (!mapgrid::fits(original, m)) return;
        const int width = mapgrid::cellWidth(m), from = int(m.cellDataStart());
        const int bytes = mapgrid::columns(m) * mapgrid::rows(m) * width;
        for (int i = 0; i < bytes; ++i) start[from + i] = from + i / width * width;
    };
    for (const MapInfo &m : maps) {
        if (m.xAxis.hasPtsAddress) mark(mapgrid::axisAsMap(m.xAxis, mapgrid::columns(m)));
        if (m.yAxis.hasPtsAddress) mark(mapgrid::axisAsMap(m.yAxis, mapgrid::rows(m)));
    }
    for (const MapInfo &m : maps) mark(m);

    out.data = original;
    for (int from = 0; from < size;) {
        int to = from + 1;
        while (to < size && start[to] == start[from]) ++to;
        const int n = to - from;
        const char *o = original.constData() + from;
        const char *a = first.constData() + from;
        const char *b = second.constData() + from;
        const char *take = o;
        const bool inFirst = std::memcmp(o, a, n), inSecond = std::memcmp(o, b, n);
        const bool same = !std::memcmp(a, b, n);
        bool conflict = false;
        switch (mode) {
        case Mode::Together:
            conflict = inFirst && inSecond && !same;
            if (inFirst) take = a;
            if (inSecond && (!inFirst || (conflict && preferSecond))) take = b;
            break;
        case Mode::OnlyFirst:
            if (inFirst && !(identical ? same : inSecond)) take = a;
            break;
        case Mode::Common:
            if (inFirst && inSecond && (same || !identical)) {
                conflict = !same;
                take = conflict && preferSecond ? b : a;
            }
            break;
        }
        if (conflict) out.conflicts.append({from, first.mid(from, n), second.mid(from, n)});
        if (take != o) out.data.replace(from, n, take, n);
        from = to;
    }
    for (int i = 0; i < size; ++i) out.changed += out.data[i] != original[i];
    return out;
}

// Changes closer together than this are one stretch.
static constexpr int kGap = 4;

int nextChange(const QByteArray &original, const QByteArray &current, int from)
{
    const int size = int(qMin(original.size(), current.size()));
    int i = qMax(0, from);
    if (from >= 0 && from < size && original[from] != current[from]) {
        for (int quiet = 0; i < size && quiet < kGap; ++i)      // leave the stretch we are in
            quiet = original[i] != current[i] ? 0 : quiet + 1;
    }
    for (; i < size; ++i)
        if (original[i] != current[i]) return i;
    return -1;
}

int previousChange(const QByteArray &original, const QByteArray &current, int from)
{
    const int size = int(qMin(original.size(), current.size()));
    int found = -1, quiet = 0;
    for (int i = qMin(from, size) - 1; i >= 0; --i) {
        if (original[i] != current[i]) {
            found = i;
            quiet = 0;
        } else if (found >= 0 && ++quiet >= kGap) {
            break;
        }
    }
    return found;
}

} // namespace versions
