/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "datalog/LogReader.h"
#include "datalog/MapOverlay.h"
#include <QCoreApplication>
#include <QTemporaryDir>

using namespace datalog;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    LogTable t;
    t.columns = {{"Time", "", "ms", 0}, {"nmot_w", "", "1/min", 1}, {"ps", "", "hPa", 2},
                 {"dwkr[0]", "", "°", 3}, {"dwkr[1]", "", "°", 4}};
    t.data = {{0, 100, 200, 300, 400},
              {1000, 1100, 2900, 9000, NAN},
              {1000, 1000, 2000, 2000, 2000},
              {0, -1, -2, 0, -9},
              {-3, 0.5, -1, 0, -9}};
    t.timeMs = t.data[0];
    const QVector<double> xs{1000, 2000, 3000}, ys{1.0, 2.0};
    MapOverlay::Channel x{{1}, 1.0}, y{{2}, 0.001}, knock{{3, 4}, 1.0};

    auto r = MapOverlay::compute(t, xs, ys, x, y, knock);
    CHECK(r.cols == 3 && r.rows == 2 && r.used == 4, "samples without rpm are dropped");
    CHECK(r.at(0, 0).count == 2 && r.at(1, 2).count == 2 && r.at(0, 1).count == 0, "nearest cell");
    CHECK(near(r.at(0, 0).min, -3) && near(r.at(0, 0).max, -1), "worst cylinder keeps its sign");
    CHECK(near(r.at(0, 0).timeMin, 0) && near(r.at(1, 2).timeMin, 200), "time of the extreme");
    CHECK(near(r.at(0, 0).mean(), -2), "average");
    CHECK(r.outside == 1, "9000 rpm counts for the edge and is reported");

    r = MapOverlay::compute(t, xs, {}, x, {}, {});
    CHECK(r.rows == 1 && r.at(0, 2).count == 2, "curve, hits only");
    CHECK(MapOverlay::compute(t, xs, ys, x, {}, {}).cells.isEmpty(), "missing Y channel");
    CHECK(MapOverlay::compute(t, xs, {}, {{99}, 1.0}, {}, {}).used == 0, "bad column index");
    const QVector<Pull> pulls{{2, 3}};
    CHECK(MapOverlay::compute(t, xs, {}, x, {}, {}, &pulls).used == 2, "pulls only");
    const QVector<double> falling{3000, 2000, 1000};
    CHECK(MapOverlay::compute(t, falling, {}, x, {}, {}).at(0, 2).count == 2, "falling axis");

    CHECK(MapOverlay::guessSignal("nmot_w", "") == Signal::EngineRpm, "name");
    CHECK(MapOverlay::guessSignal("", "1/min") == Signal::EngineRpm, "unit");
    CHECK(MapOverlay::guessSignal("rl_w", "%") == Signal::RelativeLoad, "load");
    CHECK(MapOverlay::guessSignal("", "%") == Signal::Unknown, "percent alone proves nothing");
    CHECK(near(MapOverlay::unitFactor("hPa", "bar"), 0.001), "hPa → bar");
    CHECK(near(MapOverlay::unitFactor("bar", "mbar"), 1000), "bar → mbar");
    CHECK(near(MapOverlay::unitFactor("bar", "rpm"), 1) && near(MapOverlay::unitFactor("", "xyz"), 1),
          "unrelated units are left alone");

    // Through the real reader: a VehiCAL-style file with three header rows.
    QTemporaryDir dir;
    QFile f(dir.filePath("log.csv"));
    CHECK(f.open(QIODevice::WriteOnly), "temp file");
    f.write("Time,nmot_w,rl_w,dwkr[0],dwkr[1]\nTime,Engine speed,Load,Knock 1,Knock 2\n"
            "ms,1/min,%,° KW,° KW\n0,1000,50,0,0\n100,2000,100,-1.5,-3\n200,2050,100,0,-1\n");
    f.close();
    QString err;
    const LogTable log = LogReader::read(f.fileName(), &err);
    CHECK(log.rowCount() == 3, err);
    const auto family = detectFamily(log);
    const int rpm = ChannelAlias::findColumn(log, family, Signal::EngineRpm);
    const int load = ChannelAlias::findColumn(log, family, Signal::RelativeLoad);
    CHECK(rpm > 0 && load > 0, "channels recognised");
    r = MapOverlay::compute(log, {1000, 2000}, {50, 100}, {{rpm}, 1}, {{load}, 1}, {{3, 4}, 1});
    CHECK(r.at(1, 1).count == 2 && near(r.at(1, 1).min, -3), "file to cells");
    return finish();
}
