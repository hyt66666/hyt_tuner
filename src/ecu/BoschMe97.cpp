/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "BoschMe97.h"

#include <QRegularExpression>
#include <QStringList>
#include <QVector>
#include <QtEndian>

#include <algorithm>

namespace {

constexpr int kSize        = 0x200000;
constexpr int kCalibration = 0x1C0000;   // first byte of the calibration sectors
constexpr int kHeader      = 0x1C2000;   // 5A5A5A5A CCCCCCCC, then pointers
constexpr int kIdent       = 0x1C2140;   // "K17S31AD00X1037506908"
constexpr int kCustomer    = 0x1C21A0;   // ten digits, BCD
constexpr int kTrailer     = 0x1FFFE0;   // two values, each followed by its complement

quint16 u16(const QByteArray &d, int at) { return qFromBigEndian<quint16>(d.constData() + at); }
quint32 u32(const QByteArray &d, int at) { return qFromBigEndian<quint32>(d.constData() + at); }

// Record: first and last address, sum of the 16-bit words, its complement.
// A sum and its complement always add up to the same, so the table may lie
// inside a block it describes.
struct Block {
    int record = 0;
    int first = 0, last = 0;             // file offsets

    quint32 stored(const QByteArray &d) const { return u32(d, record + 8); }
    quint32 calculated(const QByteArray &d) const
    {
        quint32 sum = 0;
        for (int i = first; i < last; i += 2) sum += u16(d, i);
        return sum;
    }
    bool valid(const QByteArray &d) const { return stored(d) == calculated(d); }
};

bool readBlock(const QByteArray &d, int at, Block *b)
{
    if (at < 0 || at + 16 > d.size() || (u32(d, at + 8) ^ u32(d, at + 12)) != 0xFFFFFFFFu) return false;
    const quint32 first = u32(d, at), last = u32(d, at + 4);
    if (first < BoschMe97::kBase + kCalibration || last >= BoschMe97::kBase + kSize
        || first >= last || (first & 1) || !(last & 1)) return false;
    *b = {at, int(first - BoschMe97::kBase), int(last - BoschMe97::kBase)};
    return true;
}

// The table has no header; its position differs between software versions.
// Three records in a row do not come about by chance.  Two such tables would
// leave it open which one counts.
QVector<Block> findBlocks(const QByteArray &d)
{
    QVector<Block> found;
    for (int at = kCalibration; at + 16 <= d.size(); at += 4) {
        QVector<Block> run;
        Block b;
        for (int r = at; readBlock(d, r, &b); r += 16) run.append(b);
        if (run.size() < 3) continue;
        if (!found.isEmpty()) return {};
        found = run;
        at += 16 * int(run.size()) - 4;
    }
    return found;
}

QString hex(quint32 v, int digits = 8)
{
    return QStringLiteral("%1").arg(v, digits, 16, QLatin1Char('0')).toUpper();
}

} // namespace

BoschMe97::Info BoschMe97::identify(const QByteArray &rom)
{
    Info info;
    if (rom.size() != kSize || u32(rom, kHeader) != 0x5A5A5A5Au || u32(rom, kHeader + 4) != 0xCCCCCCCCu)
        return info;
    static const QRegularExpression ident(QStringLiteral("^([A-Z0-9]{7,11})X(1037\\d{6})(?!\\d)"));
    const auto m = ident.match(QString::fromLatin1(rom.constData() + kIdent, 32));
    if (!m.hasMatch()) return info;
    info.ok = true;
    info.program = m.captured(1);
    info.software = m.captured(2);
    const QByteArray bcd = rom.mid(kCustomer, 5).toHex();
    if (std::all_of(bcd.cbegin(), bcd.cend(), [](char c) { return c >= '0' && c <= '9'; })
        && bcd != "0000000000")
        info.customer = QString::fromLatin1(bcd);
    info.calibrationOnly = std::all_of(rom.cbegin(), rom.cbegin() + kCalibration,
                                       [](char c) { return c == char(0xFF); });
    return info;
}

BoschMe97::Status BoschMe97::verify(const QByteArray &rom, QString *message)
{
    const QVector<Block> blocks = identify(rom).ok ? findBlocks(rom) : QVector<Block>();
    if (blocks.isEmpty()) {
        if (message) *message = tr("The checksum table of this ECU was not found.");
        return Status::Unknown;
    }
    bool ok = true;
    QStringList lines;
    for (const Block &b : blocks) {
        const quint32 stored = b.stored(rom), calculated = b.calculated(rom);
        const QString name = QStringLiteral("%1–%2").arg(hex(quint32(b.first), 6), hex(quint32(b.last), 6));
        ok = ok && stored == calculated;
        lines << (stored == calculated ? tr("%1: valid (%2)").arg(name, hex(stored))
                                       : tr("%1: stored %2, should be %3").arg(name, hex(stored), hex(calculated)));
    }
    if (message) *message = lines.join(QLatin1Char('\n'));
    return ok ? Status::OK : Status::Mismatch;
}

bool BoschMe97::correct(QByteArray &rom, QString *message)
{
    const QVector<Block> blocks = identify(rom).ok ? findBlocks(rom) : QVector<Block>();
    if (blocks.isEmpty()) {
        if (message) *message = tr("The checksum table of this ECU was not found.");
        return false;
    }
    if (std::none_of(blocks.cbegin(), blocks.cend(), [&](const Block &b) { return b.valid(rom); })) {
        if (message)
            *message = tr("None of the block sums is valid, so it is not certain that this file uses the known "
                          "algorithm. Nothing was changed.");
        return false;
    }
    for (const Block &b : blocks) {
        const quint32 sum = b.calculated(rom);
        qToBigEndian<quint32>(sum, rom.data() + b.record + 8);
        qToBigEndian<quint32>(~sum, rom.data() + b.record + 12);
    }
    return true;
}

QStringList BoschMe97::remarks(const QByteArray &rom)
{
    const Info info = identify(rom);
    QStringList out;
    if (!info.ok) return out;
    if (info.calibrationOnly)
        out << tr("This file holds only the calibration, not the program code. "
                  "It cannot bring back an ECU that no longer starts.");
    const quint32 a = u32(rom, kTrailer), b = u32(rom, kTrailer + 8);
    if ((a ^ u32(rom, kTrailer + 4)) == 0xFFFFFFFFu && (b ^ u32(rom, kTrailer + 12)) == 0xFFFFFFFFu)
        out << tr("The ECU stores two more check values at %1 (%2 and %3). What they cover is not known, so they "
                  "are neither checked nor corrected here. Flash only with a tool that corrects the checksums of "
                  "the ME9.7 itself.").arg(hex(kTrailer, 6), hex(a), hex(b));
    return out;
}
