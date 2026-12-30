/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Simk4x.h"

#include <QRegularExpression>
#include <QVector>
#include <QtEndian>
#include <array>
#include <optional>

namespace {

struct Layout { int size, calibrationTable, programTable; };
constexpr Layout kLayouts[] = {
    {0x80000,  0xDEE0,  0x10010},    // V6, 5WY17
    {0x80000,  0xEEE0,  0x10010},    // V6, 5WY18 and later
    {0x80000,  0x17EE0, 0x20010},    // four cylinders, 4 Mbit
    {0x40000,  0xFEE0,  0x10010},    // 2 Mbit
    {0x100000, 0x97EE0, 0xA0010},    // 8 Mbit
};

quint16 u16(const QByteArray &d, int at) { return qFromLittleEndian<quint16>(d.constData() + at); }
quint32 u32(const QByteArray &d, int at) { return qFromLittleEndian<quint32>(d.constData() + at); }

// CRC-16, polynomial 8005h, low bit first.
quint16 crc(const QByteArray &d, int first, int last, quint16 value)
{
    static const auto table = [] {
        std::array<quint16, 256> t{};
        for (int i = 0; i < 256; ++i) {
            quint16 c = quint16(i);
            for (int b = 0; b < 8; ++b) c = quint16((c >> 1) ^ ((c & 1) ? 0xA001 : 0));
            t[size_t(i)] = c;
        }
        return t;
    }();
    for (int i = first; i <= last; ++i)
        value = quint16((value >> 8) ^ table[(value ^ quint8(d[i])) & 0xFF]);
    return value;
}

struct Zone { int first, last; };
struct Region {
    int           table = 0;         // offset of the stored CRC
    quint16       start = 0;
    QVector<Zone> zones;

    quint16 stored(const QByteArray &d) const { return u16(d, table); }
    quint16 calculated(const QByteArray &d) const
    {
        quint16 c = start;
        for (const Zone &z : zones) c = crc(d, z.first, z.last, c);
        return c;
    }
    bool valid(const QByteArray &d) const { return stored(d) == calculated(d); }
};

// Table: CRC (2 bytes), number of zones (1), unused (1), then first and last
// CPU address of every zone.
std::optional<Region> readRegion(const QByteArray &d, int table, int startValue, int maxZones)
{
    Region r;
    r.table = table;
    r.start = u16(d, startValue);
    const int zones = quint8(d[table + 2]);
    if (zones < 1 || zones > maxZones) return std::nullopt;
    for (int i = 0; i < zones; ++i) {
        const quint32 mask = quint32(d.size() - 1);
        const quint32 first = u32(d, table + 4 + 8 * i), last = u32(d, table + 8 + 8 * i);
        if (first > last || last > 0xFFFFFF || last - first > mask) return std::nullopt;
        const Zone z{int(first & mask), int(last & mask)};
        // A checksum cannot cover itself.
        if (z.first > z.last || (table >= z.first && table <= z.last)) return std::nullopt;
        r.zones.append(z);
    }
    return r;
}

struct Regions { Region calibration, program; };

std::optional<Regions> findRegions(const QByteArray &d, int calibration)
{
    for (const Layout &l : kLayouts) {
        if (l.size != d.size() || l.calibrationTable < calibration
            || d.mid(l.calibrationTable + 0x1E, 2) != "OK") continue;
        const auto cal = readRegion(d, l.calibrationTable, calibration + 0x0C, 3);
        const auto prog = readRegion(d, l.programTable, l.programTable + 0x42, 7);
        // The first zone is the calibration itself.
        if (cal && prog && cal->zones[0].first == calibration) return Regions{*cal, *prog};
    }
    return std::nullopt;
}

QString text(const QByteArray &d, int at, int length)
{
    const QByteArray t = d.mid(at, length);
    for (char c : t) if (c < 0x20 || c > 0x7E) return {};
    return QString::fromLatin1(t).trimmed();
}

} // namespace

Simk4x::Info Simk4x::identify(const QByteArray &rom)
{
    Info info;
    if (rom.size() != 0x40000 && rom.size() != 0x80000 && rom.size() != 0x100000) return info;
    static const QRegularExpression name(QStringLiteral("^(ca\\d{6})\\.DAT$"));
    for (int at : {0x8000, 0x10000, 0x90000}) {
        if (at + 0x60 > rom.size()) break;
        const auto m = name.match(text(rom, at + 0x40, 12));
        // The version stands in front as well: "655018" and "ca655018.DAT".
        if (!m.hasMatch() || text(rom, at + 8, 6) != m.captured(1).mid(2)) continue;
        info.ok = true;
        info.software = m.captured(1);
        info.vehicle = text(rom, at, 8);
        info.calibration = at;
        break;
    }
    if (!info.ok) return info;
    static const QRegularExpression program(QStringLiteral("(KR\\d{8}|6577\\d{6})"));
    for (int at : {0x10000, 0x20000, 0xA0000})
        if (at != info.calibration && at + 0x90 <= rom.size()) {
            const auto m = program.match(QString::fromLatin1(rom.mid(at + 0x40, 0x50)));
            if (m.hasMatch()) { info.program = m.captured(1); break; }
        }
    return info;
}

Simk4x::Status Simk4x::verify(const QByteArray &rom, QString *message)
{
    const Info info = identify(rom);
    const auto r = info.ok ? findRegions(rom, info.calibration) : std::nullopt;
    if (!r) {
        if (message) *message = tr("The checksum tables of this ECU were not found.");
        return Status::Unknown;
    }
    const auto line = [&](const QString &name, const Region &region) {
        const quint16 stored = region.stored(rom), calculated = region.calculated(rom);
        const auto hex = [](quint16 v) { return QStringLiteral("%1").arg(v, 4, 16, QLatin1Char('0')).toUpper(); };
        return stored == calculated ? tr("%1: valid (%2)").arg(name, hex(stored))
                                    : tr("%1: stored %2, should be %3").arg(name, hex(stored), hex(calculated));
    };
    if (message)
        *message = line(tr("Calibration"), r->calibration) + QLatin1Char('\n') + line(tr("Program code"), r->program);
    return r->calibration.valid(rom) && r->program.valid(rom) ? Status::OK : Status::Mismatch;
}

bool Simk4x::correct(QByteArray &rom, QString *message)
{
    const Info info = identify(rom);
    const auto r = info.ok ? findRegions(rom, info.calibration) : std::nullopt;
    if (!r) {
        if (message) *message = tr("The checksum tables of this ECU were not found.");
        return false;
    }
    if (!r->calibration.valid(rom) && !r->program.valid(rom)) {
        if (message)
            *message = tr("Neither the calibration nor the program checksum is valid, so it is not certain that "
                          "this file uses the known algorithm. Nothing was changed.");
        return false;
    }
    for (const Region *region : {&r->calibration, &r->program})
        qToLittleEndian<quint16>(region->calculated(rom), rom.data() + region->table);
    return true;
}
