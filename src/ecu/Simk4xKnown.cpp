/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Simk4xKnown.h"
#include "SiemensNames.h"
#include "Simk4x.h"
#include "edit/MapGrid.h"

#include <QFile>

namespace {

CompuMethod linear(double a, double b, const QString &unit)
{
    CompuMethod c;
    c.unit = unit;
    c.linA = a;
    c.linB = b;
    if (a != 1 || b != 0) c.type = CompuMethod::Type::Linear;
    return c;
}

// "TCO" or, if its scaling is not the usual one, "TEG_DYN;0.0625;0;°C"
AxisInfo axisInfo(const Simk4xMaps::Axis &a, const QString &text)
{
    AxisInfo out;
    out.hasPtsAddress = true;
    out.ptsAddress = uint32_t(a.address);
    out.ptsCount = a.count;
    out.ptsDataSize = a.bytes;
    out.ptsDataType = a.bytes == 1 ? 1 : 3;                              // 8 bits, 16 bits low byte first
    const QStringList parts = text.split(QLatin1Char(';'));
    const auto known = SiemensNames::axis(parts[0], a.bytes);
    out.inputName = !known.name.isEmpty() ? known.name : parts[0] == QLatin1String("?") ? Simk4xKnown::tr("Not known") : parts[0];
    out.scaling = parts.size() == 4 ? linear(parts[1].toDouble(), parts[2].toDouble(), parts[3]) : known.scaling;
    out.hasScaling = parts.size() == 4 || known.hasScaling;
    return out;
}

} // namespace

QStringList Simk4xKnown::apply(const QByteArray &rom, QVector<MapInfo> &defined)
{
    const auto info = Simk4x::identify(rom);
    if (!info.ok) return {};
    QFile f(QStringLiteral(":/simk4x_%1.tsv").arg(info.software));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return apply(QString::fromUtf8(f.readAll()), Simk4xMaps::find(rom), defined);
}

QStringList Simk4xKnown::apply(const QString &table, const QVector<Simk4xMaps::Map> &maps, QVector<MapInfo> &defined)
{
    QStringList changed;
    QHash<int, int> existing;
    for (int i = 0; i < defined.size(); ++i) existing.insert(int(defined[i].cellDataStart()), i);
    QHash<int, const Simk4xMaps::Map *> read;
    for (const auto &m : maps) read.insert(m.address, &m);

    const QStringList lines = table.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QStringList f = line.split(QLatin1Char('\t'));
        if (line.startsWith(QLatin1Char('#')) || f.size() != 13) continue;
        const auto *map = read.value(f[0].toInt(nullptr, 16));
        if (!map) continue;
        const int columns = map->columns.count, rows = qMax(1, map->rows.count);
        if (f[1] != QStringLiteral("%1x%2").arg(columns).arg(rows) || f[2].toInt() != map->bytes) continue;

        const auto old = existing.constFind(map->address);
        QString wrong;
        MapInfo m;
        if (old != existing.cend()) {
            m = defined[*old];
            if (!f[12].split(QLatin1Char('|')).contains(m.name)) continue;
            if (mapgrid::cellWidth(m) != map->bytes || mapgrid::columns(m) * mapgrid::rows(m) != columns * rows) continue;
            wrong = m.name;
        }
        m.name = f[3];
        m.type = map->rows.count ? QStringLiteral("MAP") : QStringLiteral("CURVE");
        m.dimensions = {columns, rows};
        m.xAxis = axisInfo(map->columns, f[5]);
        m.yAxis = map->rows.count ? axisInfo(map->rows, f[4]) : AxisInfo();
        m.scaling = linear(f[6].toDouble(), f[7].toDouble(), f[8]);
        m.hasScaling = m.scaling.type != CompuMethod::Type::Identical || !f[8].isEmpty();
        m.dataSigned = f[9] == QLatin1String("s");
        m.folderPath = SiemensNames::group(f[11].isEmpty() ? m.name : QStringLiteral("IP_") + f[11]);
        if (f[10] == QLatin1String("same")) {
            m.linkConfidence = 95;
            m.description = tr("Read by the program in the same way as the map of this name in ca652048 or ca660066. It also fits into the alphabetical order of the maps.");
        } else if (f[10] == QLatin1String("shared")) {
            m.linkConfidence = 80;
            m.description = tr("Named after the map of ca652048 or ca660066 that does the same. It fits into the alphabetical order of the maps.");
        } else {
            m.linkConfidence = 65;
            m.description = tr("No public definition names this map. What it does was read from the program; the name goes only as far as the order of the maps tells it.");
        }
        if (!wrong.isEmpty()) {
            m.description += QLatin1Char('\n') + tr("It was called %1, which is wrong.").arg(wrong);
            defined[*old] = m;
        } else {
            m.address = m.rawAddress = uint32_t(map->address);
            m.dataSize = map->bytes;
            m.length = columns * rows * map->bytes;
            m.cellDataType = map->bytes == 1 ? 1 : 3;
            defined.append(m);
        }
        changed << m.name;
    }
    return changed;
}
