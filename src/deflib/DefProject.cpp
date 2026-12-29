/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "DefProject.h"
#include "appconstants.h"
#include "project.h"

#include <QDebug>
#include <QFileInfo>
#include <QThreadPool>

namespace deflib {

namespace {
const QString kLearn = QStringLiteral("definitions/learn");
const QString kMatch = QStringLiteral("definitions/match");
} // namespace

bool learnsAutomatically()             { return rx14::appSettings().value(kLearn, true).toBool(); }
void setLearnsAutomatically(bool on)   { rx14::appSettings().setValue(kLearn, on); }
bool matchesAutomatically()            { return rx14::appSettings().value(kMatch, true).toBool(); }
void setMatchesAutomatically(bool on)  { rx14::appSettings().setValue(kMatch, on); }

DefLibrary::Source sourceOf(const Project &p)
{
    DefLibrary::Source s;
    s.label     = p.displayName();
    s.producer  = p.ecuProducer;
    s.ecu       = p.ecuType;
    s.software  = p.ecuSwNumber;
    s.path      = p.filePath;
    s.rom       = p.originalData.isEmpty() ? p.currentData : p.originalData;
    s.byteOrder = p.byteOrder;
    s.maps      = p.maps;
    // An A2L keeps its folders apart from the maps.
    QHash<QString, QString> folders;
    for (const A2LGroup &g : p.groups)
        for (const QString &name : g.characteristics)
            if (!folders.contains(name)) folders.insert(name, g.name);
    if (!folders.isEmpty())
        for (MapInfo &m : s.maps)
            if (m.folderPath.isEmpty()) m.folderPath = folders.value(m.name);
    return s;
}

void learn(const Project &project)
{
    // Maps of a linked ROM were placed there by comparison, not defined.
    if (project.maps.isEmpty() || project.isLinkedRom || !learnsAutomatically()) return;
    DefLibrary &library = DefLibrary::instance();        // must outlive the pool
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    pool.start([&library, source = sourceOf(project)] {
        QString error;
        if (library.add(source, &error) == DefLibrary::Added::Failed)
            qWarning() << "Definition library:" << error;
    });
}

} // namespace deflib
