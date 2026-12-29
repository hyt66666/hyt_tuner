/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "CustomerStore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace {

struct CField { const char *key; QString CustomerStore::Customer::*field; };
constexpr CField kCustomer[] = {
    {"id", &CustomerStore::Customer::id},           {"number", &CustomerStore::Customer::number},
    {"name", &CustomerStore::Customer::name},       {"phone", &CustomerStore::Customer::phone},
    {"email", &CustomerStore::Customer::email},     {"address", &CustomerStore::Customer::address},
    {"notes", &CustomerStore::Customer::notes},
};
struct VField { const char *key; QString CustomerStore::Vehicle::*field; };
constexpr VField kVehicle[] = {
    {"id", &CustomerStore::Vehicle::id},            {"brand", &CustomerStore::Vehicle::brand},
    {"model", &CustomerStore::Vehicle::model},      {"vin", &CustomerStore::Vehicle::vin},
    {"plate", &CustomerStore::Vehicle::plate},      {"engine", &CustomerStore::Vehicle::engine},
    {"ecu", &CustomerStore::Vehicle::ecu},          {"mileage", &CustomerStore::Vehicle::mileage},
    {"notes", &CustomerStore::Vehicle::notes},
};

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
bool same(const QString &a, const QString &b)
{
    return !a.trimmed().isEmpty() && a.trimmed().compare(b.trimmed(), Qt::CaseInsensitive) == 0;
}
void fillEmpty(QString &field, const QString &value)
{
    if (field.trimmed().isEmpty()) field = value.trimmed();
}

} // namespace

QString CustomerStore::Vehicle::title() const
{
    QStringList parts;
    for (const QString &s : {QString(brand + QLatin1Char(' ') + model).simplified(),
                             year > 0 ? QString::number(year) : QString(), plate})
        if (!s.isEmpty()) parts << s;
    if (parts.isEmpty() && !vin.isEmpty()) parts << vin;
    return parts.isEmpty() ? CustomerStore::tr("(new vehicle)") : parts.join(QStringLiteral(" · "));
}

CustomerStore &CustomerStore::instance()
{
    static CustomerStore store = [] {
        CustomerStore s(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                        + QStringLiteral("/customers.json"));
        s.load();
        return s;
    }();
    return store;
}

bool CustomerStore::load(QString *error)
{
    m_customers.clear();
    m_loadError.clear();
    QFile f(m_path);
    if (!f.exists()) return true;                    // nothing entered yet

    QString reason;
    QJsonDocument doc;
    if (!f.open(QIODevice::ReadOnly)) {
        reason = f.errorString();
    } else {
        QJsonParseError parse;
        doc = QJsonDocument::fromJson(f.readAll(), &parse);
        f.close();
        if (parse.error != QJsonParseError::NoError) reason = parse.errorString();
        else if (!doc.object().value(QStringLiteral("customers")).isArray())
            reason = tr("unknown format");
    }
    if (!reason.isEmpty()) {
        const QString aside = m_path + QStringLiteral(".damaged-")
            + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
        const bool moved = QFile::rename(m_path, aside);
        m_loadError = tr("The customer list could not be read (%1).").arg(reason) + QLatin1Char(' ')
            + (moved ? tr("The file was kept as %1.").arg(QFileInfo(aside).fileName())
                     : tr("Changes cannot be saved until the file is readable."));
        if (error) *error = m_loadError;
        return false;
    }

    for (const auto &cv : doc.object().value(QStringLiteral("customers")).toArray()) {
        const QJsonObject co = cv.toObject();
        Customer c;
        for (const CField &k : kCustomer) c.*k.field = co.value(QLatin1String(k.key)).toString();
        if (c.id.isEmpty()) c.id = newId();
        for (const auto &vv : co.value(QStringLiteral("vehicles")).toArray()) {
            const QJsonObject vo = vv.toObject();
            Vehicle v;
            for (const VField &k : kVehicle) v.*k.field = vo.value(QLatin1String(k.key)).toString();
            if (v.id.isEmpty()) v.id = newId();
            v.year = vo.value(QStringLiteral("year")).toInt();
            for (const auto &p : vo.value(QStringLiteral("projects")).toArray())
                v.projects << p.toString();
            c.vehicles.append(v);
        }
        m_customers.append(c);
    }
    return true;
}

bool CustomerStore::save(QString *error)
{
    auto fail = [&](const QString &why) { if (error) *error = why; return false; };
    // An unreadable file that could not be set aside still holds the user's data.
    if (!m_loadError.isEmpty() && QFile::exists(m_path)) return fail(m_loadError);

    QJsonArray list;
    for (const Customer &c : m_customers) {
        QJsonObject co;
        for (const CField &k : kCustomer) co[QLatin1String(k.key)] = c.*k.field;
        QJsonArray vehicles;
        for (const Vehicle &v : c.vehicles) {
            QJsonObject vo;
            for (const VField &k : kVehicle) vo[QLatin1String(k.key)] = v.*k.field;
            vo[QStringLiteral("year")] = v.year;
            vo[QStringLiteral("projects")] = QJsonArray::fromStringList(v.projects);
            vehicles.append(vo);
        }
        co[QStringLiteral("vehicles")] = vehicles;
        list.append(co);
    }
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath())) return fail(tr("The folder cannot be created"));
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) return fail(f.errorString());
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);     // personal data
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                      {QStringLiteral("customers"), list}}).toJson());
    if (!f.commit()) return fail(f.errorString());
    m_loadError.clear();
    return true;
}

CustomerStore::Customer *CustomerStore::customer(const QString &id)
{
    for (Customer &c : m_customers)
        if (c.id == id) return &c;
    return nullptr;
}

CustomerStore::Vehicle *CustomerStore::vehicle(const Ref &ref)
{
    if (Customer *c = customer(ref.customer))
        for (Vehicle &v : c->vehicles)
            if (v.id == ref.vehicle) return &v;
    return nullptr;
}

QString CustomerStore::nextNumber() const
{
    int highest = 0;
    for (const Customer &c : m_customers) {
        bool ok = false;
        const int n = c.number.toInt(&ok);
        if (ok) highest = qMax(highest, n);
    }
    return QStringLiteral("%1").arg(highest + 1, 4, 10, QLatin1Char('0'));
}

CustomerStore::Customer &CustomerStore::addCustomer(const QString &name)
{
    Customer c;
    c.id = newId();
    c.number = nextNumber();
    c.name = name.trimmed();
    m_customers.append(c);
    return m_customers.last();
}

CustomerStore::Vehicle &CustomerStore::addVehicle(Customer &c)
{
    Vehicle v;
    v.id = newId();
    c.vehicles.append(v);
    return c.vehicles.last();
}

void CustomerStore::remove(const Ref &ref)
{
    if (ref.vehicle.isEmpty())
        m_customers.removeIf([&](const Customer &c) { return c.id == ref.customer; });
    else if (Customer *c = customer(ref.customer))
        c->vehicles.removeIf([&](const Vehicle &v) { return v.id == ref.vehicle; });
}

bool CustomerStore::matches(const Customer &c, const QString &filter)
{
    QString all;
    for (const CField &k : kCustomer) if (k.field != &Customer::id) all += c.*k.field + QLatin1Char('\n');
    for (const Vehicle &v : c.vehicles) {
        for (const VField &k : kVehicle) if (k.field != &Vehicle::id) all += v.*k.field + QLatin1Char('\n');
        if (v.year) all += QString::number(v.year) + QLatin1Char('\n');
    }
    const auto words = filter.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &w : words)
        if (!all.contains(w, Qt::CaseInsensitive)) return false;
    return true;
}

CustomerStore::Ref CustomerStore::find(const ProjectInfo &info) const
{
    // The VIN identifies the car whatever else is written in the project.
    for (const Customer &c : m_customers)
        for (const Vehicle &v : c.vehicles)
            if (same(info.vin, v.vin)) return {c.id, v.id};

    for (const Customer &c : m_customers) {
        const bool byNumber = same(info.number, c.number) && (info.name.trimmed().isEmpty() || same(info.name, c.name));
        const bool byName = info.number.trimmed().isEmpty() && same(info.name, c.name);
        if (!byNumber && !byName) continue;
        Ref ref{c.id, {}};
        for (const Vehicle &v : c.vehicles) {
            // Two different VINs are two cars, even with equal other data.
            if (!info.vin.trimmed().isEmpty() && !v.vin.trimmed().isEmpty()) continue;
            const bool plate = same(info.plate, v.plate);
            const bool type = (info.plate.trimmed().isEmpty() || v.plate.trimmed().isEmpty())
                              && same(info.brand, v.brand) && same(info.model, v.model);
            if (plate || type) { ref.vehicle = v.id; break; }
        }
        return ref;
    }
    return {};
}

void CustomerStore::link(const Ref &ref, const QString &path)
{
    if (path.isEmpty()) return;
    for (Customer &c : m_customers)
        for (Vehicle &v : c.vehicles) {
            if (c.id == ref.customer && v.id == ref.vehicle) {
                if (!v.projects.contains(path)) v.projects.append(path);
            } else {
                v.projects.removeAll(path);          // a project belongs to one car
            }
        }
}

CustomerStore::Ref CustomerStore::takeFrom(const ProjectInfo &info)
{
    Ref ref = find(info);
    Customer *c = customer(ref.customer);
    if (!c) {
        c = &addCustomer(info.name.trimmed().isEmpty() ? tr("(no name)") : info.name);
        if (!info.number.trimmed().isEmpty()) c->number = info.number.trimmed();
        ref = {c->id, {}};
    }
    Vehicle *v = vehicle(ref);
    if (!v) {
        v = &addVehicle(*c);
        ref.vehicle = v->id;
    }
    fillEmpty(v->brand, info.brand);
    fillEmpty(v->model, info.model);
    fillEmpty(v->vin, info.vin);
    fillEmpty(v->plate, info.plate);
    fillEmpty(v->ecu, info.ecu);
    fillEmpty(v->engine, info.engine);
    if (!v->year) v->year = info.year;
    link(ref, info.path);
    return ref;
}

bool CustomerStore::linkProject(const ProjectInfo &info)
{
    const Ref ref = find(info);
    const Vehicle *v = vehicle(ref);
    if (!v || info.path.isEmpty() || v->projects.contains(info.path)) return false;
    link(ref, info.path);
    return true;
}
