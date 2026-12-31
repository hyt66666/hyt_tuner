/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QDialog>
#include <QHash>
#include <QMap>
#include <QVector>
#include <memory>
#include "romdata.h"
#include "ecu/Simk4xProgram.h"

class QLabel;
class QLineEdit;
class QTableView;
class QToolButton;
class QTreeWidget;
class DisasmModel;

// The program of the ECU as readable instructions.  Known maps, axes and
// variables are called by their names, a double click follows a call or jump,
// and beside the list stands what is connected with the selected instruction:
// who calls this routine, who else reads this map.  Nothing can be changed.
class DisasmDlg : public QDialog {
    Q_OBJECT
public:
    // `maps` are the defined ones; `name` is shown in the title.
    DisasmDlg(const QByteArray &rom, const QVector<MapInfo> &maps, const QString &name, QWidget *parent = nullptr);
    ~DisasmDlg() override;
    // Only the processor of these ECUs is known.
    static bool isSupported(const QByteArray &rom);

    void showAddress(int address);                           // in the program
    void showReaders(const MapInfo &map);                    // the program that uses it

    // The names of things, for the list and the tests.
    QString dataName(int address) const;                     // map or axis at a file offset
    QString remark(const C167::Line &line, bool withRoutine = true) const;

signals:
    void hexRequested(uint32_t address);
    void mapRequested(const MapInfo &map);

private:
    void go(int row);                                        // and remember where we were
    void step(QVector<int> &from, QVector<int> &to);
    void find(const QString &text);
    void selected();
    void showUses(int address, int length, const QString &name);
    void follow();
    void showMenu(const QPoint &pos);
    void copyRows();
    int  currentRow() const;
    const MapInfo *mapAt(int address) const;                 // that starts there or contains it
    QString variableName(int address) const;
    static QString title(const MapInfo &map);
    static QString place(int address);

    Simk4xProgram          m_program;
    QByteArray             m_rom;
    QVector<MapInfo>       m_maps;
    QMap<int, int>         m_mapAt;                          // first cell → index in m_maps
    QHash<int, QString>    m_axes, m_variables;
    QVector<int>           m_back, m_forward;                // rows
    DisasmModel           *m_model = nullptr;
    QTableView            *m_table = nullptr;
    QLineEdit             *m_search = nullptr;
    QToolButton           *m_backButton = nullptr, *m_forwardButton = nullptr;
    QTreeWidget           *m_links = nullptr;
    QLabel                *m_text = nullptr, *m_status = nullptr;
    friend class DisasmModel;
};
