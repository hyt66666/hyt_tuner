/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QVector>
#include "romdata.h"

// Finds the maps of a SIMK4x ROM by reading its program code.
//
// The program looks up every map in two steps: a routine receives an axis and
// the current input value, then another one receives the cells.  Following the
// two addresses through the code gives the place, size, cell width and axes of
// each map.  Nothing is guessed from the numbers.
//
// Only the unit of an axis is not in the code.  But all axes that are read
// with the same input variable share it, so one defined map explains many.
class Simk4xMaps {
public:
    struct Axis {
        int     address = 0;             // first value, behind the number of points
        int     count = 0, bytes = 1;
        quint16 input = 0;               // variable compared with the axis, 0 = calculated
        bool operator==(const Axis &o) const
        { return address == o.address && count == o.count && bytes == o.bytes && input == o.input; }
    };
    struct Map {
        int  address = 0, bytes = 1;     // cells, row by row
        Axis columns, rows;              // rows.count is 0 for a curve
        bool operator==(const Map &o) const
        { return address == o.address && bytes == o.bytes && columns == o.columns && rows == o.rows; }
    };
    // The axis routines store the position of the input value; the others read
    // the cells there.  A curve uses the position on the row axis.
    enum class Role { Rows, Columns, Curve, Map };
    struct Routine { int length = 0; quint64 fingerprint = 0; Role role = Role::Rows; int bytes = 1; };
    static const QVector<Routine> &knownRoutines();
    // Of `length` bytes of code, without the addresses in it, which differ
    // from version to version.
    static quint64 fingerprint(const QByteArray &rom, int from, int length);

    // By address.  Empty if the ROM has none of the routines.
    static QVector<Map> find(const QByteArray &rom, const QVector<Routine> &routines = knownRoutines())
    { return trace(rom, routines).maps; }

    // The same with the places in the program it was seen at.
    struct Lookup {
        int  call = 0;                   // file offset of the instruction
        Role role = Role::Rows;
        int  bytes = 1;
        QVector<int>  addresses;         // of the maps or axes it reads, several if the program chooses
        QVector<Axis> axes;              // for Role::Rows and Role::Columns, in the same order
    };
    struct Trace {
        QVector<Map>         maps;
        QVector<Lookup>      lookups;    // by call
        QHash<int, Routine>  routines;   // by file offset, those of this ROM
        int page[4] = {-1, -1, -1, -1};  // file offset the data page pointers show, -1: not the calibration
    };
    static Trace trace(const QByteArray &rom, const QVector<Routine> &routines = knownRoutines());

    struct Unit {
        CompuMethod scaling;
        QString     name;                // of the quantity, may be empty
        bool        sure = false;        // from a definition, not from round numbers
        bool isKnown() const { return !name.isEmpty() || !scaling.unit.isEmpty(); }
    };
    // Units of axes, found with the help of the maps that are defined already.
    class Units {
    public:
        Units(const QByteArray &rom, const QVector<Map> &maps, const QVector<MapInfo> &defined);
        Unit of(const Axis &axis) const;
    private:
        QHash<quint32, Unit> m_units;    // by input variable and width
        QHash<int, Unit>     m_axes;     // by address
    };

    // Published definitions often name the wrong axis or size.  Where the
    // program reads a defined map differently, the definition is changed to
    // what the program does.  Returns the names of those maps.
    static QStringList correct(const QByteArray &rom, const QVector<Map> &maps, QVector<MapInfo> &defined);
};
