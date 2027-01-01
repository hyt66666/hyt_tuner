/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include "threadtr.h"

// Bosch ME9.7 engine ECUs of Mercedes-Benz (Freescale MPC56x, big-endian),
// 2 MB flash at 400000h with the calibration at 5C0000h.
//
// Tools that read only the calibration over the diagnostic socket deliver the
// full 2 MB with FFh in place of the program code; both kinds are accepted.
class BoschMe97 {
    THREAD_TR_FUNCTIONS(BoschMe97)
public:
    static constexpr quint32 kBase = 0x400000;

    struct Info {
        bool    ok = false;
        QString software;                // Bosch number, e.g. "1037506908"
        QString program;                 // e.g. "K17S31AD00"
        QString customer;                // number of the data at Mercedes-Benz, may be empty
        bool    calibrationOnly = false; // the program code was not read
    };
    static Info identify(const QByteArray &rom);

    enum class Status {
        OK,
        Mismatch,
        Unknown                          // no checksum table
    };
    // The block sums of the calibration.
    static Status verify(const QByteArray &rom, QString *message = nullptr);
    // Rewrites wrong block sums.  At least one block must still be right: it
    // proves that this file uses the algorithm assumed here.  Otherwise the ROM
    // is left alone and false is returned.
    static bool correct(QByteArray &rom, QString *message = nullptr);

    // What the block sums do not tell, for the user to read before flashing.
    // Empty for other ECUs.
    static QStringList remarks(const QByteArray &rom);
};
