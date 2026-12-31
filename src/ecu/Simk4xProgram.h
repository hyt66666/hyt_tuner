/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QHash>
#include <QVector>
#include "C167.h"
#include "Simk4xMaps.h"

// The program of a SIMK4x ROM as a list of instructions, and what is connected
// with what: who calls a routine, which instructions read a map.
//
// Program and data are not marked in a ROM.  What a call leads to is certainly
// program; the rest is read as such, too, but may be data that looks like it.
class Simk4xProgram {
public:
    explicit Simk4xProgram(const QByteArray &rom, const QVector<Simk4xMaps::Routine> &routines = Simk4xMaps::knownRoutines());
    bool isValid() const { return !m_rows.isEmpty(); }

    struct Row { int at = 0; bool sure = false; };           // sure: a call leads here
    const QVector<Row> &rows() const { return m_rows; }
    int rowAt(int address) const;                            // the one that contains it, or the next; -1 if none
    C167::Line line(int row) const;

    int routineOf(int address) const;                        // where it starts, -1 if not known
    int routineEnd(int start) const;                         // start of the next one
    bool isRoutine(int address) const { return m_callers.contains(address); }
    const QVector<int> callers(int routine) const { return m_callers.value(routine); }
    const QVector<int> jumpsTo(int address) const { return m_jumps.value(address); }

    // Instructions that use data between two addresses.
    enum class How {
        Lookup,                                              // with one of the known routines
        Read,                                                // directly
        Table,                                               // from its start on, with a calculated distance
        Number,                                              // only the number is the same: may be its address
    };
    struct Use { int at = 0; How how = How::Lookup; };
    QVector<Use> usesOf(int from, int length) const;

    const Simk4xMaps::Trace &trace() const { return m_trace; }
    const Simk4xMaps::Lookup *lookupAt(int call) const;
    // Which data an instruction reads or points to: a file offset in the
    // calibration, or -1.  For an axis that of the first value.
    int data(const C167::Line &line) const;
    // The first value of an axis if its number of points is at this address.
    int firstValue(int address) const { return m_headers.value(address, address); }
    // The variable (address in the RAM) it reads or writes, or -1.
    int variable(const C167::Line &line) const;

private:
    int  calibration(int page, int segment, int address) const;
    void findRows();
    void findUses();

    QByteArray               m_rom;
    int                      m_from = 0, m_to = 0;           // calibration
    Simk4xMaps::Trace        m_trace;
    QVector<Row>             m_rows;
    QVector<int>             m_starts;                       // of routines, sorted
    QHash<int, QVector<int>> m_callers, m_jumps;
    QHash<int, int>          m_headers;                      // number of points of an axis → first value
    QHash<int, int>          m_lookupAt;                     // call → index
    struct DataUse { int address, at; How how; };
    QVector<DataUse>         m_uses;                         // sorted
};
