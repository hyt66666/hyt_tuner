/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "CustomersDlg.h"
#include "theme.h"
#include "project.h"
#include "projectregistry.h"

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace {
enum Role { CustomerId = Qt::UserRole, VehicleId };
enum Page { PageEmpty, PageCustomer, PageVehicle };
QString customerTitle(const CustomerStore::Customer &c)
{
    const QString name = c.name.isEmpty() ? CustomersDlg::tr("(new customer)") : c.name;
    return c.number.isEmpty() ? name : c.number + QStringLiteral("  ") + name;
}
} // namespace

CustomersDlg::CustomersDlg(CustomerStore &store, Project *project, QWidget *parent)
    : QDialog(parent), m_store(store), m_project(project)
{
    setWindowTitle(tr("Customers and vehicles"));
    resize(900, 600);
    auto *root = new QVBoxLayout(this);
    if (!store.loadError().isEmpty()) {
        auto *warn = new QLabel(store.loadError());
        warn->setWordWrap(true);
        warn->setStyleSheet(Theme::css(QStringLiteral("color:#f0883e;")));
        root->addWidget(warn);
    }

    auto *split = new QSplitter();
    root->addWidget(split, 1);

    auto *left = new QWidget();
    auto *leftLay = new QVBoxLayout(left);
    leftLay->setContentsMargins(0, 0, 0, 0);
    m_search = new QLineEdit();
    m_search->setPlaceholderText(tr("Search name, phone, plate, VIN…"));
    m_search->setClearButtonEnabled(true);
    leftLay->addWidget(m_search);
    m_tree = new QTreeWidget();
    m_tree->setHeaderHidden(true);
    leftLay->addWidget(m_tree, 1);
    auto *leftButtons = new QHBoxLayout();
    auto *newCustomer = new QPushButton(tr("New customer"));
    m_newVehicle = new QPushButton(tr("New vehicle"));
    m_delete = new QPushButton(tr("Delete"));
    for (auto *b : {newCustomer, m_newVehicle, m_delete}) {
        b->setAutoDefault(false);
        leftButtons->addWidget(b);
    }
    leftLay->addLayout(leftButtons);
    split->addWidget(left);

    m_pages = new QStackedWidget();
    auto *empty = new QLabel(tr("Create a customer, or take the data from a project."));
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    m_pages->addWidget(empty);

    using C = CustomerStore::Customer;
    using V = CustomerStore::Vehicle;
    auto *customerPage = new QWidget();
    auto *cf = new QFormLayout(customerPage);
    cf->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    customerField(cf, tr("Name:"), &C::name)->setObjectName(QStringLiteral("customerName"));
    customerField(cf, tr("Customer no.:"), &C::number);
    customerField(cf, tr("Phone:"), &C::phone);
    customerField(cf, tr("E-mail:"), &C::email);
    customerField(cf, tr("Address:"), &C::address);
    m_customerNotes = new QPlainTextEdit();
    cf->addRow(tr("Notes:"), m_customerNotes);
    m_pages->addWidget(customerPage);

    auto *vehiclePage = new QWidget();
    auto *vf = new QFormLayout(vehiclePage);
    vf->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    vehicleField(vf, tr("Brand:"), &V::brand)->setObjectName(QStringLiteral("vehicleBrand"));
    vehicleField(vf, tr("Model:"), &V::model);
    m_year = new QSpinBox();
    m_year->setRange(0, 2100);
    m_year->setSpecialValueText(QStringLiteral(" "));
    vf->addRow(tr("Year:"), m_year);
    vehicleField(vf, tr("Licence plate:"), &V::plate);
    vehicleField(vf, tr("VIN:"), &V::vin);
    vehicleField(vf, tr("Engine:"), &V::engine);
    vehicleField(vf, tr("ECU:"), &V::ecu);
    vehicleField(vf, tr("Mileage:"), &V::mileage);
    m_vehicleNotes = new QPlainTextEdit();
    m_vehicleNotes->setMaximumHeight(90);
    vf->addRow(tr("Notes:"), m_vehicleNotes);
    m_projects = new QListWidget();
    m_projects->setToolTip(tr("Double-click to open"));
    vf->addRow(tr("Projects:"), m_projects);
    m_pages->addWidget(vehiclePage);
    split->addWidget(m_pages);
    split->setSizes({330, 570});

    auto *bottom = new QHBoxLayout();
    m_apply = new QPushButton(tr("Use for the current project"));
    m_apply->setToolTip(tr("Writes customer and vehicle into the properties of the open project"));
    auto *take = new QPushButton(tr("Take from the current project"));
    auto *import = new QPushButton(tr("Import from saved projects"));
    import->setToolTip(tr("Adds the customers named in all projects of the project manager"));
    auto *close = new QPushButton(tr("Close"));
    close->setAutoDefault(false);
    for (auto *b : {m_apply, take, import}) { b->setAutoDefault(false); bottom->addWidget(b); }
    bottom->addStretch(1);
    bottom->addWidget(close);
    root->addLayout(bottom);
    take->setEnabled(m_project);

    connect(m_search, &QLineEdit::textChanged, this, [this] { rebuildTree(current()); });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this] {
        if (m_loading) return;
        saveNow();
        showCurrent();
    });
    connect(m_customerNotes, &QPlainTextEdit::textChanged, this, [this] {
        auto *c = m_store.customer(current().customer);
        if (m_loading || !c) return;
        c->notes = m_customerNotes->toPlainText();
        m_dirty = true;
    });
    connect(m_vehicleNotes, &QPlainTextEdit::textChanged, this, [this] {
        auto *v = m_store.vehicle(current());
        if (m_loading || !v) return;
        v->notes = m_vehicleNotes->toPlainText();
        m_dirty = true;
    });
    connect(m_year, &QSpinBox::valueChanged, this, [this](int year) {
        auto *v = m_store.vehicle(current());
        if (m_loading || !v) return;
        v->year = year;
        m_dirty = true;
        refreshTitles();
    });
    connect(newCustomer, &QPushButton::clicked, this, [this] {
        const QString id = m_store.addCustomer({}).id;
        m_dirty = true;
        m_search->clear();
        rebuildTree({id, {}});
        m_customerEdits.first().edit->setFocus();
    });
    connect(m_newVehicle, &QPushButton::clicked, this, [this] {
        const auto ref = current();
        auto *c = m_store.customer(ref.customer);
        if (!c) return;
        const QString id = m_store.addVehicle(*c).id;
        m_dirty = true;
        rebuildTree({ref.customer, id});
        m_vehicleEdits.first().edit->setFocus();
    });
    connect(m_delete, &QPushButton::clicked, this, [this] { removeCurrent(); });
    connect(m_apply, &QPushButton::clicked, this, [this] { applyToProject(); });
    connect(take, &QPushButton::clicked, this, [this] {
        const auto ref = m_store.takeFrom(infoOf(*m_project));
        m_dirty = true;
        m_search->clear();
        rebuildTree(ref);
    });
    connect(import, &QPushButton::clicked, this, [this] {
        int added = 0;
        const auto before = m_store.customers().size();
        for (const ProjectEntry &e : ProjectRegistry::instance().entries()) {
            if (e.clientName.trimmed().isEmpty()) continue;
            CustomerStore::ProjectInfo info;
            info.path = e.path;
            info.name = e.clientName;
            info.brand = e.brand;
            info.model = e.model;
            info.ecu = e.ecuType;
            m_store.takeFrom(info);
            ++added;
        }
        if (added) m_dirty = true;
        rebuildTree(current());
        QMessageBox::information(this, windowTitle(),
            tr("%1 projects name a customer; %2 new customers were added.")
                .arg(added).arg(m_store.customers().size() - before));
    });
    connect(m_projects, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const QString path = item->toolTip();
        if (!QFileInfo::exists(path)) {
            QMessageBox::warning(this, windowTitle(), tr("The file no longer exists:\n%1").arg(path));
            return;
        }
        accept();
        emit openProjectRequested(path);
    });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    rebuildTree({});
}

QLineEdit *CustomersDlg::customerField(QFormLayout *form, const QString &label,
                                       QString CustomerStore::Customer::*field)
{
    auto *edit = new QLineEdit();
    form->addRow(label, edit);
    m_customerEdits.append({edit, field});
    connect(edit, &QLineEdit::textEdited, this, [this, field](const QString &text) {
        if (auto *c = m_store.customer(current().customer)) {
            c->*field = text;
            m_dirty = true;
            refreshTitles();
        }
    });
    return edit;
}

QLineEdit *CustomersDlg::vehicleField(QFormLayout *form, const QString &label,
                                      QString CustomerStore::Vehicle::*field)
{
    auto *edit = new QLineEdit();
    form->addRow(label, edit);
    m_vehicleEdits.append({edit, field});
    connect(edit, &QLineEdit::textEdited, this, [this, field](const QString &text) {
        if (auto *v = m_store.vehicle(current())) {
            v->*field = text;
            m_dirty = true;
            refreshTitles();
        }
    });
    return edit;
}

CustomerStore::Ref CustomersDlg::current() const
{
    const auto *item = m_tree->currentItem();
    if (!item) return {};
    return {item->data(0, CustomerId).toString(), item->data(0, VehicleId).toString()};
}

void CustomersDlg::rebuildTree(const CustomerStore::Ref &select)
{
    saveNow();
    m_loading = true;
    m_tree->clear();
    QVector<const CustomerStore::Customer *> list;
    for (const auto &c : m_store.customers())
        if (CustomerStore::matches(c, m_search->text())) list.append(&c);
    std::stable_sort(list.begin(), list.end(), [](const auto *a, const auto *b) {
        return a->name.localeAwareCompare(b->name) < 0;
    });
    QTreeWidgetItem *selected = nullptr;
    for (const auto *c : list) {
        auto *ci = new QTreeWidgetItem(m_tree, {customerTitle(*c)});
        ci->setData(0, CustomerId, c->id);
        if (c->id == select.customer) selected = ci;
        for (const auto &v : c->vehicles) {
            auto *vi = new QTreeWidgetItem(ci, {v.title()});
            vi->setData(0, CustomerId, c->id);
            vi->setData(0, VehicleId, v.id);
            if (c->id == select.customer && v.id == select.vehicle) selected = vi;
        }
        ci->setExpanded(true);
    }
    if (!selected && m_tree->topLevelItemCount()) selected = m_tree->topLevelItem(0);
    m_tree->setCurrentItem(selected);
    m_loading = false;
    showCurrent();
}

void CustomersDlg::refreshTitles()
{
    auto *item = m_tree->currentItem();
    const auto ref = current();
    if (const auto *v = m_store.vehicle(ref)) item->setText(0, v->title());
    else if (const auto *c = m_store.customer(ref.customer)) item->setText(0, customerTitle(*c));
}

void CustomersDlg::showCurrent()
{
    m_loading = true;
    const auto ref = current();
    const auto *c = m_store.customer(ref.customer);
    const auto *v = m_store.vehicle(ref);
    if (v) {
        for (const auto &e : m_vehicleEdits) e.edit->setText(v->*e.field);
        m_vehicleNotes->setPlainText(v->notes);
        m_year->setValue(v->year);
        m_projects->clear();
        for (const QString &path : v->projects) {
            const QFileInfo fi(path);
            auto *item = new QListWidgetItem(fi.exists() ? fi.completeBaseName()
                : tr("%1 (missing)").arg(fi.completeBaseName()), m_projects);
            item->setToolTip(path);
        }
    } else if (c) {
        for (const auto &e : m_customerEdits) e.edit->setText(c->*e.field);
        m_customerNotes->setPlainText(c->notes);
    }
    m_pages->setCurrentIndex(v ? PageVehicle : c ? PageCustomer : PageEmpty);
    m_newVehicle->setEnabled(c);
    m_delete->setEnabled(c);
    m_apply->setEnabled(c && m_project);
    m_loading = false;
}

bool CustomersDlg::saveNow()
{
    if (!m_dirty) return true;
    QString err;
    if (m_store.save(&err)) { m_dirty = false; return true; }
    QMessageBox::warning(this, windowTitle(), tr("The customer list could not be saved: %1").arg(err));
    return false;
}

void CustomersDlg::done(int result)
{
    // Closing must stay possible even when the disk refuses to save.
    if (!saveNow() && QMessageBox::question(this, windowTitle(),
            tr("Close anyway? The changes are kept only until the program ends."))
            != QMessageBox::Yes)
        return;
    QDialog::done(result);
}

void CustomersDlg::removeCurrent()
{
    const auto ref = current();
    const auto *c = m_store.customer(ref.customer);
    if (!c) return;
    const auto *v = m_store.vehicle(ref);
    const QString what = v ? tr("Delete the vehicle %1?").arg(v->title())
                           : tr("Delete the customer %1 and %2 vehicles?")
                                 .arg(customerTitle(*c)).arg(c->vehicles.size());
    if (QMessageBox::question(this, windowTitle(),
            what + QLatin1Char('\n') + tr("This cannot be undone. Project files are not touched."),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    m_store.remove(ref);
    m_dirty = true;
    rebuildTree({ref.customer, {}});
}

CustomerStore::ProjectInfo CustomersDlg::infoOf(const Project &p)
{
    CustomerStore::ProjectInfo i;
    i.path = p.filePath;
    i.number = p.clientNr;
    i.name = p.clientName;
    i.plate = p.clientLicence;
    i.vin = p.vin;
    i.brand = p.brand;
    i.model = p.model;
    i.ecu = p.ecuType;
    i.engine = p.engineCode;
    i.year = p.year;
    return i;
}

void CustomersDlg::applyToProject()
{
    const auto ref = current();
    const auto *c = m_store.customer(ref.customer);
    if (!c || !m_project) return;
    const auto *v = m_store.vehicle(ref);
    if (!v && c->vehicles.size() == 1) v = &c->vehicles.first();
    if (!v && c->vehicles.size() > 1) {
        QMessageBox::information(this, windowTitle(), tr("Select the vehicle in the list first."));
        return;
    }

    Project &p = *m_project;
    struct Change { QString *field; QString value; };
    QVector<Change> changes{{&p.clientName, c->name}, {&p.clientNr, c->number}};
    if (v) changes += {{&p.clientLicence, v->plate}, {&p.vin, v->vin}, {&p.brand, v->brand},
                       {&p.model, v->model}, {&p.engineCode, v->engine}, {&p.ecuType, v->ecu}};
    QStringList replaced;
    for (const Change &ch : changes)
        if (!ch.value.isEmpty() && !ch.field->isEmpty() && *ch.field != ch.value)
            replaced << *ch.field + QStringLiteral("  →  ") + ch.value;
    if (!replaced.isEmpty() && QMessageBox::question(this, windowTitle(),
            tr("The project already contains other data. Replace it?") + QStringLiteral("\n\n")
                + replaced.join(QLatin1Char('\n'))) != QMessageBox::Yes)
        return;
    for (const Change &ch : changes)
        if (!ch.value.isEmpty()) *ch.field = ch.value;      // never blank out project data
    if (v && v->year) p.year = v->year;
    p.modified = true;
    if (v && !p.filePath.isEmpty()) {
        const auto info = infoOf(p);
        if (m_store.linkProject(info)) m_dirty = true;
    }
    emit p.dataChanged();
    showCurrent();
    QMessageBox::information(this, windowTitle(),
        tr("Customer and vehicle were entered in the project %1.").arg(p.displayName()));
}
