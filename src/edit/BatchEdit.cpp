/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "BatchEdit.h"
#include "mapvaluecodec.h"

#include <cmath>

mapgrid::Patches BatchEdit::Result::patches() const
{
    mapgrid::Patches out;
    for (const Cell &c : cells)
        if (c.oldBytes != c.newBytes) out.append({int(c.offset), c.newBytes});
    return out;
}

BatchEdit::Result BatchEdit::compute(const QByteArray &rom, const QByteArray &original,
                                     const MapInfo &map, ByteOrder bo,
                                     const Request &rq, const QVector<QPoint> &cells)
{
    Result res;
    if (!mapgrid::fits(rom, map)) {
        res.problem = tr("The map lies outside the ROM or is too large");
        return res;
    }
    const int cols = mapgrid::columns(map), rows = mapgrid::rows(map);
    const int width = mapgrid::cellWidth(map);
    const bool isFormula = rq.op == Op::Formula;
    if (isFormula && !rq.formula.isValid()) {
        res.problem = rq.formula.errorString();
        return res;
    }
    const bool needsOriginal = rq.op == Op::Restore
        || (isFormula && rq.formula.uses(::Formula::Original));
    if (needsOriginal && original.size() != rom.size()) {
        res.problem = tr("This project has no original ROM to compare with");
        return res;
    }
    QVector<double> xs, ys;
    if (isFormula && rq.formula.uses(::Formula::XAxis)) {
        xs = mapgrid::axisValues(rom, map.xAxis, cols, bo);
        if (xs.isEmpty()) { res.problem = tr("This map has no X axis values"); return res; }
    }
    if (isFormula && rq.formula.uses(::Formula::YAxis)) {
        ys = mapgrid::axisValues(rom, map.yAxis, rows, bo);
        if (ys.isEmpty()) { res.problem = tr("This map has no Y axis values"); return res; }
    }

    bool first = true;
    auto visit = [&](int r, int c) {
        if (r < 0 || c < 0 || r >= rows || c >= cols) return;
        Cell cell;
        cell.row = r;
        cell.col = c;
        cell.offset = mapgrid::cellOffset(map, r, c);
        const CodecResult cur = MapValueCodec::decode(rom, cell.offset, map, bo);
        cell.oldBytes = cur.rawBytes;

        CodecResult enc;
        if (rq.op == Op::Restore) {
            enc = MapValueCodec::decode(original, cell.offset, map, bo);
            enc.status = CodecStatus::Ok;          // plain byte copy, always allowed
        } else {
            if (!cur.isUsable() && rq.op != Op::Set) { ++res.skipped; return; }
            const double x = cur.physicalValue;
            const bool limited = rq.hasMin || rq.hasMax;
            if (rq.op == Op::RawAdd && !limited) {
                enc = MapValueCodec::rawToBytes(cur.rawValue + rq.value, map, bo);
            } else {
                double y = x;
                switch (rq.op) {
                case Op::Percent: y = x * (1.0 + rq.value / 100.0); break;
                case Op::Add:     y = x + rq.value; break;
                case Op::Set:     y = rq.value; break;
                case Op::RawAdd: {
                    const CodecResult stepped =
                        MapValueCodec::rawToBytes(cur.rawValue + rq.value, map, bo);
                    enc.status = stepped.status;
                    y = MapValueCodec::decode(stepped.rawBytes, 0, map, bo).physicalValue;
                    break;
                }
                case Op::Formula: {
                    ::Formula::Inputs in;
                    in.v[::Formula::X] = x;
                    if (needsOriginal)
                        in.v[::Formula::Original] =
                            MapValueCodec::decode(original, cell.offset, map, bo).physicalValue;
                    if (!xs.isEmpty()) in.v[::Formula::XAxis] = xs[c];
                    if (!ys.isEmpty()) in.v[::Formula::YAxis] = ys[r];
                    in.v[::Formula::Col] = c + 1;
                    in.v[::Formula::Row] = r + 1;
                    y = rq.formula.evaluate(in);
                    break;
                }
                case Op::Restore: break;
                }
                if (std::isfinite(y)) {
                    if (rq.hasMin) y = qMax(y, rq.min);
                    if (rq.hasMax) y = qMin(y, rq.max);
                }
                // An untouched value keeps its exact bytes instead of taking a
                // round trip through the scaling.
                enc = (y == x && cur.isUsable()) ? cur
                                                 : MapValueCodec::physicalToBytes(y, map, bo);
            }
            if (!enc.isUsable()) { ++res.skipped; return; }
        }

        cell.newBytes = enc.rawBytes;
        cell.clamped  = enc.needsConfirmation();
        if (cell.newBytes.size() != width) { ++res.skipped; return; }
        cell.before = cur.physicalValue;
        cell.after  = MapValueCodec::decode(cell.newBytes, 0, map, bo).physicalValue;
        if (cell.newBytes != cell.oldBytes) {
            ++res.changed;
            if (cell.clamped) ++res.clamped;
        }
        if (std::isfinite(cell.before) && std::isfinite(cell.after)) {
            if (first) {
                res.oldMin = res.oldMax = cell.before;
                res.newMin = res.newMax = cell.after;
                first = false;
            }
            res.oldMin = qMin(res.oldMin, cell.before);
            res.oldMax = qMax(res.oldMax, cell.before);
            res.newMin = qMin(res.newMin, cell.after);
            res.newMax = qMax(res.newMax, cell.after);
        }
        res.cells.append(cell);
    };

    if (cells.isEmpty()) {
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) visit(r, c);
    } else {
        for (const QPoint &p : cells) visit(p.y(), p.x());
    }
    return res;
}
