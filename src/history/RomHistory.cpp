/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "RomHistory.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <algorithm>
#include <cstring>

static QByteArray hashOf(const QByteArray &rom)
{
    return QCryptographicHash::hash(rom, QCryptographicHash::Sha1);
}

// ── Differences ─────────────────────────────────────────────────────────────
RomHistory::Patches RomHistory::diff(const QByteArray &from, const QByteArray &to)
{
    Patches out;
    const int common = int(qMin(from.size(), to.size()));
    const char *a = from.constData(), *b = to.constData();
    constexpr int kBlock = 4096, kGap = 8;     // a patch costs more than a few equal bytes
    int begin = -1, end = 0;
    auto flush = [&] {
        if (begin >= 0) out.append({begin, from.mid(begin, end - begin), to.mid(begin, end - begin)});
        begin = -1;
    };
    if (a != b) {
        for (int block = 0; block < common; block += kBlock) {
            const int stop = qMin(common, block + kBlock);
            if (!std::memcmp(a + block, b + block, size_t(stop - block))) continue;
            for (int i = block; i < stop; ++i) {
                if (a[i] == b[i]) continue;
                if (begin >= 0 && i - end > kGap) flush();
                if (begin < 0) begin = i;
                end = i + 1;
            }
        }
        flush();
    }
    if (from.size() != to.size()) out.append({common, from.mid(common), to.mid(common)});
    return out;
}

void RomHistory::apply(QByteArray &rom, const Patches &patches)
{
    for (const Patch &p : patches) rom.replace(p.offset, p.before.size(), p.after);
}

void RomHistory::revert(QByteArray &rom, const Patches &patches)
{
    for (int i = int(patches.size()) - 1; i >= 0; --i)
        rom.replace(patches[i].offset, patches[i].after.size(), patches[i].before);
}

int RomHistory::differentBytes(const Patches &patches)
{
    int n = 0;
    for (const Patch &p : patches) {
        const qsizetype common = qMin(p.before.size(), p.after.size());
        for (qsizetype i = 0; i < common; ++i) n += p.before[i] != p.after[i];
        n += int(qMax(p.before.size(), p.after.size()) - common);
    }
    return n;
}

bool RomHistory::changes(const Patches &patches, qint64 start, qint64 length)
{
    // Sorted and without overlap, as diff() and join() make them.
    auto it = std::lower_bound(patches.begin(), patches.end(), start, [](const Patch &p, qint64 at) {
        return p.offset + qint64(qMax(p.before.size(), p.after.size())) <= at;
    });
    for (; it != patches.end() && it->offset < start + length; ++it) {
        if (it->before.size() != it->after.size()) return true;
        const qint64 lo = qMax<qint64>(start, it->offset) - it->offset;
        const qint64 hi = qMin<qint64>(start + length, it->offset + it->after.size()) - it->offset;
        if (hi > lo && std::memcmp(it->before.constData() + lo, it->after.constData() + lo, size_t(hi - lo)))
            return true;
    }
    return false;
}

RomHistory::Patches RomHistory::join(const Patches &first, const Patches &second)
{
    if (first.isEmpty()) return second;
    if (second.isEmpty()) return first;
    qint64 lo = first.first().offset, hi = lo;
    for (const Patches *list : {&first, &second})
        for (const Patch &p : *list) {
            // The addresses move when the ROM changes its size: keep both steps.
            if (p.before.size() != p.after.size()) return first + second;
            lo = qMin<qint64>(lo, p.offset);
            hi = qMax<qint64>(hi, p.offset + p.after.size());
        }

    // Only bytes known to a patch are filled in; the others stay equal in both
    // and so never become a part of the result.
    QByteArray before(hi - lo, '\0'), after(hi - lo, '\0'), known(hi - lo, '\0');
    for (const Patch &p : first) {
        std::memcpy(before.data() + (p.offset - lo), p.before.constData(), size_t(p.before.size()));
        std::memcpy(after.data() + (p.offset - lo), p.after.constData(), size_t(p.after.size()));
        std::memset(known.data() + (p.offset - lo), 1, size_t(p.after.size()));
    }
    for (const Patch &p : second)
        for (qsizetype i = 0; i < p.after.size(); ++i) {
            const qsizetype at = p.offset - lo + i;
            if (!known[at]) { before[at] = p.before[i]; known[at] = 1; }
            after[at] = p.after[i];
        }
    // diff() may bridge a gap of bytes that no patch knows. Their value is not
    // known here, so split the result at such places.
    Patches out;
    const Patches rough = diff(before, after);
    for (const Patch &p : rough)
        for (int i = 0; i < p.after.size();) {
            if (!known[p.offset + i]) { ++i; continue; }
            int end = i;
            while (end < p.after.size() && known[p.offset + end]) ++end;
            const QByteArray b = p.before.mid(i, end - i), a = p.after.mid(i, end - i);
            if (a != b) out.append({int(lo) + p.offset + i, b, a});
            i = end;
        }
    return out;
}

// ── Recording ───────────────────────────────────────────────────────────────
void RomHistory::start(const QByteArray &rom, const QDateTime &time)
{
    *this = RomHistory();
    m_tip = rom;
    m_firstHash = hashOf(rom);
    m_firstTime = time;
}

qint64 RomHistory::weight(const Entry &e)
{
    qint64 n = 64;
    for (const Patch &p : e.patches) n += 16 + p.before.size() + p.after.size();
    return n;
}

void RomHistory::setMaps(Entry &e, const QStringList &all)
{
    e.mapCount = int(all.size());
    e.maps = all.mid(0, kMaxNames);
}

bool RomHistory::record(const QByteArray &rom, Kind kind, const QString &title,
                        const QDateTime &time, const MapNames &names, int target)
{
    if (!isStarted()) return false;
    Entry e;
    e.patches = diff(m_tip, rom);
    m_tip = rom;                       // shared again with the project, no copy
    if (e.patches.isEmpty()) return false;
    if (names) setMaps(e, names(e.patches));

    // Turning a value up step by step is one change, not thirty.
    if (!m_entries.isEmpty()) {
        Entry &last = m_entries.last();
        const bool replay = kind == Kind::Undo || kind == Kind::Redo;
        const qint64 pause = last.lastTime.msecsTo(time);
        if (last.kind == kind && last.name.isEmpty() && pause >= 0 && pause <= kMergeMs
            && (replay || (kind == Kind::Edit && last.title == title && last.maps == e.maps
                           && last.mapCount == e.mapCount))) {
            m_weight -= weight(last);
            last.patches = join(last.patches, e.patches);
            if (last.patches.isEmpty()) { m_entries.removeLast(); return true; }
            if (replay) {
                if (last.title != title) last.title.clear();     // several different ones
                if (names) setMaps(last, names(last.patches));
            }
            last.bytes = differentBytes(last.patches);
            last.lastTime = time;
            ++last.steps;
            m_weight += weight(last);
            return true;
        }
    }
    e.id = m_nextId++;
    e.kind = kind;
    e.time = e.lastTime = time;
    e.title = title;
    e.target = target;
    e.bytes = differentBytes(e.patches);
    m_weight += weight(e);
    m_entries.append(std::move(e));
    trim();
    return true;
}

void RomHistory::mark(const QString &name, const QString &title, const QDateTime &time)
{
    if (!isStarted()) return;
    const int last = size() - 1;
    if (this->name(last).isEmpty()) { setName(last, name); return; }
    Entry e;
    e.id = m_nextId++;
    e.kind = Kind::Mark;
    e.time = e.lastTime = time;
    e.title = title;
    e.name = name;
    m_weight += weight(e);
    m_entries.append(std::move(e));
}

void RomHistory::setName(int index, const QString &name)
{
    if (index < 0) m_firstName = name;
    else if (index < size()) m_entries[index].name = name;
}

// Too much to keep: the oldest version without a name is given up by joining
// it with the next one. All others stay exactly as they are.
void RomHistory::trim()
{
    int i = 0;
    while (m_entries.size() > kMaxEntries || m_weight > kMaxBytes) {
        while (i < m_entries.size() - 1 && !m_entries[i].name.isEmpty()) ++i;
        if (i >= m_entries.size() - 1) return;
        Entry &next = m_entries[i + 1];
        const Entry &old = m_entries[i];
        m_weight -= weight(old) + weight(next);
        next.patches = join(old.patches, next.patches);
        next.bytes = differentBytes(next.patches);
        for (const QString &map : old.maps)
            if (!next.maps.contains(map)) { next.maps.append(map); ++next.mapCount; }
        next.maps = next.maps.mid(0, kMaxNames);
        next.steps += old.steps;
        m_weight += weight(next);
        m_entries.removeAt(i);
    }
}

int RomHistory::indexOf(int id) const
{
    const auto it = std::lower_bound(m_entries.begin(), m_entries.end(), id,
                                     [](const Entry &e, int wanted) { return e.id < wanted; });
    return it != m_entries.end() && it->id == id ? int(it - m_entries.begin()) : -1;
}

QByteArray RomHistory::state(int index) const
{
    QByteArray rom = m_tip;
    for (int i = size() - 1; i > index; --i) revert(rom, m_entries[i].patches);
    return rom;
}

// ── Storing ─────────────────────────────────────────────────────────────────
static constexpr quint32 kFormat = 1;

QByteArray RomHistory::toBytes() const
{
    QByteArray raw;
    QDataStream s(&raw, QIODevice::WriteOnly);
    s.setVersion(QDataStream::Qt_6_0);
    s << kFormat << m_firstHash << hashOf(m_tip) << m_firstTime.toMSecsSinceEpoch() << m_firstName
      << qint32(m_nextId) << quint32(m_entries.size());
    for (const Entry &e : m_entries) {
        s << qint32(e.id) << quint8(e.kind) << e.time.toMSecsSinceEpoch() << e.lastTime.toMSecsSinceEpoch()
          << e.title << e.name << e.maps << qint32(e.mapCount) << qint32(e.steps) << qint32(e.target)
          << quint32(e.patches.size());
        for (const Patch &p : e.patches) s << qint32(p.offset) << p.before << p.after;
    }
    return qCompress(raw, 1);
}

bool RomHistory::fromBytes(const QByteArray &bytes, const QByteArray &rom, const QByteArray &original,
                           const QString &outsideTitle, const MapNames &names)
{
    const QByteArray raw = qUncompress(bytes);
    if (raw.isEmpty() || rom.isEmpty()) return false;
    QDataStream s(raw);
    s.setVersion(QDataStream::Qt_6_0);
    RomHistory h;
    quint32 format = 0, count = 0;
    qint64 time = 0;
    qint32 nextId = 0;
    QByteArray tipHash;
    s >> format;
    if (format != kFormat) return false;
    s >> h.m_firstHash >> tipHash >> time >> h.m_firstName >> nextId >> count;
    h.m_firstTime = QDateTime::fromMSecsSinceEpoch(time);
    h.m_nextId = nextId;
    int previous = 0;
    for (quint32 i = 0; i < count && s.status() == QDataStream::Ok; ++i) {
        Entry e;
        quint8 kind = 0;
        qint32 id = 0, mapCount = 0, steps = 0, target = 0;
        qint64 from = 0, to = 0;
        quint32 patches = 0;
        s >> id >> kind >> from >> to >> e.title >> e.name >> e.maps >> mapCount >> steps >> target >> patches;
        if (id <= previous || kind > quint8(Kind::Mark)) return false;
        previous = id;
        for (quint32 k = 0; k < patches && s.status() == QDataStream::Ok; ++k) {
            Patch p;
            qint32 offset = 0;
            s >> offset >> p.before >> p.after;
            if (offset < 0) return false;
            p.offset = offset;
            e.patches.append(std::move(p));
        }
        e.id = id;
        e.kind = Kind(kind);
        e.time = QDateTime::fromMSecsSinceEpoch(from);
        e.lastTime = QDateTime::fromMSecsSinceEpoch(to);
        e.mapCount = mapCount;
        e.steps = steps;
        e.target = target;
        e.bytes = differentBytes(e.patches);
        h.m_weight += weight(e);
        h.m_entries.append(std::move(e));
    }
    if (s.status() != QDataStream::Ok || h.m_nextId <= previous) return false;

    if (hashOf(rom) == tipHash) {
        h.m_tip = rom;
    } else {
        if (original.isEmpty() || hashOf(original) != h.m_firstHash) return false;
        h.m_tip = original;
        for (const Entry &e : h.m_entries) apply(h.m_tip, e.patches);
        if (hashOf(h.m_tip) != tipHash) return false;
        h.record(rom, Kind::Outside, outsideTitle, QDateTime::currentDateTime(), names);
    }
    *this = std::move(h);
    return true;
}
