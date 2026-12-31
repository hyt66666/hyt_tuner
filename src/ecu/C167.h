/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

// Reads the program code of the Infineon C166/C167, the processor of the
// Siemens SIMK4x and many other ECUs, one instruction at a time.  After the
// "Instruction Set Manual for the C166 Family", V2.0.
class C167 {
    Q_DECLARE_TR_FUNCTIONS(C167)
public:
    enum class Flow { Next, Jump, Branch, Call, Return };    // Jump and Return do not go on
    enum class Access { None, Read, Write };

    // Some instructions change how the next up to four find their data.
    struct Extend {
        int  left = 0;
        int  page = -1, segment = -1;                        // -2: in a register
        bool registers = false;                              // the extended ones
    };

    struct Line {
        int     at = 0, length = 2;                          // in the file
        QString name, operands;                              // name is empty: not an instruction
        Flow    flow = Flow::Next;
        int     target = -1;                                 // of a jump or call, in the file
        int     condition = 0;                               // number of the condition code
        int     memory = -1, memoryBytes = 2;                // address in the instruction, 16 bits
        Access  access = Access::None;                       // of the memory
        int     constant = -1;                               // number of 16 bits in the instruction
        int     reg = -1;                                    // general register it is loaded to
        int     index = -1;                                  // displacement in [R+index]
        Extend  extend;                                      // in force for this instruction
        QString text() const { return operands.isEmpty() ? name : name + QLatin1Char(' ') + operands; }
    };

    // `state` belongs to the instructions in a row; start with an empty one.
    static Line decode(const QByteArray &rom, int at, Extend &state);

    // What it does, in plain words.
    static QString explain(const Line &line);
    static QString conditionText(int condition);
    static QString registerName(int address);                // of a special function register, or empty
};
