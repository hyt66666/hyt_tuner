/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "DefLibraryDlg.h"
#include "DefProject.h"
#include "io/ols/OlsImporter.h"
#include "io/ols/OlsProjectBuilder.h"
#include "project.h"
#include "projectregistry.h"

#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <exception>

namespace {
enum Column { ColName, ColEcu, ColSoftware, ColMaps, ColRom, ColChanged, ColFile, ColCount };

// Sorts by the value behind the text.
struct ValueItem : QTableWidgetItem {
    ValueItem(const QString &text, double value) : QTableWidgetItem(text), m_value(value)
    {
        setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    bool operator<(const QTableWidgetItem &o) const override
    {
        const auto *v = dynamic_cast<const ValueItem *>(&o);
        return v ? m_value < v->m_value : QTableWidgetItem::operator<(o);
    }
    double m_value;
};
} // namespace

DefLibraryDlg::DefLibraryDlg(DefLibrary &library, Project *project, QWidget *parent)
    : QDialog(parent), m_library(library), m_project(project)
{
    setWindowTitle(tr("Definition library"));
    resize(980, 560);
    auto *root = new QVBoxLayout(this);

    auto *intro = new QLabel(tr("Map definitions collected from your projects. A ROM without a definition "
                                "file is compared with them, and maps that are found again get their name, "
                                "unit and scaling. The library stays on this computer and holds only the "
                                "bytes of the maps, not the ROMs."));
    intro->setWordWrap(true);
    root->addWidget(intro);

    m_table = new QTableWidget(0, ColCount);
    m_table->setHorizontalHeaderLabels({tr("Name"), tr("ECU"), tr("Software"), tr("Maps"), tr("ROM size"),
                                        tr("Changed"), tr("File")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);
    const int widths[ColCount] = {220, 130, 120, 70, 100, 160, 100};
    for (int c = 0; c < ColCount; ++c) m_table->setColumnWidth(c, widths[c]);
    root->addWidget(m_table, 1);
    m_summary = new QLabel();
    root->addWidget(m_summary);

    auto *learn = new QCheckBox(tr("Add the maps of every project I open or save"));
    learn->setChecked(deflib::learnsAutomatically());
    connect(learn, &QCheckBox::toggled, this, [](bool on) { deflib::setLearnsAutomatically(on); });
    auto *match = new QCheckBox(tr("Compare every new ROM with the library"));
    match->setChecked(deflib::matchesAutomatically());
    connect(match, &QCheckBox::toggled, this, [](bool on) { deflib::setMatchesAutomatically(on); });
    root->addWidget(learn);
    root->addWidget(match);

    auto *bottom = new QHBoxLayout();
    auto *current = new QPushButton(tr("Add current project"));
    current->setEnabled(m_project && !m_project->maps.isEmpty());
    auto *files = new QPushButton(tr("Add files…"));
    files->setToolTip(tr("romHEX14 projects or WinOLS files"));
    auto *saved = new QPushButton(tr("Add all saved projects"));
    saved->setToolTip(tr("Reads every project listed in the project manager"));
    m_remove = new QPushButton(tr("Remove"));
    m_compareButton = new QPushButton(tr("Compare with current project"));
    m_compareButton->setToolTip(tr("Looks for known maps in the open project"));
    auto *close = new QPushButton(tr("Close"));
    close->setAutoDefault(false);
    for (auto *b : {current, files, saved, m_remove}) { b->setAutoDefault(false); bottom->addWidget(b); }
    bottom->addStretch(1);
    m_compareButton->setAutoDefault(false);
    bottom->addWidget(m_compareButton);
    bottom->addWidget(close);
    root->addLayout(bottom);

    connect(current, &QPushButton::clicked, this, &DefLibraryDlg::addProject);
    connect(files, &QPushButton::clicked, this, &DefLibraryDlg::addFiles);
    connect(saved, &QPushButton::clicked, this, &DefLibraryDlg::addSavedProjects);
    connect(m_remove, &QPushButton::clicked, this, &DefLibraryDlg::removeSelected);
    connect(m_compareButton, &QPushButton::clicked, this, [this] { m_compare = true; accept(); });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_table, &QTableWidget::itemSelectionChanged, this,
            [this] { m_remove->setEnabled(!selectedIds().isEmpty()); });
    refresh();
}

void DefLibraryDlg::refresh()
{
    int damaged = 0;
    const QVector<DefLibrary::Entry> list = m_library.entries(&damaged);
    m_table->setSortingEnabled(false);
    m_table->setRowCount(int(list.size()));
    qint64 maps = 0;
    const QLocale loc;
    for (int i = 0; i < list.size(); ++i) {
        const DefLibrary::Entry &e = list[i];
        maps += e.maps;
        auto *name = new QTableWidgetItem(e.label.isEmpty() ? tr("(no name)") : e.label);
        name->setData(Qt::UserRole, e.id);
        m_table->setItem(i, ColName, name);
        m_table->setItem(i, ColEcu, new QTableWidgetItem((e.producer + QLatin1Char(' ') + e.ecu).trimmed()));
        m_table->setItem(i, ColSoftware, new QTableWidgetItem(e.software));
        m_table->setItem(i, ColMaps, new ValueItem(QString::number(e.maps), e.maps));
        m_table->setItem(i, ColRom, new ValueItem(loc.formattedDataSize(e.romSize), double(e.romSize)));
        m_table->setItem(i, ColChanged, new ValueItem(e.changed.toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                                                      double(e.changed.toMSecsSinceEpoch())));
        auto *file = new QTableWidgetItem(QFileInfo(e.path).fileName());
        file->setToolTip(e.path);
        m_table->setItem(i, ColFile, file);
    }
    m_table->setSortingEnabled(true);
    QString text = tr("%1 ROMs with %2 maps").arg(list.size()).arg(maps);
    if (damaged) text += QStringLiteral("  ·  ") + tr("%n damaged file(s) skipped", nullptr, damaged);
    m_summary->setText(text);
    m_remove->setEnabled(!selectedIds().isEmpty());
    m_compareButton->setEnabled(!list.isEmpty() && m_project && !m_project->currentData.isEmpty());
}

QStringList DefLibraryDlg::selectedIds() const
{
    QStringList ids;
    const auto rows = m_table->selectionModel()->selectedRows(ColName);
    for (const QModelIndex &i : rows) ids << i.data(Qt::UserRole).toString();
    return ids;
}

void DefLibraryDlg::addProject()
{
    QString error;
    switch (m_library.add(deflib::sourceOf(*m_project), &error)) {
    case DefLibrary::Added::Failed:
        QMessageBox::critical(this, windowTitle(), tr("The library cannot be written: %1").arg(error));
        break;
    case DefLibrary::Added::NothingUseful:
        QMessageBox::information(this, windowTitle(),
            tr("This project has no maps from a definition file. Maps that were only detected "
               "automatically are not added."));
        break;
    case DefLibrary::Added::Unchanged:
        QMessageBox::information(this, windowTitle(), tr("The library already has all maps of this project."));
        break;
    default:
        refresh();
    }
}

void DefLibraryDlg::addFiles()
{
    addFrom(QFileDialog::getOpenFileNames(this, tr("Add files"), {},
        tr("Projects with definitions (*.rx14proj *.ols);;All files (*)")));
}

void DefLibraryDlg::addSavedProjects()
{
    QStringList files;
    for (const ProjectEntry &e : ProjectRegistry::instance().entries())
        if (QFile::exists(e.path)) files << e.path;
    if (files.isEmpty())
        QMessageBox::information(this, windowTitle(), tr("There are no saved projects."));
    addFrom(files);
}

void DefLibraryDlg::addFrom(const QStringList &files)
{
    if (files.isEmpty()) return;
    QProgressDialog progress(tr("Reading definitions…"), tr("Cancel"), 0, int(files.size()), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(300);
    int added = 0, unchanged = 0, useless = 0;
    QStringList failed;
    for (int i = 0; i < files.size(); ++i) {
        progress.setValue(i);
        if (progress.wasCanceled()) break;
        const QString name = QFileInfo(files[i]).fileName();
        progress.setLabelText(name);
        QObject owner;                       // deletes what is loaded here
        QVector<Project *> projects;
        QString error;
        if (files[i].endsWith(QLatin1String(".ols"), Qt::CaseInsensitive)) {
            QFile f(files[i]);
            try {
                if (!f.open(QIODevice::ReadOnly)) error = f.errorString();
                else {
                    const ols::OlsImportResult r = ols::OlsImporter::importFromBytes(f.readAll());
                    error = r.error;
                    if (error.isEmpty()) projects = ols::buildProjectsFromOlsImport(r, files[i], &owner);
                }
            } catch (const std::exception &e) {
                error = QString::fromLocal8Bit(e.what());
            }
        } else if (Project *p = Project::open(files[i], &owner)) {
            projects << p;
        }
        if (projects.isEmpty()) {
            failed << (error.isEmpty() ? name : name + QStringLiteral(": ") + error);
            continue;
        }
        bool any = false, known = false;
        for (Project *p : std::as_const(projects)) {
            DefLibrary::Source source = deflib::sourceOf(*p);
            if (source.path.isEmpty()) source.path = files[i];
            switch (m_library.add(source, &error)) {
            case DefLibrary::Added::New:
            case DefLibrary::Added::Updated:   any = true; break;
            case DefLibrary::Added::Unchanged: known = true; break;
            case DefLibrary::Added::Failed:    failed << name + QStringLiteral(": ") + error; break;
            default: break;
            }
        }
        ++(any ? added : known ? unchanged : useless);
    }
    progress.setValue(int(files.size()));
    refresh();
    QString text = tr("%1 file(s) added, %2 already known, %3 without definitions.")
                       .arg(added).arg(unchanged).arg(useless);
    if (!failed.isEmpty())
        text += QStringLiteral("\n\n") + tr("Could not be read:") + QLatin1Char('\n')
              + failed.first(qMin<qsizetype>(10, failed.size())).join(QLatin1Char('\n'));
    QMessageBox::information(this, windowTitle(), text);
}

void DefLibraryDlg::removeSelected()
{
    const QStringList ids = selectedIds();
    if (ids.isEmpty()
        || QMessageBox::question(this, windowTitle(),
               tr("Remove %n ROM(s) from the library? The projects themselves are not touched.",
                  nullptr, int(ids.size()))) != QMessageBox::Yes)
        return;
    for (const QString &id : ids) m_library.remove(id);
    refresh();
}
