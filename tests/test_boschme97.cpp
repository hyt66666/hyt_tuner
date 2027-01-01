/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Bosch ME9.7: recognition and block sums, on a made-up ROM.  A real file can
// be given on the command line; it is only read.
#include <QCoreApplication>
#include <QFile>
#include <QtEndian>
#include "checksummanager.h"
#include "ecu/BoschMe97.h"
#include "ecudetector.h"
#include "io/ols/EcuAutoDetect.h"
#include "testutil.h"

static constexpr int kTable = 0x1CB550;
static const QPair<quint32, quint32> kBlocks[] = {
    {0x5C2000, 0x5C21AF}, {0x5C2FD0, 0x5C7FFF}, {0x5C8000, 0x5D7FFF}, {0x5D8000, 0x5EFFFF}, {0x5F0000, 0x5FFFFF}};

static void put32(QByteArray &d, int at, quint32 v) { qToBigEndian<quint32>(v, d.data() + at); }

static QByteArray build()
{
    QByteArray d(0x200000, char(0xFF));
    quint32 seed = 1;
    for (int i = 0x1C2FD0; i < 0x1E9B79; ++i) d[i] = char((seed = seed * 1103515245u + 12345u) >> 16);
    put32(d, 0x1C2000, 0x5A5A5A5A);
    put32(d, 0x1C2004, 0xCCCCCCCC);
    d.replace(0x1C2140, 21, "K17S31AD00X1037000000");
    d.replace(0x1C21A0, 5, QByteArray::fromHex("0001234567"));
    for (int o : {0, 8}) { put32(d, 0x1FFFE0 + o, 0x12345678u + quint32(o)); put32(d, 0x1FFFE4 + o, ~(0x12345678u + quint32(o))); }
    int at = kTable;
    for (const auto &[first, last] : kBlocks) { put32(d, at, first); put32(d, at + 4, last); put32(d, at + 8, 0); put32(d, at + 12, ~0u); at += 16; }
    at = kTable;
    for (const auto &[first, last] : kBlocks) {
        quint32 sum = 0;
        for (quint32 i = first - 0x400000; i < last - 0x400000; i += 2) sum += quint32(quint8(d[int(i)])) << 8 | quint8(d[int(i) + 1]);
        put32(d, at + 8, sum); put32(d, at + 12, ~sum); at += 16;
    }
    return d;
}

static void exercise(const QByteArray &good)
{
    ChecksumManager *cm = ChecksumManager::instance();
    QString msg;
    const auto dll = cm->autoDetect(good, "EDC16");
    CHECK(dll.description.contains("ME9.7"), "algorithm" << dll.description);
    CHECK(cm->verify(good, dll, msg) == ChecksumResult::OK, "valid as read" << msg);
    const auto e = detectECU(good);
    CHECK(e.family == "ME9" && e.identifier.startsWith("ME9.7 1037") && e.byteOrder == ByteOrder::BigEndian
          && e.baseAddr == 0x400000 && e.confident, "detectECU" << e.family << e.identifier);

    for (int at : {0x1C4000, 0x1CC001, 0x1E0000}) {                       // one edit in each large block
        QByteArray tuned = good;
        tuned[at] = char(tuned[at] + 1);
        CHECK(cm->verify(tuned, dll, msg) == ChecksumResult::Mismatch && msg.contains("should be"), "edit is noticed" << msg);
        QByteArray fixed = tuned;
        CHECK(cm->correct(fixed, dll, msg) == ChecksumResult::OK && cm->verify(fixed, dll, msg) == ChecksumResult::OK, "corrected" << msg);
        int changed = 0;
        for (int i = 0; i < fixed.size(); ++i) changed += fixed[i] != tuned[i];
        CHECK(fixed.size() == tuned.size() && changed > 0 && changed <= 8, "only one sum was written" << changed);
        fixed[at] = good[at];
        CHECK(BoschMe97::correct(fixed) && fixed == good, "undoing the edit gives the original");
    }
    QByteArray same = good;
    CHECK(BoschMe97::correct(same) && same == good, "a valid file stays as it is");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc > 1) {
        QFile f(QString::fromLocal8Bit(argv[1]));
        CHECK(f.open(QIODevice::ReadOnly), "open");
        const QByteArray rom = f.readAll();
        const auto info = BoschMe97::identify(rom);
        QString msg;
        BoschMe97::verify(rom, &msg);
        qInfo().noquote() << info.software << info.program << info.customer << (info.calibrationOnly ? "calibration only" : "complete")
                          << "\n" + msg + "\n" + BoschMe97::remarks(rom).join('\n');
        exercise(rom);
        return finish();
    }

    const QByteArray good = build();
    const auto info = BoschMe97::identify(good);
    CHECK(info.ok && info.software == "1037000000" && info.program == "K17S31AD00" && info.customer == "0001234567"
          && info.calibrationOnly, "identify" << info.software << info.program << info.customer);
    const auto r = ols::EcuAutoDetect::detect(good);
    CHECK(r.ok && r.ecuName == "ME9.7" && r.swNumber == "1037000000" && r.swVersion == "K17S31AD00 0001234567", "metadata");
    CHECK(BoschMe97::remarks(good).size() == 2, "remarks");
    exercise(good);

    QByteArray full = good;                                              // with program code
    full[0x1000] = 0x12;
    CHECK(!BoschMe97::identify(full).calibrationOnly && BoschMe97::remarks(full).size() == 1
          && BoschMe97::verify(full) == BoschMe97::Status::OK, "complete file");

    // All sums wrong: nothing proves the algorithm, so nothing is written.
    QByteArray bad = good;
    for (int i = 0; i < 5; ++i) { put32(bad, kTable + 16 * i + 8, 0x01020304); put32(bad, kTable + 16 * i + 12, ~0x01020304u); }
    QByteArray before = bad;
    QString msg;
    CHECK(BoschMe97::verify(bad) == BoschMe97::Status::Mismatch && !BoschMe97::correct(bad, &msg) && bad == before && !msg.isEmpty(), "refuses to guess");

    // Table gone, twice there, or pointing out of the calibration
    for (int kind = 0; kind < 3; ++kind) {
        bad = good;
        if (kind == 0) bad.replace(kTable, 80, QByteArray(80, 0));
        if (kind == 1) bad.replace(0x1E0000, 80, good.mid(kTable, 80));
        if (kind == 2) for (int i = 0; i < 5; ++i) put32(bad, kTable + 16 * i, 0x401000);
        before = bad;
        CHECK(BoschMe97::verify(bad) == BoschMe97::Status::Unknown && !BoschMe97::correct(bad) && bad == before, "table" << kind);
    }

    // Foreign files
    CHECK(!BoschMe97::identify({}).ok && !BoschMe97::identify(good.first(0x1FFFFF)).ok, "size");
    CHECK(!BoschMe97::identify(QByteArray(0x200000, char(0xFF))).ok && BoschMe97::remarks(QByteArray(0x200000, 'x')).isEmpty(), "foreign");
    bad = good;
    bad[0x1C2004] = 0;
    CHECK(!BoschMe97::identify(bad).ok, "header");
    bad = good;
    bad.replace(0x1C214B, 4, "0261");
    CHECK(!BoschMe97::identify(bad).ok && detectECU(bad).family != "ME9", "software number");
    return finish();
}
