/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "DefLibrary.h"
#include "ecu/Simk4x.h"
#include "edit/MapGrid.h"
#include "edit/MapLocator.h"
#include "io/ols/MapAutoDetect.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>
#include <limits>

namespace {

constexpr quint32 kMagic = 0x52584431;       // "RXD1"
constexpr quint16 kVersion = 1;
constexpr int kProbes = 64, kProbeBytes = 16;
constexpr qint64 kMaxRom = 64 * 1024 * 1024;
const QString kSuffix = QStringLiteral(".rxdef");

// The byte order is written into every map, so a definition keeps its meaning
// in a project that uses the other order.
void pinByteOrder(uint32_t &type, bool &bigEndian, int size, ByteOrder order)
{
    if (type != 0 || (size != 2 && size != 4)) return;
    bigEndian = order == ByteOrder::BigEndian;
    type = uint32_t(size == 2 ? 2 : 4) + (bigEndian ? 0 : 1);
}

int axisCount(const MapInfo &m, const AxisInfo &a)
{
    return &a == &m.xAxis ? mapgrid::columns(m) : mapgrid::rows(m);
}

QDataStream &operator<<(QDataStream &s, const CompuMethod &c)
{
    return s << qint32(c.type) << c.unit << c.format << c.linA << c.linB
             << c.rfA << c.rfB << c.rfC << c.rfD << c.rfE << c.rfF;
}
QDataStream &operator>>(QDataStream &s, CompuMethod &c)
{
    qint32 type = 0;
    s >> type >> c.unit >> c.format >> c.linA >> c.linB
      >> c.rfA >> c.rfB >> c.rfC >> c.rfD >> c.rfE >> c.rfF;
    c.type = CompuMethod::Type(qBound(0, int(type), 2));
    return s;
}
QDataStream &operator<<(QDataStream &s, const AxisInfo &a)
{
    return s << a.inputName << a.scaling << a.hasScaling << a.fixedValues << quint32(a.ptsAddress)
             << qint32(a.ptsCount) << qint32(a.ptsDataSize) << a.ptsSigned << a.hasPtsAddress
             << quint32(a.ptsDataType) << a.ptsBigEndian;
}
QDataStream &operator>>(QDataStream &s, AxisInfo &a)
{
    quint32 address = 0, type = 0;
    qint32 count = 0, size = 0;
    s >> a.inputName >> a.scaling >> a.hasScaling >> a.fixedValues >> address >> count >> size
      >> a.ptsSigned >> a.hasPtsAddress >> type >> a.ptsBigEndian;
    a.ptsAddress = address; a.ptsDataType = type; a.ptsCount = count; a.ptsDataSize = size;
    return s;
}
QDataStream &operator<<(QDataStream &s, const MapInfo &m)
{
    return s << m.name << m.id << m.description << m.type << m.folderPath << quint32(m.address)
             << quint32(m.mapDataOffset) << qint32(m.length) << qint32(m.dimensions.x)
             << qint32(m.dimensions.y) << qint32(m.dataSize) << m.dataSigned << quint32(m.cellDataType)
             << m.cellBigEndian << m.columnMajor << m.hasScaling << m.scaling << m.xAxis << m.yAxis;
}
QDataStream &operator>>(QDataStream &s, MapInfo &m)
{
    quint32 address = 0, offset = 0, type = 0;
    qint32 length = 0, x = 0, y = 0, size = 0;
    s >> m.name >> m.id >> m.description >> m.type >> m.folderPath >> address >> offset >> length
      >> x >> y >> size >> m.dataSigned >> type >> m.cellBigEndian >> m.columnMajor
      >> m.hasScaling >> m.scaling >> m.xAxis >> m.yAxis;
    m.address = m.rawAddress = address; m.mapDataOffset = offset; m.cellDataType = type;
    m.length = length; m.dimensions = {x, y}; m.dataSize = size;
    return s;
}

qint64 cellsEnd(const MapInfo &m) { return qint64(m.cellDataStart()) + MapLocator::cellBytes(m); }
bool overlap(const MapInfo &a, const MapInfo &b)
{
    return a.cellDataStart() < cellsEnd(b) && b.cellDataStart() < cellsEnd(a);
}
bool sameCells(const MapInfo &a, const MapInfo &b)
{
    return a.cellDataStart() == b.cellDataStart() && a.dimensions.x == b.dimensions.x
        && a.dimensions.y == b.dimensions.y && mapgrid::cellWidth(a) == mapgrid::cellWidth(b);
}

bool before(const MapInfo &a, const MapInfo &b) { return a.cellDataStart() < b.cellDataStart(); }

// Those of `maps` that share no cell with one of `by`.
QVector<MapInfo> uncovered(QVector<MapInfo> maps, QVector<MapInfo> by)
{
    std::sort(by.begin(), by.end(), before);
    qint64 longest = 0;
    for (const MapInfo &m : std::as_const(by)) longest = qMax(longest, cellsEnd(m) - m.cellDataStart());
    maps.removeIf([&](const MapInfo &o) {
        auto it = std::lower_bound(by.cbegin(), by.cend(), cellsEnd(o),
            [](const MapInfo &m, qint64 end) { return m.cellDataStart() < end; });
        while (it != by.cbegin() && (--it)->cellDataStart() + longest > o.cellDataStart())
            if (overlap(*it, o)) return true;
        return false;
    });
    return maps;
}

QString romId(const QByteArray &rom)
{
    return QString::fromLatin1(QCryptographicHash::hash(rom, QCryptographicHash::Sha1).toHex().left(24));
}

bool named(const MapInfo &m) { return !m.name.trimmed().isEmpty() && !ols::MapAutoDetect::isAutoName(m.name); }
constexpr int kNoPlace = 40;                 // linkConfidence of maps that were not found

} // namespace

// The unsure maps come last: versions that do not know them stop before.
QByteArray DefLibrary::pack(const Body &body)
{
    QByteArray raw;
    QDataStream s(&raw, QIODevice::WriteOnly);
    s.setVersion(QDataStream::Qt_6_0);
    s << quint32(body.maps.size());
    for (const MapInfo &m : body.maps) s << m;
    s << body.rom;
    if (body.unsure.isEmpty()) return raw;
    s << quint32(body.unsure.size());
    for (const MapInfo &m : body.unsure) s << m << qint32(m.linkConfidence);
    return raw;
}

int DefLibrary::MatchResult::certain() const
{
    return int(std::count_if(maps.cbegin(), maps.cend(),
                             [](const Match &m) { return m.score >= kSafeScore; }));
}

DefLibrary &DefLibrary::instance()
{
    static DefLibrary library(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                              + QStringLiteral("/definitions"));
    return library;
}

QString DefLibrary::filePath(const QString &id) const
{
    return m_folder + QLatin1Char('/') + id + kSuffix;
}

bool DefLibrary::isKnown(const MapInfo &m)
{
    // Stricter than kSafeScore: a mistake must not spread from ROM to ROM.
    const bool uncertain = m.linkConfidence > 0 && m.linkConfidence < 90;
    return named(m) && !uncertain;
}

bool DefLibrary::isUnsure(const MapInfo &m)
{
    return named(m) && !isKnown(m) && m.linkConfidence != kNoPlace;
}

// ── Files ────────────────────────────────────────────────────────────────────

bool DefLibrary::read(const QString &path, Entry *e, Body *body)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QDataStream s(&f);
    s.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    quint16 version = 0;
    s >> magic >> version;
    if (magic != kMagic || version != kVersion) return false;
    qint32 maps = 0;
    bool big = true;
    s >> e->id >> e->label >> e->producer >> e->ecu >> e->software >> e->path >> e->changed
      >> maps >> e->romSize >> big >> e->probes;
    e->maps = maps;
    e->byteOrder = big ? ByteOrder::BigEndian : ByteOrder::LittleEndian;
    if (s.status() != QDataStream::Ok || e->id.isEmpty() || e->romSize <= 0 || e->romSize > kMaxRom)
        return false;
    if (!body) return true;

    QByteArray packed;
    s >> packed;
    if (s.status() != QDataStream::Ok) return false;
    const QByteArray raw = qUncompress(packed);
    QDataStream b(raw);
    b.setVersion(QDataStream::Qt_6_0);
    quint32 count = 0;
    b >> count;
    for (quint32 i = 0; i < count && b.status() == QDataStream::Ok; ++i) {
        MapInfo m;
        b >> m;
        body->maps.append(m);
    }
    b >> body->rom;
    if (b.status() == QDataStream::Ok && !b.atEnd()) {
        b >> count;
        for (quint32 i = 0; i < count && b.status() == QDataStream::Ok; ++i) {
            MapInfo m;
            qint32 confidence = 0;
            b >> m >> confidence;
            m.linkConfidence = qBound(1, int(confidence), 89);
            body->unsure.append(m);
        }
    }
    if (b.status() != QDataStream::Ok || body->rom.size() != e->romSize) return false;
    for (auto *maps : {&body->maps, &body->unsure})
        maps->removeIf([&](const MapInfo &m) { return !mapgrid::fits(body->rom, m); });
    return true;
}

bool DefLibrary::write(const Entry &e, const Body &body, QString *error) const
{
    auto fail = [&](const QString &why) { if (error) *error = why; return false; };
    if (!QDir().mkpath(m_folder)) return fail(tr("The folder cannot be created"));
    QSaveFile f(filePath(e.id));
    if (!f.open(QIODevice::WriteOnly)) return fail(f.errorString());
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QDataStream s(&f);
    s.setVersion(QDataStream::Qt_6_0);
    s << kMagic << kVersion << e.id << e.label << e.producer << e.ecu << e.software << e.path
      << e.changed << qint32(e.maps) << e.romSize << (e.byteOrder == ByteOrder::BigEndian)
      << e.probes << qCompress(pack(body));
    if (s.status() != QDataStream::Ok || !f.commit()) return fail(f.errorString());
    return true;
}

QVector<DefLibrary::Entry> DefLibrary::entries(int *damaged) const
{
    QMutexLocker lock(&m_mutex);
    QVector<Entry> out;
    if (damaged) *damaged = 0;
    const QFileInfoList files = QDir(m_folder).entryInfoList({QLatin1Char('*') + kSuffix}, QDir::Files);
    for (const QFileInfo &f : files) {
        Entry e;
        if (read(f.filePath(), &e, nullptr) && e.id == f.completeBaseName()) out.append(e);
        else if (damaged) ++*damaged;
    }
    std::sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) { return a.changed > b.changed; });
    return out;
}

bool DefLibrary::remove(const QString &id)
{
    QMutexLocker lock(&m_mutex);
    m_seen.remove(id);
    return QFile::remove(filePath(id));
}

DefLibrary::Added DefLibrary::add(const Source &source, QString *error)
{
    if (source.rom.isEmpty() || source.rom.size() > kMaxRom) return Added::NothingUseful;
    QVector<MapInfo> maps, unsure;
    for (MapInfo m : source.maps) {
        const bool known = isKnown(m);
        if ((!known && !isUnsure(m)) || !mapgrid::fits(source.rom, m)) continue;
        pinByteOrder(m.cellDataType, m.cellBigEndian, m.dataSize, source.byteOrder);
        for (AxisInfo *a : {&m.xAxis, &m.yAxis})
            pinByteOrder(a->ptsDataType, a->ptsBigEndian, a->ptsDataSize, source.byteOrder);
        (known ? maps : unsure).append(m);
    }
    if (maps.isEmpty()) return Added::NothingUseful;

    const QString id = romId(source.rom);
    // Called on every save, so the usual "nothing new" must be cheap.
    const QByteArray input = QCryptographicHash::hash(
        pack({maps, unsure, (source.label + source.ecu + source.software + source.path).toUtf8()}),
        QCryptographicHash::Sha1);
    QMutexLocker lock(&m_mutex);
    const bool exists = QFile::exists(filePath(id));
    if (exists && m_seen.value(id) == input) return Added::Unchanged;

    Entry old;
    Body oldBody;
    const bool known = exists && read(filePath(id), &old, &oldBody);
    if (exists && !known)                    // never overwrite what cannot be read
        QFile::rename(filePath(id), filePath(id) + QStringLiteral(".damaged-")
                      + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    // The same ROM may be described by several files.  New definitions replace
    // the ones they overlap, everything else stays.  An unsure one replaces a
    // certain one only if the file it came from has changed its mind.
    const bool sameFile = !source.path.isEmpty() && source.path == old.path;
    const QVector<MapInfo> fresh = maps;
    maps += uncovered(oldBody.maps, sameFile ? fresh + unsure : fresh);
    if (!sameFile) unsure = uncovered(unsure, maps.mid(fresh.size()));
    unsure += uncovered(oldBody.unsure, maps + unsure);
    for (auto *list : {&maps, &unsure})
        std::stable_sort(list->begin(), list->end(), before);

    // Keep only the bytes that belong to maps; the rest is blank.
    Body body;
    body.maps = maps;
    body.unsure = unsure;
    body.rom = QByteArray(source.rom.size(), '\0');
    auto keep = [&](qint64 from, qint64 bytes) {
        if (from >= 0 && bytes > 0 && from + bytes <= source.rom.size())
            body.rom.replace(from, bytes, source.rom.constData() + from, bytes);
    };
    const QVector<MapInfo> all = maps + unsure;
    for (const MapInfo &m : all) {
        keep(m.address, cellsEnd(m) - m.address);
        for (const AxisInfo *a : {&m.xAxis, &m.yAxis})
            if (a->hasPtsAddress)
                keep(a->ptsAddress, qint64(axisCount(m, *a)) * mapgrid::cellWidth(mapgrid::axisAsMap(*a, 1)));
    }

    Entry e;
    e.id        = id;
    auto field = [&](const QString &now, const QString &before) { return now.trimmed().isEmpty() ? before : now.trimmed(); };
    e.label     = field(source.label, old.label);
    e.producer  = field(source.producer, old.producer);
    e.ecu       = field(source.ecu, old.ecu);
    e.software  = field(source.software, old.software);
    e.path      = field(source.path, old.path);
    e.changed   = QDateTime::currentDateTime();
    e.maps      = int(all.size());
    e.romSize   = source.rom.size();
    e.byteOrder = source.byteOrder;
    if (known && e.label == old.label && e.producer == old.producer && e.ecu == old.ecu
        && e.software == old.software && e.path == old.path && e.byteOrder == old.byteOrder
        && pack({body.maps, body.unsure, {}}) == pack({oldBody.maps, oldBody.unsure, {}})) {
        m_seen.insert(id, input);
        return Added::Unchanged;
    }

    QVector<QByteArray> samples;
    for (const MapInfo &m : std::as_const(maps)) {
        const QByteArray sig = MapLocator::signature(body.rom, m);
        const QByteArray mid = sig.mid(qMax<qsizetype>(0, sig.size() / 2 - kProbeBytes / 2), kProbeBytes);
        if (MapLocator::distinctive(mid)) samples.append(mid);
    }
    for (int i = 0, n = qMin(kProbes, int(samples.size())); i < n; ++i)
        e.probes.append(samples[qsizetype(i) * samples.size() / n]);

    if (!write(e, body, error)) return Added::Failed;
    m_seen.insert(id, input);
    return known ? Added::Updated : Added::New;
}

// ── Matching ─────────────────────────────────────────────────────────────────

// The version number alone could be a coincidence: most maps must also be the
// same.  A tune changes a few of them, another layout nearly all.
bool DefLibrary::samePlaces(const Body &body, const QByteArray &rom)
{
    if (body.rom.size() != rom.size()) return false;
    int all = 0, same = 0;
    for (const MapInfo &m : body.maps) {
        const QByteArray sig = MapLocator::signature(body.rom, m);
        if (!MapLocator::distinctive(sig)) continue;
        ++all;
        same += sig == MapLocator::signature(rom, m);
    }
    return all >= 3 && same * 2 > all;
}

DefLibrary::MatchResult DefLibrary::match(const QByteArray &rom, uint32_t baseAddress) const
{
    MatchResult result;
    const QVector<Entry> all = entries();
    if (all.isEmpty() || rom.isEmpty()) return result;
    const RomIndex index(rom);
    const QString ownId = romId(rom), software = Simk4x::identify(rom).software;

    struct Candidate { Entry entry; QVector<Match> maps; int proven = 0; };
    QVector<Candidate> candidates;
    for (const Entry &e : all) {
        const bool sameVersion = !software.isEmpty() && e.software.compare(software, Qt::CaseInsensitive) == 0;
        const bool worthIt = e.probes.isEmpty() || e.id == ownId || sameVersion
            || std::any_of(e.probes.cbegin(), e.probes.cend(),
                           [&](const QByteArray &p) { return !index.find(p, 1).isEmpty(); });
        if (!worthIt) continue;
        Candidate c;
        Body body;
        {
            QMutexLocker lock(&m_mutex);
            if (!read(filePath(e.id), &c.entry, &body)) continue;
        }
        if (e.id == ownId || (sameVersion && samePlaces(body, rom))) {
            const auto take = [&](const MapInfo &m, int score) {
                Match r;
                r.map = m;
                r.map.rawAddress = m.address + baseAddress;
                r.map.linkConfidence = r.score = score;
                r.inPlace = true;
                r.from = e.label;
                if (score < kSafeScore) r.notes << tr("The place is certain, the name is not");
                c.maps.append(r);
            };
            for (const MapInfo &m : std::as_const(body.maps)) take(m, 100);
            for (const MapInfo &m : std::as_const(body.unsure)) take(m, m.linkConfidence);
            c.proven = std::numeric_limits<int>::max() - (e.id == ownId ? 0 : 1);
            candidates.append(c);
            continue;
        }
        MapLocator locator({body.rom, e.byteOrder}, body.maps, index, e.byteOrder);
        int provable = 0;
        QHash<uint32_t, QSet<uint32_t>> uses;        // target cells → source cells
        QVector<uint32_t> from;
        for (const MapInfo &m : std::as_const(body.maps)) {
            const QByteArray sig = MapLocator::signature(body.rom, m);
            const bool telling = MapLocator::distinctive(sig);
            provable += telling;
            const MapLocator::Hit hit = locator.find(m);
            if (!hit.found) continue;
            Match r;
            r.map = m;
            const bool axes = locator.move(r.map, hit);
            r.map.rawAddress = r.map.address + baseAddress;
            r.score = hit.score;
            r.from = e.label;
            if (hit.copies)       r.notes << tr("Several identical copies exist; the right one is not certain");
            if (hit.elsewhere)    r.notes << tr("Found at a different place than its neighbours");
            if (hit.changedStock) r.notes << tr("The values differ from the library; please check them");
            if (!axes)            r.notes << tr("The axis was not found");
            // Unrelated ROMs share short tables by chance.  Long ones, or ones
            // that lie the same way as their neighbours, are no coincidence.
            const bool isLong = sig.size() >= 64 && QSet<char>(sig.cbegin(), sig.cend()).size() >= 12;
            if (telling && !hit.changedStock && hit.score >= 85 && (hit.confirmed || isLong)) ++c.proven;
            uses[r.map.cellDataStart()].insert(m.cellDataStart());
            from.append(m.cellDataStart());
            c.maps.append(r);
        }
        if (c.proven < 3 && (c.proven < 1 || c.proven * 2 < provable)) continue;
        for (Match &r : c.maps)
            if (uses.value(r.map.cellDataStart()).size() > 1) {
                r.score = qMin(r.score, 30);
                r.notes << tr("Another map was matched to the same address");
            }
        c.maps.removeIf([](const Match &r) { return r.score < 50; });
        for (Match &r : c.maps) r.map.linkConfidence = r.score;
        candidates.append(c);
    }

    // The closest relative goes first; others only fill what it leaves open.
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        return a.proven > b.proven;
    });
    struct Placed { qint64 end; int entry; };
    QMultiMap<qint64, Placed> placed;
    qint64 longest = 0;
    for (const bool certain : {true, false})
        for (int i = 0; i < candidates.size(); ++i)
            for (const Match &r : std::as_const(candidates[i].maps)) {
                if ((r.inPlace || r.score >= kSafeScore) != certain) continue;
                const qint64 begin = r.map.cellDataStart(), end = cellsEnd(r.map);
                bool taken = false;
                for (auto it = placed.lowerBound(begin - longest); it != placed.cend() && it.key() < end; ++it)
                    if (it->entry != i && it->end > begin) { taken = true; break; }
                if (taken) continue;
                placed.insert(begin, {end, i});
                longest = qMax(longest, end - begin);
                result.maps.append(r);
                if (!result.from.contains(r.from)) result.from << r.from;
            }
    std::stable_sort(result.maps.begin(), result.maps.end(), [](const Match &a, const Match &b) {
        return a.map.cellDataStart() < b.map.cellDataStart();
    });
    if (!candidates.isEmpty()) result.byteOrder = candidates.first().entry.byteOrder;
    return result;
}

namespace {
using CellIndex = QMultiHash<uint32_t, int>;     // address of the cells → map
CellIndex indexCells(const QVector<MapInfo> &maps)
{
    CellIndex at;
    for (int i = 0; i < maps.size(); ++i) at.insert(maps[i].cellDataStart(), i);
    return at;
}
bool isDefined(const MapInfo &m, const QVector<MapInfo> &maps, const CellIndex &at, int *scanned = nullptr)
{
    const auto range = at.equal_range(m.cellDataStart());
    for (auto it = range.first; it != range.second; ++it) {
        if (ols::MapAutoDetect::isAutoName(maps[*it].name)) { if (scanned) *scanned = *it; }
        else if (maps[*it].name == m.name || sameCells(maps[*it], m)) return true;
    }
    return false;
}
} // namespace

QVector<DefLibrary::Match> DefLibrary::news(const QVector<Match> &matches, const QVector<MapInfo> &maps)
{
    const CellIndex at = indexCells(maps);
    QVector<Match> out;
    for (const Match &r : matches)
        if (!isDefined(r.map, maps, at)) out.append(r);
    return out;
}

int DefLibrary::apply(const QVector<Match> &matches, QVector<MapInfo> &maps)
{
    // Two matches may share their cells, a limit in km/h and in mph for example.
    CellIndex at = indexCells(maps);
    QSet<std::pair<QString, uint32_t>> done;
    int added = 0;
    for (const Match &r : matches) {
        int scanned = -1;
        const std::pair<QString, uint32_t> id(r.map.name, r.map.cellDataStart());
        if (done.contains(id) || isDefined(r.map, maps, at, &scanned)) continue;
        done.insert(id);
        if (scanned >= 0) {
            const QString notes = maps[scanned].userNotes;
            maps[scanned] = r.map;
            maps[scanned].userNotes = notes;
            at.remove(r.map.cellDataStart(), scanned);
        } else {
            maps.append(r.map);
        }
        ++added;
    }
    return added;
}

void DefLibrary::dropCovered(QVector<MapInfo> &scanned, const QVector<MapInfo> &maps)
{
    QMultiMap<qint64, qint64> ranges;
    qint64 longest = 0;
    for (const MapInfo &m : maps) {
        ranges.insert(m.cellDataStart(), cellsEnd(m));
        longest = qMax(longest, cellsEnd(m) - m.cellDataStart());
    }
    scanned.removeIf([&](const MapInfo &s) {
        for (auto it = ranges.lowerBound(qint64(s.cellDataStart()) - longest);
             it != ranges.cend() && it.key() < cellsEnd(s); ++it)
            if (*it > s.cellDataStart()) return true;
        return false;
    });
}
