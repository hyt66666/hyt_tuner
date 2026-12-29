/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QJsonArray>
#include "MapGrid.h"

// Looks for mistakes in a tuned ROM before it is written to an ECU.  A clean
// result only means "nothing suspicious found", never "safe".
class SafetyCheck {
    Q_DECLARE_TR_FUNCTIONS(SafetyCheck)
public:
    enum class Severity { Error, Warning, Info };

    struct Finding {
        Severity severity = Severity::Info;
        QString  text;
        QString  map;                // empty for findings about the whole ROM
        uint32_t address = 0;        // of the map
        int      row = -1, col = -1; // first cell concerned
    };

    // A limit the user sets for maps whose name matches (wildcards * and ?).
    struct Rule {
        QString name;
        bool    hasMin = false, hasMax = false, hasChange = false;
        double  min = 0, max = 0;    // physical units
        double  change = 0;          // largest change against the original, in %
    };
    static QJsonArray rulesToJson(const QVector<Rule> &rules);
    static QVector<Rule> rulesFromJson(const QJsonArray &json);

    // Most serious first.
    static QVector<Finding> run(const QByteArray &original, const QByteArray &tuned,
                                const QVector<MapInfo> &maps, ByteOrder bo,
                                const QVector<Rule> &rules);
    static void sort(QVector<Finding> &findings);
};
