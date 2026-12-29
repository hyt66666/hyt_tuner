/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "io/TuneReportPdf.h"
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const auto LE = ByteOrder::LittleEndian;
    QByteArray stock(8192, 0);
    // No own data type, so the byte order of the project counts.
    MapInfo a = mapAt("Boost <1> %5", 100, 4, 2, 0.1);
    a.scaling.unit = "mbar";
    for (int i = 0; i < 8; ++i) put(stock, a, i / 4, i % 4, 100 + i, LE);
    MapInfo wide = mapAt("Wide", 200, 45, 3);
    MapInfo f = mapAt("Float", 600, 1, 1);
    f.dataSize = 4;
    f.cellDataType = 7;
    put(stock, f, 0, 0, 1.25, LE);
    MapInfo out = mapAt("Outside", 9000, 2, 2);
    QByteArray tuned = stock;
    put(tuned, a, 1, 3, 200, LE);
    put(tuned, f, 0, 0, 1.5, LE);
    for (int c = 0; c < 45; ++c) put(tuned, wide, 1, c, c + 1, LE);

    const QVector<MapInfo> maps{a, wide, f, out};
    const auto ch = tunereport::analyze(maps, stock, tuned, LE);
    CHECK(ch.size() == 3, "maps outside the ROM are left out");
    CHECK(near(ch[0].stockMax, 107) && near(ch[0].tunedMax, 200) && ch[0].changedCells == 1,
          "little-endian project is decoded correctly");
    CHECK(near(ch[2].stockMax, 1.25) && near(ch[2].tunedMax, 1.5), "float cells");

    tunereport::Options opt;
    opt.projectName = "P";
    opt.customer = QString::fromUtf8("张三 & <Co>");
    TuneReportPdf::Source src{maps, stock, tuned, LE};
    const QString html = TuneReportPdf::html(src, opt, false);
    CHECK(html.contains("Boost &lt;1&gt; %5") && html.contains("&amp; &lt;Co&gt;"), "text is escaped");
    CHECK(!html.contains("New values"), "values are only included on request");
    CHECK(TuneReportPdf::html(src, opt, true).count("<h3>") == 5, "wide map split into three blocks");

    QTemporaryDir dir;
    const QString path = argc > 1 ? QString::fromLocal8Bit(argv[1]) : dir.filePath("r.pdf");
    QString err;
    CHECK(TuneReportPdf::write(path, src, opt, true, &err), err);
    QFile pdf(path);
    CHECK(pdf.open(QIODevice::ReadOnly) && pdf.readAll().startsWith("%PDF"), "a PDF was written");
    CHECK(!TuneReportPdf::write(dir.filePath("none/x.pdf"), src, opt, true, &err) && !err.isEmpty(),
          "unwritable path reports an error");
    return finish();
}
