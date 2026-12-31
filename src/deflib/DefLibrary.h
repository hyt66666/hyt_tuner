/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QHash>
#include <QMutex>
#include <QString>
#include <QStringList>
#include <QVector>
#include "romdata.h"
#include "threadtr.h"

// The user's own collection of map definitions, kept on this computer only.
//
// Every ROM whose maps are known becomes one entry: the definitions plus the
// bytes of exactly those maps and their axes, never the rest of the firmware.
// match() then recognises the same maps in a ROM that comes without any
// definition file.  All functions may be called from any thread.
//
// Maps with an uncertain name are kept apart.  They are only offered for the
// same ROM or the same software version, where every map has the same place.
class DefLibrary {
    THREAD_TR_FUNCTIONS(DefLibrary)
public:
    struct Source {
        QString   label, producer, ecu, software;
        QString   path;                      // project file, may be empty
        QByteArray rom;                      // factory data
        ByteOrder byteOrder = ByteOrder::BigEndian;
        QVector<MapInfo> maps;
    };
    struct Entry {
        QString   id;                        // hash of the ROM
        QString   label, producer, ecu, software, path;
        QDateTime changed;
        int       maps = 0;
        qint64    romSize = 0;
        ByteOrder byteOrder = ByteOrder::BigEndian;
        QVector<QByteArray> probes;          // short samples for a quick pre-check
    };
    struct Match {
        MapInfo     map;                     // placed in the ROM that was matched
        int         score = 0;               // 0–100, how certain the address is; in place: the name
        bool        inPlace = false;         // same ROM or software version, not searched for
        QStringList notes;
        QString     from;                    // Entry::label
    };
    struct MatchResult {
        QVector<Match> maps;                 // by address
        QStringList    from;                 // labels, most useful first
        ByteOrder      byteOrder = ByteOrder::BigEndian;
        int certain() const;
    };
    enum class Added { New, Updated, Unchanged, NothingUseful, Failed };
    static constexpr int kSafeScore = 80;

    explicit DefLibrary(const QString &folder) : m_folder(folder) {}
    static DefLibrary &instance();

    // Damaged files are skipped and counted, never deleted.
    QVector<Entry> entries(int *damaged = nullptr) const;
    Added add(const Source &source, QString *error = nullptr);
    bool  remove(const QString &id);
    MatchResult match(const QByteArray &rom, uint32_t baseAddress) const;

    // Is this a definition that may be looked for in other ROMs?  Raw scan
    // results and uncertain matches are not.
    static bool isKnown(const MapInfo &m);
    // Has a name, but not a certain one.
    static bool isUnsure(const MapInfo &m);
    // The matches that `maps` does not define yet.
    static QVector<Match> news(const QVector<Match> &matches, const QVector<MapInfo> &maps);
    // Puts matches into `maps`; maps already defined there are kept.
    static int apply(const QVector<Match> &matches, QVector<MapInfo> &maps);
    // Removes scan results that are covered by a defined map.
    static void dropCovered(QVector<MapInfo> &scanned, const QVector<MapInfo> &maps);

private:
    struct Body { QVector<MapInfo> maps, unsure; QByteArray rom; };
    static QByteArray pack(const Body &body);
    static bool samePlaces(const Body &body, const QByteArray &rom);
    QString filePath(const QString &id) const;
    static bool read(const QString &path, Entry *entry, Body *body);
    bool write(const Entry &entry, const Body &body, QString *error) const;

    QString                    m_folder;
    mutable QMutex             m_mutex;
    QHash<QString, QByteArray> m_seen;       // id → hash of the last input
};
