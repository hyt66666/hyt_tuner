/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <QVector>

// Customers and their vehicles, kept in one JSON file on this computer only.
class CustomerStore {
    Q_DECLARE_TR_FUNCTIONS(CustomerStore)
public:
    struct Vehicle {
        QString id;
        QString brand, model, vin, plate, engine, ecu, mileage, notes;
        int     year = 0;
        QStringList projects;               // .rx14proj paths
        QString title() const;
    };
    struct Customer {
        QString id;
        QString number, name, phone, email, address, notes;
        QVector<Vehicle> vehicles;
    };
    // The customer and vehicle data a project carries.
    struct ProjectInfo {
        QString path, number, name, plate, vin, brand, model, ecu, engine;
        int year = 0;
    };
    struct Ref { QString customer, vehicle; };       // ids

    explicit CustomerStore(const QString &path) : m_path(path) {}
    static CustomerStore &instance();                // loads on first use

    // A damaged file is set aside, never overwritten; false plus a message then.
    bool load(QString *error = nullptr);
    bool save(QString *error = nullptr);
    QString loadError() const { return m_loadError; }

    const QVector<Customer> &customers() const { return m_customers; }
    Customer *customer(const QString &id);
    Vehicle  *vehicle(const Ref &ref);

    Customer &addCustomer(const QString &name);
    Vehicle  &addVehicle(Customer &customer);
    void remove(const Ref &ref);                     // vehicle, or customer if vehicle is empty
    // Any field of the customer or one of the vehicles contains all words.
    static bool matches(const Customer &c, const QString &filter);

    // Finds the customer and vehicle of a project, creating what is missing.
    // Existing entries only gain fields that were empty.
    Ref takeFrom(const ProjectInfo &info);
    // Links a saved project to a known vehicle; true when something changed.
    bool linkProject(const ProjectInfo &info);

private:
    QString nextNumber() const;
    Ref find(const ProjectInfo &info) const;
    void link(const Ref &ref, const QString &projectPath);

    QString           m_path;
    QString           m_loadError;
    QVector<Customer> m_customers;
};
