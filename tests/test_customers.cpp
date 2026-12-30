/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "crm/CustomerStore.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

int main()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("sub/customers.json");
    QString err;
    {
        CustomerStore s(path);
        CHECK(s.load() && s.customers().isEmpty(), "no file yet is fine");
        CustomerStore::ProjectInfo a;
        a.path = "/p/one.rx14proj";
        a.name = QString::fromUtf8("张三");
        a.vin = "WAUZZZ8E35A000001";
        a.brand = "Audi";
        a.model = "A4";
        a.year = 2005;
        const auto r1 = s.takeFrom(a);
        CHECK(s.customers().size() == 1 && s.customers()[0].number == "0001", "customer created");
        CHECK(s.vehicle(r1) && s.vehicle(r1)->title() == QString::fromUtf8("Audi A4 · 2005"), "title");

        a.path = "/p/two.rx14proj";
        a.vin = "wauzzz8e35a000001 ";
        a.name = "typo";
        const auto r2 = s.takeFrom(a);
        CHECK(r2.vehicle == r1.vehicle && s.customers().size() == 1, "same VIN is the same car");
        CHECK(s.vehicle(r1)->projects.size() == 2 && s.customers()[0].name == QString::fromUtf8("张三"),
              "existing data is not overwritten");

        a.vin = "WAUZZZ8E35A000002";
        a.name = QString::fromUtf8("张三");
        a.path = "/p/three.rx14proj";
        const auto r3 = s.takeFrom(a);
        CHECK(r3.customer == r1.customer && r3.vehicle != r1.vehicle, "other VIN is another car");

        CustomerStore::ProjectInfo b;
        b.path = "/p/four.rx14proj";
        CHECK(!s.linkProject(b), "a project without data is not linked");
        b.name = QString::fromUtf8("张三");
        b.number = "0777";
        CHECK(!s.linkProject(b), "same name but other number is not the same customer");
        b.vin = "WAUZZZ8E35A000002";
        CHECK(s.linkProject(b) && !s.linkProject(b), "linked once by VIN");
        b.path = "/p/one.rx14proj";
        CHECK(s.linkProject(b) && !s.vehicle(r1)->projects.contains(b.path), "moves to the other car");

        CHECK(CustomerStore::matches(s.customers()[0], "audi 000002"), "search across fields");
        CHECK(!CustomerStore::matches(s.customers()[0], "bmw"), "no match");
        CHECK(!CustomerStore::matches(s.customers()[0], r1.vehicle.left(8)), "ids are not searched");
        s.customer(r1.customer)->number = "0041";
        CHECK(s.addCustomer("B").number == "0042", "next number");
        CHECK(s.save(&err), err);
    }
    {
        CustomerStore s(path);
        CHECK(s.load() && s.customers().size() == 2 && s.customers()[0].vehicles.size() == 2
              && s.customers()[0].vehicles[0].year == 2005, "round trip");
        const auto &c = s.customers()[0];
        s.remove({c.id, c.vehicles[0].id});
        CHECK(s.customers()[0].vehicles.size() == 1, "delete vehicle");
        s.remove({s.customers()[0].id, {}});
        CHECK(s.customers().size() == 1 && s.customers()[0].name == "B", "delete customer");
#ifndef Q_OS_WIN                                     // the user folder protects it there
        CHECK(QFile::permissions(path).testFlag(QFileDevice::ReadOther) == false, "private file");
#endif
    }
    {
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly), "open");
        f.write("{\"customers\": [ broken");
        f.close();
        CustomerStore s(path);
        CHECK(!s.load(&err) && !err.isEmpty(), "damaged file is reported");
        s.addCustomer("New");
        CHECK(s.save(&err), err);
        const auto kept = QDir(dir.filePath("sub")).entryList({"*.damaged-*"});
        CHECK(kept.size() == 1, "damaged file is kept");
        CustomerStore again(path);
        CHECK(again.load() && again.customers().size() == 1, "works again afterwards");
    }
    return finish();
}
