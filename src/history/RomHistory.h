/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QStringList>
#include <QVector>
#include <functional>

// Every change made to a ROM, from the first to the last.
//
// The log is one line that only grows: going back to an older version is a
// change like any other and is added at the end, so nothing is ever lost by
// it. Only the bytes that changed are kept, before and after. The ROM itself
// is not: all versions are calculated from the current one.
class RomHistory {
public:
    struct Patch {
        int        offset = 0;
        QByteArray before, after;      // differ in length only when the ROM changed its size
    };
    using Patches = QVector<Patch>;

    // Stored in project files: do not change the numbers.
    enum class Kind : quint8 {
        Edit = 0, Undo = 1, Redo = 2,
        GoBack = 3,                    // to entry `target`
        Earlier = 4,                   // made before the log began
        Outside = 5,                   // made by a program without a log
        Mark = 6,                      // nothing changed, the state got a name
    };
    struct Entry {
        int         id = 0;            // 1, 2, 3 ... never used again
        Kind        kind = Kind::Edit;
        QDateTime   time, lastTime;    // of the first and last step
        QString     title;             // what was done
        QString     name;              // given by the user
        QStringList maps;              // the first few that were touched
        int         mapCount = 0;
        int         bytes = 0;         // that are different
        int         steps = 1;         // quick repetitions become one entry
        int         target = -1;
        Patches     patches;
    };
    // Names of the maps some patches touch, all of them.
    using MapNames = std::function<QStringList(const Patches &)>;

    static constexpr int kMergeMs    = 4000;
    static constexpr int kMaxNames   = 12;
    static constexpr int kMaxEntries = 2000;
    static constexpr qint64 kMaxBytes = 32 * 1024 * 1024;

    // ── Recording ──
    void start(const QByteArray &rom, const QDateTime &time);
    bool isStarted() const { return !m_tip.isEmpty(); }
    // Compares `rom` with the last known state; false when nothing changed.
    bool record(const QByteArray &rom, Kind kind, const QString &title,
                const QDateTime &time, const MapNames &names = {}, int target = -1);
    // Gives the current state a name. A state that has one gets a new entry.
    void mark(const QString &name, const QString &title, const QDateTime &time);
    void setName(int index, const QString &name);

    // ── Looking at it ── index -1 is the state in which the log began.
    int size() const { return int(m_entries.size()); }
    const Entry &at(int index) const { return m_entries[index]; }
    int indexOf(int id) const;
    QString name(int index) const { return index < 0 ? m_firstName : m_entries[index].name; }
    QDateTime firstTime() const { return m_firstTime; }
    const QByteArray &tip() const { return m_tip; }
    QByteArray state(int index) const;

    // ── Storing ──
    // Worth it as soon as there is something to go back to.
    bool isWorthSaving() const { return !m_entries.isEmpty() || !m_firstName.isEmpty(); }
    QByteArray toBytes() const;
    // `rom` is the state found in the project. When another program changed it
    // meanwhile, the log is repeated from `original` and the difference added
    // as `outsideTitle`. False when the log does not belong to the ROM.
    bool fromBytes(const QByteArray &bytes, const QByteArray &rom, const QByteArray &original,
                   const QString &outsideTitle, const MapNames &names = {});

    static Patches diff(const QByteArray &from, const QByteArray &to);
    static int differentBytes(const Patches &patches);
    static bool changes(const Patches &patches, qint64 start, qint64 length);
    // What `first` and then `second` do together.
    static Patches join(const Patches &first, const Patches &second);
    static void apply(QByteArray &rom, const Patches &patches);
    static void revert(QByteArray &rom, const Patches &patches);

private:
    void setMaps(Entry &e, const QStringList &all);
    void trim();
    static qint64 weight(const Entry &e);

    QByteArray     m_tip;
    QByteArray     m_firstHash;
    QDateTime      m_firstTime;
    QString        m_firstName;
    QVector<Entry> m_entries;
    int            m_nextId = 1;
    qint64         m_weight = 0;
};
