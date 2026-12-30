/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include "threadtr.h"

// Siemens VDO SIMK41/SIMK43 engine ECUs of Hyundai and Kia (Infineon C167,
// little-endian).  Header and checksum layouts follow the OpenGK
// documentation, https://opengk.org/index.php?title=Checksum
//
// Maps and axes lie in separate areas and only the program code connects
// them, so a scan for complete map records finds nothing useful here.
class Simk4x {
    THREAD_TR_FUNCTIONS(Simk4x)
public:
    struct Info {
        bool    ok = false;
        QString software;            // calibration, e.g. "ca655018"
        QString vehicle;             // e.g. "X1C7VT0A"
        QString program;             // program code, e.g. "KR77035140"; may be empty
        int     calibration = 0;     // file offset of the calibration area
    };
    static Info identify(const QByteArray &rom);

    enum class Status {
        OK,
        Mismatch,
        Unknown                      // no checksum tables where they are expected
    };
    // CRC-16 of the calibration and of the program code.
    static Status verify(const QByteArray &rom, QString *message = nullptr);
    // Rewrites wrong checksums.  At least one of the two must still be right:
    // it proves that this file uses the layout and algorithm assumed here.
    // Otherwise the ROM is left alone and false is returned.
    static bool correct(QByteArray &rom, QString *message = nullptr);
};
