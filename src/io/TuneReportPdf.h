/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include "TuneReport.h"

// The tuning report as a paginated PDF (A4 landscape), in the UI language.
class TuneReportPdf {
    Q_DECLARE_TR_FUNCTIONS(TuneReportPdf)
public:
    struct Source {
        QVector<MapInfo> maps;
        QByteArray stock, tuned;
        ByteOrder  byteOrder = ByteOrder::BigEndian;
    };
    // `valueTables` adds the new values of every changed map.  Leave it off for
    // customers: the tables are the tune.
    static QString html(const Source &source, const tunereport::Options &opt, bool valueTables);
    static bool write(const QString &path, const Source &source, const tunereport::Options &opt,
                      bool valueTables, QString *error = nullptr);
};
