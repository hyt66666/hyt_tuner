/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QPointer>
#include <QWidget>

#include "MapChanges.h"
#include "MapCompareView.h"

class Project;
class QButtonGroup;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPushButton;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

// The change log of a project: all versions in the order they were made, what
// is different in the selected one, and the way back to it.
class HistoryPanel : public QWidget {
    Q_OBJECT
public:
    explicit HistoryPanel(QWidget *parent = nullptr);
    void setProject(Project *project);

    enum class Compare { Step, Now, Original };
    void setCompare(Compare what);
    void select(int index);                 // of RomHistory, -1 = where the log begins
    int  selected() const;                  // the same, -2 when nothing is selected

    void goBack();
    void restoreSelectedMap();
    void selectMap(const MapInfo &map);     // in the list of changes

signals:
    void mapRequested(const MapInfo &map, Project *project);
    void offsetRequested(Project *project, uint32_t offset);
    void openRequested(Project *project, const QByteArray &rom, const QString &label);
    void statusMessage(const QString &text);
    // The selected difference as pairs of maps. `open`: the user asked to see
    // it; otherwise only a view that is already there has to follow.
    void comparisonChanged(Project *project, const MapComparison &comparison, bool open);

protected:
    void showEvent(QShowEvent *) override;
    void changeEvent(QEvent *e) override;

private:
    void retranslate();
    void refresh();                         // the list, when the panel is visible
    void showDetails();
    void fitColumns();
    void showComparison(bool open);
    void rename();
    void exportRom();
    void fillMenu(QMenu *menu);
    const mapchanges::Map *mapAt(const QTreeWidgetItem *item) const;
    QString describe(int index) const;

    QPointer<Project>  m_project;
    mapchanges::Result m_result;
    MapComparison      m_comparison;
    Compare            m_compare = Compare::Step;
    int                m_shownId = -1;       // what is selected, kept over a refresh
    bool               m_followNewest = true;
    bool               m_dirty = true;
    bool               m_filling = false;

    QLineEdit    *m_search;
    QToolButton  *m_onlyNamed;
    QListWidget  *m_list;
    QLabel       *m_title, *m_subtitle, *m_hint;
    QButtonGroup *m_modes;
    QTreeWidget  *m_changes;
    QPushButton  *m_back, *m_name;
    QToolButton  *m_more;
};
