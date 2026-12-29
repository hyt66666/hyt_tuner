/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ChecksumManager::correctThenVerify(): a correction only counts, and only
 * touches the caller's ROM, when the corrected image verifies as OK.
 */

#include "checksummanager.h"

#include <QCoreApplication>
#include <cstdio>

namespace {

int g_failed = 0;

void check(bool ok, const char *what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++g_failed;
}

struct Outcome {
    ChecksumResult result;
    QByteArray rom;
    QString error;
    int verifyCalls;
};

Outcome run(ChecksumResult corrected, ChecksumResult verified,
            const QString &verifyMsg = {})
{
    Outcome o{ChecksumResult::Error, QByteArray("original"), QString(), 0};
    o.result = ChecksumManager::correctThenVerify(
        o.rom,
        [&](QByteArray &rom, QString &err) {
            rom = QByteArray("patched!");
            if (corrected != ChecksumResult::OK)
                err = QStringLiteral("correct failed");
            return corrected;
        },
        [&](const QByteArray &rom, QString &err) {
            ++o.verifyCalls;
            check(rom == "patched!", "verification sees the corrected image");
            err = verifyMsg;
            return verified;
        },
        o.error);
    return o;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    std::printf("=== correction verified ===\n");
    Outcome o = run(ChecksumResult::OK, ChecksumResult::OK);
    check(o.result == ChecksumResult::OK, "reports OK");
    check(o.rom == "patched!", "ROM is updated");
    check(o.error.isEmpty(), "no error text");

    std::printf("=== backend claims success but checksum still wrong ===\n");
    o = run(ChecksumResult::OK, ChecksumResult::Mismatch);
    check(o.result == ChecksumResult::Error, "reports an error");
    check(o.rom == "original", "ROM is left unchanged");
    check(!o.error.isEmpty(), "explains why");

    std::printf("=== result cannot be verified ===\n");
    for (ChecksumResult v : {ChecksumResult::Error, ChecksumResult::Unsupported}) {
        o = run(ChecksumResult::OK, v, QStringLiteral("helper timed out"));
        check(o.result == ChecksumResult::Error, "reports an error");
        check(o.rom == "original", "ROM is left unchanged");
        check(o.error.contains("helper timed out"), "keeps the underlying reason");
    }

    std::printf("=== correction itself fails ===\n");
    for (ChecksumResult c : {ChecksumResult::Error, ChecksumResult::Unsupported}) {
        o = run(c, ChecksumResult::OK);
        check(o.result == c, "passes the result through");
        check(o.rom == "original", "ROM is left unchanged");
        check(o.verifyCalls == 0, "does not verify");
        check(o.error == "correct failed", "keeps the backend's error");
    }

    std::printf("%s\n", g_failed ? "FAILED" : "All passed");
    return g_failed ? 1 : 0;
}
