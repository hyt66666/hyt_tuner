/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "appconfig.h"
#include "uiwidgets.h"
#include "configdialog.h"
#include "icons.h"
#include "appconstants.h"
#include "uiscale.h"
#include <QDesktopServices>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QColorDialog>
#include <QFrame>
#include <QFormLayout>
#include <QSettings>
#include <QCloseEvent>
#include <QPainter>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputDialog>
#include <QMessageBox>
#include <QRadioButton>
#include <QScreen>
#include <QSlider>
#include <QStandardPaths>
#include <cmath>

static QString themeIdFor(AppConfig::Appearance a)
{
    if (a == AppConfig::Appearance::Custom) return QStringLiteral("custom");
    const bool dark = a == AppConfig::Appearance::Dark
                      || (a == AppConfig::Appearance::System && AppConfig::systemIsDark());
    return dark ? QStringLiteral("graphite-dark") : QStringLiteral("graphite-light");
}

static void applySwatchStyle(QPushButton *btn, const QColor &col)
{
    btn->setStyleSheet(QString(
        "QPushButton { background:%1; border:1px solid rgba(128,128,136,0.6); border-radius:6px; min-height:0; padding:0; }"
        "QPushButton:hover { border-color:" + Theme::tone(Theme::Tone::Accent).name() + "; }").arg(col.name(QColor::HexRgb)));
}

static QPushButton *makeSwatchBtn(const QColor &col)
{
    auto *btn = new QPushButton;
    btn->setFixedSize(52, 24);
    btn->setCursor(Qt::PointingHandCursor);
    applySwatchStyle(btn, col);
    return btn;
}

// ── ConfigDialog ────────────────────────────────────────────────────────────

ConfigDialog::ConfigDialog(QWidget *parent)
    : QDialog(parent)
    , m_working(AppConfig::instance().colors)
    , m_original(AppConfig::instance().colors)
    , m_origStyle(AppConfig::instance().waveStyle)
    , m_origLongNames(AppConfig::instance().showLongMapNames)
{
    m_appearance = m_origAppearance = AppConfig::instance().appearance;

    setWindowTitle(tr("Configuration"));
    // Never demand more than the screen can show — at high UI scales a fixed
    // 660x560 minimum can push the button row off-screen and lock the user
    // out of Apply entirely.
    {
        QScreen *scr = parent ? parent->screen()
                              : QGuiApplication::primaryScreen();
        const QSize avail = scr ? scr->availableGeometry().size()
                                : QSize(780, 640);
        const QSize fit(qMin(780, avail.width() - 20),
                        qMin(640, avail.height() - 40));
        setMinimumSize(fit);
        resize(fit);
    }
    setModal(true);

    // The application style covers the whole dialog; only the page headings
    // are set apart.
    m_nav = new QListWidget(this);
    m_nav->setObjectName(QStringLiteral("settingsNav"));
    m_nav->setIconSize(QSize(18, 18));
    m_nav->setFixedWidth(168);
    m_nav->addItem(new QListWidgetItem(Icons::get(QStringLiteral("monitor")), tr("Display")));
    m_nav->addItem(new QListWidgetItem(Icons::get(QStringLiteral("palette")), tr("Colors")));
    m_nav->addItem(new QListWidgetItem(Icons::get(QStringLiteral("sparkles")), tr("AI")));
    m_nav->setCurrentRow(0);

    m_stack = new QStackedWidget(this);
    buildDisplayPage();
    buildColorsPage();
    buildAIPage();

    auto *btnReset  = new QPushButton(tr("Reset Defaults"));
    m_btnCancel      = new QPushButton(tr("Close"));
    m_btnApply       = new QPushButton(tr("Apply"));
    m_btnApply->setEnabled(false);
    m_btnApply->setObjectName(QStringLiteral("primary"));
    m_btnApply->setDefault(true);

    m_applyStatusLbl = new QLabel;
    m_applyStatusLbl->setStyleSheet(Theme::css("font-size:9pt;"));

    connect(btnReset, &QPushButton::clicked, this, [this]() {
        setAppearance(AppConfig::Appearance::System);
        m_working = AppConfig::colorsFor(m_appearance);
        reloadThemeCombo(themeIdFor(m_appearance));
        if (m_textSizeCombo) m_textSizeCombo->setCurrentIndex(m_textSizeCombo->findData(1.0));
        const WaveStyle defStyle;
        if (m_waveShapeCombo) {
            QSignalBlocker b1(m_waveShapeCombo), b2(m_waveWidthSpin),
                           b3(m_waveDotSpin),    b4(m_waveFillCheck);
            m_waveShapeCombo->setCurrentIndex(static_cast<int>(defStyle.shape));
            m_waveWidthSpin->setValue(defStyle.lineWidth);
            m_waveDotSpin->setValue(defStyle.dotSize);
            m_waveFillCheck->setChecked(defStyle.fillUnderCurve);
        }
        refreshSwatches();
        previewNow();
        markDirty();
    });
    connect(m_btnCancel, &QPushButton::clicked, this, &ConfigDialog::reject);
    connect(m_btnApply,  &QPushButton::clicked, this, [this]() {
        previewNow();                       // AppConfig now holds the working state
        AppConfig::instance().save();
        saveAISettings();
        saveScaleSettings();
        // The applied state becomes the new revert baseline for Cancel
        m_original      = m_working;
        m_origAppearance = m_appearance;
        m_origStyle     = AppConfig::instance().waveStyle;
        m_origLongNames = AppConfig::instance().showLongMapNames;

        emit settingsApplied();
        setDirty(false);

        if (m_applyStatusLbl) {
            m_applyStatusLbl->setText(Theme::css(tr("<span style='color:#3fb950; font-weight:bold;'>\xe2\x9c\x93 Settings applied</span>")));
            QTimer::singleShot(2500, m_applyStatusLbl, &QLabel::clear);
        }
    });

    auto *btnRow = new QHBoxLayout;
    btnRow->setContentsMargins(16, 12, 16, 12);
    btnRow->addWidget(btnReset);
    btnRow->addStretch();
    btnRow->addWidget(m_applyStatusLbl);
    btnRow->addSpacing(8);
    btnRow->addWidget(m_btnCancel);
    btnRow->addSpacing(8);
    btnRow->addWidget(m_btnApply);

    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet(Theme::css("color:" + AppConfig::instance().colors.uiBorder.name() + ";"));

    auto *split = new QHBoxLayout;
    split->setContentsMargins(0,0,0,0);
    split->setSpacing(0);
    split->addWidget(m_nav);
    split->addWidget(m_stack, 1);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0,0,0,0);
    root->setSpacing(0);
    root->addLayout(split, 1);
    root->addWidget(sep);
    root->addLayout(btnRow);

    connect(m_nav, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);

    restoreGeometry(rx14::appSettings()
                    .value("dialogGeometry/ConfigDialog").toByteArray());

    // A geometry saved under a different UI scale can be bigger than this
    // screen — clamp so the button row stays reachable.
    if (QScreen *scr = parent ? parent->screen()
                              : QGuiApplication::primaryScreen()) {
        const QRect a = scr->availableGeometry();
        if (width() > a.width() || height() > a.height())
            resize(qMin(width(), a.width()), qMin(height(), a.height()));
        if (!a.contains(frameGeometry()))
            move(qBound(a.left(), x(), qMax(a.left(), a.right() - width())),
                 qBound(a.top(),  y(), qMax(a.top(), a.bottom() - height())));
    }
}

void ConfigDialog::closeEvent(QCloseEvent *event)
{
    rx14::appSettings()
        .setValue("dialogGeometry/ConfigDialog", saveGeometry());
    QDialog::closeEvent(event);
}

// ── Live preview ────────────────────────────────────────────────────────────

void ConfigDialog::previewNow()
{
    auto &cfg = AppConfig::instance();
    cfg.colors = m_working;
    cfg.appearance = m_appearance;
    if (m_waveShapeCombo) {
        cfg.waveStyle.shape =
            static_cast<WaveStyle::Shape>(m_waveShapeCombo->currentIndex());
        cfg.waveStyle.lineWidth      = m_waveWidthSpin->value();
        cfg.waveStyle.dotSize        = m_waveDotSpin->value();
        cfg.waveStyle.fillUnderCurve = m_waveFillCheck->isChecked();
    }
    if (m_showLongNamesCheck)
        cfg.showLongMapNames = m_showLongNamesCheck->isChecked();
    emit cfg.colorsChanged();
    emit cfg.displaySettingsChanged();
}

void ConfigDialog::revertPreview()
{
    auto &cfg = AppConfig::instance();
    cfg.colors           = m_original;
    cfg.appearance       = m_origAppearance;
    cfg.waveStyle        = m_origStyle;
    cfg.showLongMapNames = m_origLongNames;
    emit cfg.colorsChanged();
    emit cfg.displaySettingsChanged();
}

void ConfigDialog::refreshSwatches()
{
    for (const auto &sw : m_swatches)
        applySwatchStyle(sw.first, *sw.second);
}

void ConfigDialog::reject()
{
    revertPreview();
    QDialog::reject();
}

QWidget *ConfigDialog::makeColorRow(const QString &label, QColor &colorRef)
{
    auto *row = new QWidget;
    auto *lay = new QHBoxLayout(row);
    lay->setContentsMargins(4, 2, 4, 2);
    lay->setSpacing(10);

    auto *lbl = new QLabel(label);
    lbl->setMinimumWidth(170);

    auto *btn = makeSwatchBtn(colorRef);
    m_swatches.append({btn, &colorRef});
    connect(btn, &QPushButton::clicked, this, [this, btn, &colorRef]() {
        const QColor before = colorRef;
        const AppConfig::Appearance was = m_appearance;
        QColorDialog dlg(before, this);
        dlg.setWindowTitle(tr("Choose Color"));
        dlg.setOption(QColorDialog::ShowAlphaChannel);
        // Preview every color the user hovers/drags in the picker
        connect(&dlg, &QColorDialog::currentColorChanged, this,
                [this, btn, &colorRef](const QColor &c) {
            if (!c.isValid()) return;
            colorRef = c;
            applySwatchStyle(btn, c);
            m_appearance = AppConfig::Appearance::Custom;   // for the preview only
            previewNow();
        });
        const bool accepted = dlg.exec() == QDialog::Accepted
                              && dlg.selectedColor().isValid();
        colorRef = accepted ? dlg.selectedColor() : before;
        applySwatchStyle(btn, colorRef);
        setAppearance(accepted ? AppConfig::Appearance::Custom : was);
        if (accepted) {
            reloadThemeCombo(QStringLiteral("custom"));
            markDirty();
        }
        previewNow();
    });

    lay->addWidget(btn);
    lay->addWidget(lbl);
    lay->addStretch();
    return row;
}

static QWidget *makeSectionNote(const QString &text)
{
    auto *lbl = new QLabel(text);
    lbl->setStyleSheet(Theme::css("color:#6e7681; font-size:9pt; padding:0 4px;"));
    lbl->setWordWrap(true);
    return lbl;
}

// ── AI support-tier helpers ───────────────────────────────────────────────────
// tier 0 = green/best  1 = amber/good  2 = red/limited
static const QColor kTierColors[] = {
    QColor(0x3f, 0xb9, 0x50),   // green
    QColor(0xd2, 0x99, 0x22),   // amber
    QColor(0xf8, 0x51, 0x49),   // red
};

static QIcon tierIcon(int tier)
{
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(kTierColors[qBound(0, tier, 2)]);
    p.setPen(Qt::NoPen);
    p.drawEllipse(1, 1, 10, 10);
    return QIcon(pm);
}

static QWidget *makeLegendRow(int tier, const QString &text)
{
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(kTierColors[qBound(0, tier, 2)]);
    p.setPen(Qt::NoPen);
    p.drawEllipse(1, 1, 10, 10);

    auto *row  = new QWidget;
    auto *hbox = new QHBoxLayout(row);
    hbox->setContentsMargins(0, 2, 0, 2);
    hbox->setSpacing(8);

    auto *dot = new QLabel;
    dot->setPixmap(pm);
    dot->setFixedSize(14, 14);
    dot->setAlignment(Qt::AlignCenter);

    auto *lbl = new QLabel(text);
    lbl->setStyleSheet(Theme::css("color:" + AppConfig::instance().colors.uiTextDim.name() + "; font-size:9pt;"));

    hbox->addWidget(dot);
    hbox->addWidget(lbl);
    hbox->addStretch();
    return row;
}

void ConfigDialog::buildColorsPage()
{
    auto *content = new QWidget;
    auto *vbox = new QVBoxLayout(content);
    vbox->setContentsMargins(14, 14, 14, 14);
    vbox->setSpacing(10);

    // ── Theme Presets ─────────────────────────────────────────────────────────
    {
        auto *themeRow = new QHBoxLayout();
        themeRow->setSpacing(10);
        auto *themeLabel = new QLabel(tr("Theme Preset:"));
        m_themeCombo = new QComboBox();
        m_themeCombo->setMinimumWidth(200);
        reloadThemeCombo(themeIdFor(m_appearance));

        connect(m_themeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this](int) {
            const QString data = m_themeCombo->currentData().toString();
            if (data.isEmpty() || data == QLatin1String("custom")) {
                updateThemeButtons();
                return;
            }
            if (data.startsWith(QLatin1String("user:"))) {
                AppColors c;
                WaveStyle ws;
                if (AppConfig::importTheme(data.mid(5), c, ws)) {
                    setAppearance(AppConfig::Appearance::Custom);
                    setWorkingTheme(c, &ws);
                }
            } else {
                for (const auto &t : ColorThemes::all()) {
                    if (data == QLatin1String(t.id)) {
                        if (data == QLatin1String("graphite-light"))
                            setAppearance(AppConfig::Appearance::Light);
                        else if (data == QLatin1String("graphite-dark"))
                            setAppearance(AppConfig::Appearance::Dark);
                        else
                            setAppearance(AppConfig::Appearance::Custom);
                        setWorkingTheme(t.colors, nullptr);
                        break;
                    }
                }
            }
            updateThemeButtons();
        });

        themeRow->addWidget(themeLabel);
        themeRow->addWidget(m_themeCombo, 1);

        // ── Theme library management + skin file exchange ───────────────
        auto *mgmtRow = new QHBoxLayout();
        mgmtRow->setSpacing(8);
        auto *btnSaveAs = new QPushButton(tr("Save As…"));
        btnSaveAs->setToolTip(tr("Save the current colors as a new theme"));
        m_btnThemeRename = new QPushButton(tr("Rename…"));
        m_btnThemeRename->setToolTip(
            tr("Rename the selected theme (your themes only)"));
        m_btnThemeDelete = new QPushButton(tr("Delete"));
        m_btnThemeDelete->setToolTip(
            tr("Delete the selected theme (built-in themes cannot be "
               "deleted)"));
        auto *btnExport = new QPushButton(tr("Export…"));
        btnExport->setToolTip(tr("Save the current colors and 2D style as a "
                                 "theme file (.rx14theme)"));
        auto *btnImport = new QPushButton(tr("Import…"));
        btnImport->setToolTip(tr("Load a theme file (.rx14theme) — it is "
                                 "added to your themes and previewed live"));
        mgmtRow->addWidget(btnSaveAs);
        mgmtRow->addWidget(m_btnThemeRename);
        mgmtRow->addWidget(m_btnThemeDelete);
        mgmtRow->addStretch();
        mgmtRow->addWidget(btnExport);
        mgmtRow->addWidget(btnImport);

        connect(btnSaveAs, &QPushButton::clicked,
                this, &ConfigDialog::themeSaveAs);
        connect(m_btnThemeRename, &QPushButton::clicked,
                this, &ConfigDialog::themeRename);
        connect(m_btnThemeDelete, &QPushButton::clicked,
                this, &ConfigDialog::themeDelete);
        connect(btnExport, &QPushButton::clicked,
                this, &ConfigDialog::themeExport);
        connect(btnImport, &QPushButton::clicked,
                this, &ConfigDialog::themeImport);

        vbox->addLayout(themeRow);
        vbox->addLayout(mgmtRow);
        vbox->addSpacing(6);
        updateThemeButtons();
    }

    // ── Map Highlight Bands ──────────────────────────────────────────────────
    auto *grpBands = new QGroupBox(tr("Map Highlight Bands"));
    auto *bandsLay = new QVBoxLayout(grpBands);
    bandsLay->setContentsMargins(8, 4, 8, 8);
    bandsLay->setSpacing(2);
    bandsLay->addWidget(makeSectionNote(
        tr("Applied to map regions in the hex editor (cell tint + bar fill), "
           "2D waveform bands, and map overlay table.")));
    bandsLay->addSpacing(4);

    bandsLay->addWidget(makeColorRow(tr("Band 1 — Reds (maps 1, 6, 11...)"),    m_working.mapBand[0]));
    bandsLay->addWidget(makeColorRow(tr("Band 2 — Blues (maps 2, 7, 12...)"),   m_working.mapBand[1]));
    bandsLay->addWidget(makeColorRow(tr("Band 3 — Greens (maps 3, 8, 13...)"),  m_working.mapBand[2]));
    bandsLay->addWidget(makeColorRow(tr("Band 4 — Ambers (maps 4, 9, 14...)"),  m_working.mapBand[3]));
    bandsLay->addWidget(makeColorRow(tr("Band 5 — Purples (maps 5, 10, 15...)"),m_working.mapBand[4]));
    vbox->addWidget(grpBands);

    // ── Waveform Curve Colors ────────────────────────────────────────────────
    auto *grpWave = new QGroupBox(tr("2D View — Curve Colors"));
    auto *waveGrid = new QGridLayout(grpWave);
    waveGrid->setContentsMargins(8, 4, 8, 8);
    waveGrid->setHorizontalSpacing(8);
    waveGrid->setVerticalSpacing(2);

    waveGrid->addWidget(makeColorRow(tr("Curve 1 — Row 0 (front)"), m_working.waveRow[0]), 0, 0);
    waveGrid->addWidget(makeColorRow(tr("Curve 2 — Row 1"),        m_working.waveRow[1]), 0, 1);
    waveGrid->addWidget(makeColorRow(tr("Curve 3 — Row 2"),        m_working.waveRow[2]), 1, 0);
    waveGrid->addWidget(makeColorRow(tr("Curve 4 — Row 3"),        m_working.waveRow[3]), 1, 1);
    waveGrid->addWidget(makeColorRow(tr("Curve 5 — Row 4"),        m_working.waveRow[4]), 2, 0);
    waveGrid->addWidget(makeColorRow(tr("Curve 6 — Row 5"),        m_working.waveRow[5]), 2, 1);
    waveGrid->addWidget(makeColorRow(tr("Curve 7 — Row 6"),        m_working.waveRow[6]), 3, 0);
    waveGrid->addWidget(makeColorRow(tr("Curve 8 — Row 7 (back)"), m_working.waveRow[7]), 3, 1);
    vbox->addWidget(grpWave);

    // ── Hex Editor ──────────────────────────────────────────────────────────
    auto *grpHex = new QGroupBox(tr("Hex Editor"));
    auto *hexLay = new QVBoxLayout(grpHex);
    hexLay->setContentsMargins(8, 4, 8, 8);
    hexLay->setSpacing(2);
    hexLay->addWidget(makeColorRow(tr("Cell area background"),      m_working.hexBg));
    hexLay->addWidget(makeColorRow(tr("Normal byte text"),          m_working.hexText));
    hexLay->addWidget(makeColorRow(tr("Modified byte text / bar"),  m_working.hexModified));
    hexLay->addWidget(makeColorRow(tr("Selected cell fill"),        m_working.hexSelected));
    hexLay->addWidget(makeColorRow(tr("Offset column + sidebar"),   m_working.hexOffset));
    hexLay->addWidget(makeColorRow(tr("Column header background"),  m_working.hexHeaderBg));
    hexLay->addWidget(makeColorRow(tr("Column header text"),        m_working.hexHeaderText));
    hexLay->addWidget(makeColorRow(tr("Bar view — default bar"),    m_working.hexBarDefault));
    vbox->addWidget(grpHex);

    // ── Map Overlay ────────────────────────────────────────────────────────
    auto *grpMap = new QGroupBox(tr("Map Overlay"));
    auto *mapLay = new QVBoxLayout(grpMap);
    mapLay->setContentsMargins(8, 4, 8, 8);
    mapLay->setSpacing(2);
    mapLay->addWidget(makeColorRow(tr("Cell background (heat off)"),     m_working.mapCellBg));
    mapLay->addWidget(makeColorRow(tr("Cell text (heat off)"),           m_working.mapCellText));
    mapLay->addWidget(makeColorRow(tr("Modified cell text (heat off)"),  m_working.mapCellModified));
    mapLay->addWidget(makeColorRow(tr("Grid lines (heat off)"),          m_working.mapGridLine));
    mapLay->addWidget(makeColorRow(tr("X axis header background"),       m_working.mapAxisXBg));
    mapLay->addWidget(makeColorRow(tr("X axis header text"),             m_working.mapAxisXText));
    mapLay->addWidget(makeColorRow(tr("Y axis header background"),       m_working.mapAxisYBg));
    mapLay->addWidget(makeColorRow(tr("Y axis header text"),             m_working.mapAxisYText));
    vbox->addWidget(grpMap);

    // ── 2D Waveform View ────────────────────────────────────────────────────
    auto *grpWv = new QGroupBox(tr("2D Waveform View"));
    auto *wvLay = new QVBoxLayout(grpWv);
    wvLay->setContentsMargins(8, 4, 8, 8);
    wvLay->setSpacing(2);
    wvLay->addWidget(makeColorRow(tr("Plot background"),           m_working.waveBg));
    wvLay->addWidget(makeColorRow(tr("Major grid lines"),          m_working.waveGridMajor));
    wvLay->addWidget(makeColorRow(tr("Minor grid lines"),          m_working.waveGridMinor));
    wvLay->addWidget(makeColorRow(tr("ROM waveform line"),         m_working.waveLine));
    wvLay->addWidget(makeColorRow(tr("Overview / minimap strip"),  m_working.waveOverviewBg));

    // ── Draw style (shape / thickness / points / fill) ───────────────────
    const AppConfig &cfg = AppConfig::instance();

    auto makeCtlRow = [](const QString &label, QWidget *ctl) -> QWidget * {
        auto *row = new QWidget;
        auto *lay = new QHBoxLayout(row);
        lay->setContentsMargins(4, 2, 4, 2);
        lay->setSpacing(10);
        auto *lbl = new QLabel(label);
        lbl->setMinimumWidth(170);
        lay->addWidget(lbl);
        lay->addWidget(ctl);
        lay->addStretch();
        return row;
    };

    wvLay->addSpacing(6);
    wvLay->addWidget(makeSectionNote(
        tr("Curve draw style — applies to the ROM waveform and map curves.")));
    wvLay->addSpacing(2);

    m_waveShapeCombo = new QComboBox;
    m_waveShapeCombo->setMinimumWidth(140);
    m_waveShapeCombo->addItem(tr("Line"));
    m_waveShapeCombo->addItem(tr("Line + points"));
    m_waveShapeCombo->addItem(tr("Points only"));
    m_waveShapeCombo->addItem(tr("Bars"));
    m_waveShapeCombo->addItem(tr("Filled area"));
    m_waveShapeCombo->setCurrentIndex(static_cast<int>(cfg.waveStyle.shape));
    wvLay->addWidget(makeCtlRow(tr("Curve shape"), m_waveShapeCombo));

    m_waveWidthSpin = new QDoubleSpinBox;
    m_waveWidthSpin->setRange(0.5, 6.0);
    m_waveWidthSpin->setSingleStep(0.5);
    m_waveWidthSpin->setDecimals(1);
    m_waveWidthSpin->setSuffix(tr(" px"));
    m_waveWidthSpin->setValue(cfg.waveStyle.lineWidth);
    wvLay->addWidget(makeCtlRow(tr("Line thickness"), m_waveWidthSpin));

    m_waveDotSpin = new QSpinBox;
    m_waveDotSpin->setRange(0, 8);
    m_waveDotSpin->setSuffix(tr(" px"));
    m_waveDotSpin->setSpecialValueText(tr("Auto"));
    m_waveDotSpin->setValue(cfg.waveStyle.dotSize);
    wvLay->addWidget(makeCtlRow(tr("Point size"), m_waveDotSpin));

    m_waveFillCheck = new QCheckBox(tr("Fill area under the curve"));
    m_waveFillCheck->setChecked(cfg.waveStyle.fillUnderCurve);
    wvLay->addWidget(m_waveFillCheck);

    // Live preview on every style change
    connect(m_waveShapeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { previewNow(); });
    connect(m_waveWidthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, [this](double) { previewNow(); });
    connect(m_waveDotSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int) { previewNow(); });
    connect(m_waveFillCheck, &QCheckBox::toggled,
            this, [this](bool) { previewNow(); });

    vbox->addWidget(grpWv);

    // ── General UI ──────────────────────────────────────────────────────────
    auto *grpUi = new QGroupBox(tr("General UI"));
    auto *uiLay = new QVBoxLayout(grpUi);
    uiLay->setContentsMargins(8, 4, 8, 8);
    uiLay->setSpacing(2);
    uiLay->addWidget(makeSectionNote(
        tr("Main window backgrounds, panels, borders, and text.")));
    uiLay->addSpacing(4);
    uiLay->addWidget(makeColorRow(tr("Window / MDI background"),    m_working.uiBg));
    uiLay->addWidget(makeColorRow(tr("Panel / toolbar background"), m_working.uiPanel));
    uiLay->addWidget(makeColorRow(tr("Borders and dividers"),       m_working.uiBorder));
    uiLay->addWidget(makeColorRow(tr("Primary text"),               m_working.uiText));
    uiLay->addWidget(makeColorRow(tr("Secondary / dimmed text"),    m_working.uiTextDim));
    uiLay->addWidget(makeColorRow(tr("Accent (links, selection)"),  m_working.uiAccent));
    vbox->addWidget(grpUi);

    // ── Structural UI ────────────────────────────────────────────────────────
    auto *grpStruct = new QGroupBox(tr("Bars & Layout"));
    auto *structLay = new QVBoxLayout(grpStruct);
    structLay->setContentsMargins(8, 4, 8, 8);
    structLay->setSpacing(2);
    structLay->addWidget(makeColorRow(tr("Top bar background"),       m_working.topBarBg));
    structLay->addWidget(makeColorRow(tr("Toolbar background"),       m_working.toolbarBg));
    structLay->addWidget(makeColorRow(tr("Status bar background"),    m_working.statusBarBg));
    structLay->addWidget(makeColorRow(tr("Project tree background"),  m_working.treeBg));
    structLay->addWidget(makeColorRow(tr("Tree selection highlight"), m_working.treeSelected));
    structLay->addWidget(makeColorRow(tr("Button background"),        m_working.buttonBg));
    structLay->addWidget(makeColorRow(tr("Button text"),              m_working.buttonText));
    structLay->addWidget(makeColorRow(tr("Input field background"),   m_working.inputBg));
    structLay->addWidget(makeColorRow(tr("Input field border"),       m_working.inputBorder));
    vbox->addWidget(grpStruct);

    vbox->addStretch();

    auto *scroll = new QScrollArea;
    scroll->setWidget(content);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scroll);
}

void ConfigDialog::buildDisplayPage()
{
    auto *page = new QWidget;
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(20, 16, 20, 16);
    lay->setSpacing(12);

    // ── Text size and appearance ────────────────────────────────────────
    auto *lookGroup = new QGroupBox(tr("Text and Appearance"));
    auto *lookLay = new QFormLayout(lookGroup);
    lookLay->setHorizontalSpacing(16);
    lookLay->setVerticalSpacing(10);
    lookLay->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);

    m_textSizeCombo = new QComboBox;
    m_textSizeCombo->setMinimumWidth(200);
    m_textSizeCombo->addItem(tr("Small (90%)"),        0.9);
    m_textSizeCombo->addItem(tr("Normal (100%)"),      1.0);
    m_textSizeCombo->addItem(tr("Large (115%)"),       1.15);
    m_textSizeCombo->addItem(tr("Larger (130%)"),      1.3);
    m_textSizeCombo->addItem(tr("Very large (150%)"),  1.5);
    int at = 1;
    for (int i = 0; i < m_textSizeCombo->count(); ++i)
        if (std::abs(m_textSizeCombo->itemData(i).toDouble() - UiScale::textSize())
            < std::abs(m_textSizeCombo->itemData(at).toDouble() - UiScale::textSize())) at = i;
    m_textSizeCombo->setCurrentIndex(at);
    lookLay->addRow(tr("Text size:"), m_textSizeCombo);

    m_textSample = new QLabel(tr("Sample: KFMIOP  0x1C7A2E  1450 rpm"));
    lookLay->addRow(QString(), m_textSample);
    auto showSample = [this] {
        QFont f = font();
        f.setPointSizeF(10.0 * m_textSizeCombo->currentData().toDouble() / UiScale::appliedTextSize());
        // The application style sets a size of its own, so go through one here
        m_textSample->setStyleSheet(QStringLiteral("font-size:%1pt;").arg(f.pointSizeF(), 0, 'f', 1));
    };
    showSample();
    connect(m_textSizeCombo, &QComboBox::currentIndexChanged, this, [this, showSample](int) {
        showSample();
        markDirty();
    });

    m_appearanceCombo = new QComboBox;
    m_appearanceCombo->setMinimumWidth(200);
    m_appearanceCombo->addItem(tr("Follow the system"));
    m_appearanceCombo->addItem(tr("Light"));
    m_appearanceCombo->addItem(tr("Dark"));
    m_appearanceCombo->addItem(tr("Own colors"));
    m_appearanceCombo->setCurrentIndex(int(m_appearance));
    lookLay->addRow(tr("Appearance:"), m_appearanceCombo);
    connect(m_appearanceCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_appearance = AppConfig::Appearance(i);
        if (m_appearance != AppConfig::Appearance::Custom)
            m_working = AppConfig::colorsFor(m_appearance);
        reloadThemeCombo(themeIdFor(m_appearance));
        refreshSwatches();
        previewNow();
        markDirty();
    });

    auto *lookHint = new QLabel(tr("The text size applies after a restart; Apply offers one. "
                                   "Single colors can be changed on the Colors page."));
    lookHint->setObjectName(QStringLiteral("dim"));
    lookHint->setWordWrap(true);
    lookLay->addRow(lookHint);
    lay->addWidget(lookGroup);

    auto *mapGroup = new QGroupBox(tr("Map List"));
    auto *mapLay = new QVBoxLayout(mapGroup);

    m_showLongNamesCheck = new QCheckBox(tr("Show long map names (description)"));
    m_showLongNamesCheck->setChecked(AppConfig::instance().showLongMapNames);
    connect(m_showLongNamesCheck, &QCheckBox::toggled,
            this, [this](bool) { previewNow(); });
    mapLay->addWidget(m_showLongNamesCheck);

    auto *hint = new QLabel(tr("When enabled, the map list shows the full description after the "
                               "short identifier (e.g. \"KFMIOP  Kennfeld Momentenindizierter "
                               "Motor\"). The default follows the interface language: Chinese "
                               "shows descriptions, other languages show short names."));
    hint->setObjectName(QStringLiteral("dim"));
    hint->setWordWrap(true);
    mapLay->addWidget(hint);

    lay->addWidget(mapGroup);

    // ── Interface scale ─────────────────────────────────────────────────
    auto *scaleGroup = new QGroupBox(tr("Interface Scale"));
    auto *scaleLay = new QVBoxLayout(scaleGroup);

    const double rec = UiScale::recommendedForScreen(screen());

    m_scaleAutoRadio = new QRadioButton(
        tr("Automatic — match this display (recommended: %1%)")
            .arg(qRound(rec * 100)));
    scaleLay->addWidget(m_scaleAutoRadio);

    auto *manualRow = new QHBoxLayout;
    m_scaleManualRadio = new QRadioButton(tr("Custom:"));

    m_scaleSlider = new QSlider(Qt::Horizontal);
    // Cap the selectable range at what still fits this display, so a value
    // that would push dialog buttons off-screen can't be picked at all.
    const int maxPct = qMax(100,
        int(std::floor(UiScale::fitCapForScreen(screen()) * 20.0)) * 5);
    m_scaleSlider->setRange(100, maxPct);
    m_scaleSlider->setSingleStep(5);
    m_scaleSlider->setPageStep(25);
    m_scaleSlider->setTickPosition(QSlider::TicksBelow);
    m_scaleSlider->setTickInterval(25);
    m_scaleSlider->setValue(qRound(UiScale::manualScale() * 100));

    m_scaleValueLbl = new QLabel(QStringLiteral("%1%").arg(m_scaleSlider->value()));
    m_scaleValueLbl->setMinimumWidth(52);
    m_scaleValueLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    manualRow->addWidget(m_scaleManualRadio);
    manualRow->addWidget(m_scaleSlider, 1);
    manualRow->addWidget(m_scaleValueLbl);
    scaleLay->addLayout(manualRow);

    auto *scaleHint = new QLabel(
        tr("Scaling is applied at startup — Apply offers a quick restart. "
           "Currently running at %1%. The range is capped at %2% so windows "
           "always fit this display.")
            .arg(qRound(UiScale::appliedScale() * 100))
            .arg(maxPct));
    scaleHint->setObjectName(QStringLiteral("dim"));
    scaleHint->setWordWrap(true);
    scaleLay->addWidget(scaleHint);

    const bool autoMode = (UiScale::mode() == QLatin1String("auto"));
    m_scaleAutoRadio->setChecked(autoMode);
    m_scaleManualRadio->setChecked(!autoMode);
    m_scaleSlider->setEnabled(!autoMode);

    connect(m_scaleAutoRadio, &QRadioButton::toggled, this, [this](bool on) {
        m_scaleSlider->setEnabled(!on);
        markDirty();
    });
    connect(m_scaleSlider, &QSlider::valueChanged, this, [this](int v) {
        // Snap to 5% steps so the label matches what gets saved.
        const int snapped = qRound(v / 5.0) * 5;
        if (snapped != v) { m_scaleSlider->setValue(snapped); return; }
        m_scaleValueLbl->setText(QStringLiteral("%1%").arg(snapped));
        markDirty();
    });

    lay->addWidget(scaleGroup);
    lay->addStretch();
    auto *scroll = new QScrollArea;
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack->addWidget(scroll);
}

void ConfigDialog::setAppearance(AppConfig::Appearance a)
{
    m_appearance = a;
    if (!m_appearanceCombo) return;
    QSignalBlocker block(m_appearanceCombo);
    m_appearanceCombo->setCurrentIndex(int(a));
}

void ConfigDialog::saveScaleSettings()
{
    if (!m_scaleAutoRadio)
        return;
    const bool autoMode = m_scaleAutoRadio->isChecked();
    const double manual = m_scaleSlider->value() / 100.0;

    QSettings s = rx14::appSettings();
    s.setValue(QString::fromUtf8(UiScale::kModeKey),
               autoMode ? QStringLiteral("auto") : QStringLiteral("manual"));
    s.setValue(QString::fromUtf8(UiScale::kManualKey), manual);
    const double text = m_textSizeCombo->currentData().toDouble();
    s.setValue(QString::fromUtf8(UiScale::kTextKey), text);
    // Record the dialog's screen so an immediate restart computes the auto
    // scale for the display the user is actually looking at.
    if (QScreen *scr = screen())
        s.setValue(QString::fromUtf8(UiScale::kLastScreenKey), scr->geometry());
    s.sync();

    const double target =
        autoMode ? UiScale::recommendedForScreen(screen()) : manual;
    const bool newScale = std::abs(target - UiScale::appliedScale()) > 0.01;
    const bool newText  = std::abs(text - UiScale::appliedTextSize()) > 0.01;
    if (!newScale && !newText)
        return;                                  // nothing to rescale

    const auto ret = newScale
        ? QMessageBox::question(this, tr("Restart to Rescale"),
              tr("The interface scale becomes %1% after a restart. "
                 "Restart romHEX14 now?").arg(qRound(target * 100)),
              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
        : QMessageBox::question(this, tr("Restart for the New Text Size"),
              tr("The text size becomes %1% after a restart. "
                 "Restart romHEX14 now?").arg(qRound(text * 100)),
              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (ret == QMessageBox::Yes) {
        accept();                                // close settings first
        QTimer::singleShot(0, [] { UiScale::requestRestart(); });
    }
}

// ── Theme preset / user-theme library ────────────────────────────────────────

// Built-in names (raw + translated) and ids are reserved.
static bool builtinThemeNameTaken(const QString &name)
{
    if (name.compare(QObject::tr("Custom"), Qt::CaseInsensitive) == 0)
        return true;
    for (const auto &t : ColorThemes::all()) {
        if (name.compare(QLatin1String(t.nameKey), Qt::CaseInsensitive) == 0
            || name.compare(QObject::tr(t.nameKey), Qt::CaseInsensitive) == 0
            || name.compare(QLatin1String(t.id), Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

void ConfigDialog::reloadThemeCombo(const QString &selectData)
{
    if (!m_themeCombo)
        return;
    QSignalBlocker block(m_themeCombo);
    const QString want = !selectData.isEmpty()
                             ? selectData
                             : m_themeCombo->currentData().toString();
    m_themeCombo->clear();
    m_themeCombo->addItem(tr("Custom"), QStringLiteral("custom"));
    for (const auto &t : ColorThemes::all())
        m_themeCombo->addItem(tr(t.nameKey), QString::fromUtf8(t.id));
    const auto users = AppConfig::userThemes();
    if (!users.isEmpty())
        m_themeCombo->insertSeparator(m_themeCombo->count());
    for (const auto &u : users)
        m_themeCombo->addItem(u.name, QStringLiteral("user:") + u.filePath);
    const int idx = m_themeCombo->findData(want);
    m_themeCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    updateThemeButtons();
}

void ConfigDialog::updateThemeButtons()
{
    const bool isUser =
        m_themeCombo && m_themeCombo->currentData().toString()
                            .startsWith(QLatin1String("user:"));
    if (m_btnThemeRename) m_btnThemeRename->setEnabled(isUser);
    if (m_btnThemeDelete) m_btnThemeDelete->setEnabled(isUser);
}

WaveStyle ConfigDialog::workingWaveStyle() const
{
    WaveStyle ws = AppConfig::instance().waveStyle;
    if (m_waveShapeCombo) {
        ws.shape = static_cast<WaveStyle::Shape>(
            m_waveShapeCombo->currentIndex());
        ws.lineWidth      = m_waveWidthSpin->value();
        ws.dotSize        = m_waveDotSpin->value();
        ws.fillUnderCurve = m_waveFillCheck->isChecked();
    }
    return ws;
}

void ConfigDialog::setWorkingTheme(const AppColors &c, const WaveStyle *ws)
{
    m_working = c;
    if (ws && m_waveShapeCombo) {
        QSignalBlocker b1(m_waveShapeCombo), b2(m_waveWidthSpin),
                       b3(m_waveDotSpin),    b4(m_waveFillCheck);
        m_waveShapeCombo->setCurrentIndex(static_cast<int>(ws->shape));
        m_waveWidthSpin->setValue(ws->lineWidth);
        m_waveDotSpin->setValue(ws->dotSize);
        m_waveFillCheck->setChecked(ws->fillUnderCurve);
    }
    refreshSwatches();
    previewNow();       // live preview — Apply persists, Cancel reverts
    restyleDialogAfterTheme();
    markDirty();
}

void ConfigDialog::restyleDialogAfterTheme()
{
    // Everything here follows the application style, which previewNow() renews.
    refreshSwatches();
}

void ConfigDialog::themeSaveAs()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Save Theme As"),
        tr("Theme name:"), QLineEdit::Normal, tr("My Theme"), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    if (builtinThemeNameTaken(name)) {
        QMessageBox::warning(this, tr("Save Theme As"),
            tr("“%1” is a built-in theme name — pick another.").arg(name));
        return;
    }
    for (const auto &u : AppConfig::userThemes()) {
        if (name.compare(u.name, Qt::CaseInsensitive) == 0) {
            if (QMessageBox::question(this, tr("Save Theme As"),
                    tr("A theme named “%1” already exists. Replace it?")
                        .arg(u.name)) != QMessageBox::Yes)
                return;
            break;
        }
    }
    QString path, err;
    if (!AppConfig::saveUserTheme(name, m_working, workingWaveStyle(),
                                  &path, &err)) {
        QMessageBox::warning(this, tr("Save Theme As"),
            tr("Could not save the theme:\n%1").arg(err));
        return;
    }
    reloadThemeCombo(QStringLiteral("user:") + path);
    if (m_applyStatusLbl) {
        m_applyStatusLbl->setText(
            Theme::css(tr("<span style='color:#3fb950;'>✓ Theme “%1” saved</span>"))
                .arg(name));
        QTimer::singleShot(2500, m_applyStatusLbl, &QLabel::clear);
    }
}

void ConfigDialog::themeRename()
{
    const QString data =
        m_themeCombo ? m_themeCombo->currentData().toString() : QString();
    if (!data.startsWith(QLatin1String("user:")))
        return;                                  // built-ins are read-only
    const QString path    = data.mid(5);
    const QString oldName = m_themeCombo->currentText();
    bool ok = false;
    const QString newName = QInputDialog::getText(this, tr("Rename Theme"),
        tr("New name:"), QLineEdit::Normal, oldName, &ok).trimmed();
    if (!ok || newName.isEmpty() || newName == oldName)
        return;
    if (builtinThemeNameTaken(newName)) {
        QMessageBox::warning(this, tr("Rename Theme"),
            tr("“%1” is a built-in theme name — pick another.").arg(newName));
        return;
    }
    for (const auto &u : AppConfig::userThemes()) {
        if (u.filePath != path
            && newName.compare(u.name, Qt::CaseInsensitive) == 0) {
            QMessageBox::warning(this, tr("Rename Theme"),
                tr("A theme named “%1” already exists.").arg(newName));
            return;
        }
    }
    QString newPath, err;
    if (!AppConfig::renameUserTheme(path, newName, &newPath, &err)) {
        QMessageBox::warning(this, tr("Rename Theme"),
            tr("Could not rename the theme:\n%1").arg(err));
        return;
    }
    reloadThemeCombo(QStringLiteral("user:") + newPath);
}

void ConfigDialog::themeDelete()
{
    const QString data =
        m_themeCombo ? m_themeCombo->currentData().toString() : QString();
    if (!data.startsWith(QLatin1String("user:")))
        return;                                  // built-ins can't be deleted
    const QString path = data.mid(5);
    const QString name = m_themeCombo->currentText();
    if (QMessageBox::question(this, tr("Delete Theme"),
            tr("Delete theme “%1”? Its file will be removed.").arg(name))
        != QMessageBox::Yes)
        return;
    QString err;
    if (!AppConfig::deleteUserTheme(path, &err)) {
        QMessageBox::warning(this, tr("Delete Theme"),
            tr("Could not delete the theme:\n%1").arg(err));
        return;
    }
    // Colors stay as they are — the selection just becomes "Custom".
    reloadThemeCombo(QStringLiteral("custom"));
    if (m_applyStatusLbl) {
        m_applyStatusLbl->setText(
            Theme::css(tr("<span style='color:#3fb950;'>✓ Theme “%1” deleted</span>"))
                .arg(name));
        QTimer::singleShot(2500, m_applyStatusLbl, &QLabel::clear);
    }
}

void ConfigDialog::themeExport()
{
    const QString base =
        (m_themeCombo && m_themeCombo->currentIndex() > 0)
            ? m_themeCombo->currentText()
            : tr("Custom Theme");
    const QString suggested =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        + "/" + base.simplified().replace(QLatin1Char(' '), QLatin1Char('_'))
        + QStringLiteral(".rx14theme");
    const QString path = QFileDialog::getSaveFileName(this,
        tr("Export Theme"), suggested,
        tr("romHEX14 Themes (*.rx14theme);;All Files (*)"));
    if (path.isEmpty())
        return;
    QString err;
    if (!AppConfig::exportTheme(path, m_working, workingWaveStyle(), base,
                                &err)) {
        QMessageBox::warning(this, tr("Export Theme"),
            tr("Could not write the theme file:\n%1").arg(err));
        return;
    }
    if (m_applyStatusLbl) {
        m_applyStatusLbl->setText(
            Theme::css(tr("<span style='color:#3fb950;'>✓ Theme exported</span>")));
        QTimer::singleShot(2500, m_applyStatusLbl, &QLabel::clear);
    }
}

void ConfigDialog::themeImport()
{
    const QString path = QFileDialog::getOpenFileName(this,
        tr("Import Theme"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        tr("romHEX14 Themes (*.rx14theme);;All Files (*)"));
    if (path.isEmpty())
        return;
    AppColors imported;
    WaveStyle ws;
    QString name, err;
    if (!AppConfig::importTheme(path, imported, ws, &name, &err)) {
        QMessageBox::warning(this, tr("Import Theme"),
            tr("Could not load the theme file:\n%1").arg(err));
        return;
    }
    if (name.trimmed().isEmpty())
        name = QFileInfo(path).completeBaseName();

    // Add to the user library under a non-clashing name.
    auto taken = [](const QString &n) {
        if (builtinThemeNameTaken(n))
            return true;
        for (const auto &u : AppConfig::userThemes())
            if (n.compare(u.name, Qt::CaseInsensitive) == 0)
                return true;
        return false;
    };
    QString unique = name;
    for (int n = 2; taken(unique); ++n)
        unique = name + QStringLiteral(" (%1)").arg(n);

    QString savedPath;
    if (!AppConfig::saveUserTheme(unique, imported, ws, &savedPath, &err)) {
        QMessageBox::warning(this, tr("Import Theme"),
            tr("Could not add the theme to your library:\n%1").arg(err));
        return;
    }
    setAppearance(AppConfig::Appearance::Custom);
    setWorkingTheme(imported, &ws);
    reloadThemeCombo(QStringLiteral("user:") + savedPath);
    if (m_applyStatusLbl) {
        m_applyStatusLbl->setText(
            Theme::css(tr("<span style='color:#3fb950;'>✓ Imported “%1”</span>"))
                .arg(unique));
        QTimer::singleShot(4000, m_applyStatusLbl, &QLabel::clear);
    }
}

// ── XOR obfuscation (mirrors aiassistant.cpp) ─────────────────────────────────
static const quint8 OBF_KEY[] = {0xA3,0x7F,0x1C,0xD2,0x56,0x8B,0x4E,0x93,
                                  0xC1,0x2A,0xF7,0x65,0x3D,0xB8,0x0E,0x49};
static constexpr int OBF_LEN = sizeof(OBF_KEY);

static QByteArray obfuscate(const QByteArray &data)
{
    QByteArray out = data;
    for (int i = 0; i < out.size(); ++i)
        out[i] = out[i] ^ OBF_KEY[i % OBF_LEN];
    return out.toBase64();
}

static QByteArray deobfuscate(const QByteArray &data)
{
    QByteArray raw = QByteArray::fromBase64(data);
    for (int i = 0; i < raw.size(); ++i)
        raw[i] = raw[i] ^ OBF_KEY[i % OBF_LEN];
    return raw;
}

// ── AI Settings page ──────────────────────────────────────────────────────────

void ConfigDialog::buildAIPage()
{
    // Provider registry — same order and defaults as AIAssistant
    m_aiProviders = {
        //  name        label                         baseUrl                                                     defaultModel                presetModels                                                                                              docsUrl                                                     isClaude  tier
        {"claude",   tr("Claude (Anthropic)"),   "",                                                          "claude-sonnet-4-6",       {"claude-sonnet-5", "claude-opus-5", "claude-fable-5", "claude-haiku-4.5", "claude-sonnet-4-6"}, "https://docs.anthropic.com/en/docs/models-overview", true,  0},
        {"openai",   tr("OpenAI"),               "https://api.openai.com/v1",                                 "gpt-4o",                  {"gpt-5.6-sol", "gpt-5.6-terra", "gpt-5.6-luna", "gpt-4o", "gpt-4o-mini", "o3-mini", "o1"}, "https://platform.openai.com/docs/models", false, 1},
        {"qwen",     tr("Qwen (Alibaba)"),       "https://dashscope.aliyuncs.com/compatible-mode/v1",         "qwen-plus",               {"qwen2.5-coder-32b-instruct", "qwen-max", "qwen-plus", "qwen-turbo"}, "https://help.aliyun.com/zh/dashscope", false, 2},
        {"deepseek", tr("DeepSeek"),             "https://api.deepseek.com/v1",                               "deepseek-v4-flash",       {"deepseek-v4-flash", "deepseek-v4-pro", "deepseek-chat", "deepseek-reasoner"}, "https://api-docs.deepseek.com/", false, 1},
        {"gemini",   tr("Gemini (Google)"),      "https://generativelanguage.googleapis.com/v1beta/openai/",  "gemini-2.0-flash",        {"gemini-3.6-flash", "gemini-3.5-flash", "gemini-3.1-pro", "gemini-2.0-flash"}, "https://ai.google.dev/gemini-api/docs/models/gemini", false, 2},
        {"groq",     tr("Groq"),                 "https://api.groq.com/openai/v1",                            "llama-3.3-70b-versatile", {"llama-3.3-70b-versatile", "deepseek-r1-distill-llama-70b", "llama-3.1-8b-instant"}, "https://console.groq.com/docs/models", false, 2},
        {"ollama",   tr("Ollama (local)"),       "http://localhost:11434/v1",                                "llama3.2",                {"llama3.3", "llama3.2", "deepseek-r1", "qwen2.5-coder"}, "https://docs.ollama.com/api/openai-compatibility", false, 2},
        {"lmstudio", tr("LM Studio (local)"),   "http://localhost:1234/v1",                                  "local-model",             {"local-model"}, "https://lmstudio.ai/docs", false, 2},
        {"custom",   tr("Custom OpenAI-compat"), "",                                                          "",                        {}, "", false, 2},
    };

    auto *page = new QWidget;

    auto *vbox = new QVBoxLayout(page);
    vbox->setContentsMargins(24, 24, 24, 24);
    vbox->setSpacing(14);

    auto *hdr = new QLabel(tr("AI Provider Configuration"));
    hdr->setStyleSheet(Theme::css("color:" + AppConfig::instance().colors.uiText.name() + "; font-size:11pt; font-weight:bold;"));
    vbox->addWidget(hdr);

    auto *desc = new QLabel(tr("Configure the AI provider used by the AI Assistant panel. "
                               "Settings are shared with the assistant."));
    desc->setStyleSheet(Theme::css("color:" + AppConfig::instance().colors.uiTextDim.name() + "; font-size:9pt;"));
    desc->setWordWrap(true);
    vbox->addWidget(desc);

    auto *grp = new QGroupBox(tr("Provider Settings"));
    auto *form = new QFormLayout(grp);
    form->setLabelAlignment(Qt::AlignRight);
    form->setSpacing(10);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setContentsMargins(12, 16, 12, 12);

    // Provider combo
    m_aiProviderCombo = new QComboBox;
    for (int i = 0; i < m_aiProviders.size(); ++i)
        m_aiProviderCombo->addItem(tierIcon(m_aiProviders[i].tier), m_aiProviders[i].label);
    form->addRow(tr("Provider:"), m_aiProviderCombo);

    // Live support badge — updates when provider changes
    m_supportLabel = new QLabel;
    m_supportLabel->setTextFormat(Qt::RichText);
    m_supportLabel->setStyleSheet(Theme::css("font-size:9pt; padding:0 2px;"));
    form->addRow("", m_supportLabel);

    // API Key
    m_aiKeyEdit = new QLineEdit;
    m_aiKeyEdit->setEchoMode(QLineEdit::Password);
    m_aiKeyEdit->setPlaceholderText("sk-…");
    form->addRow(tr("API Key:"), m_aiKeyEdit);

    // Model (Editable ComboBox + API Docs Link Button)
    auto *modelRow = new QHBoxLayout;
    modelRow->setContentsMargins(0, 0, 0, 0);
    modelRow->setSpacing(6);

    m_aiModelCombo = new QComboBox;
    m_aiModelCombo->setEditable(true);
    modelRow->addWidget(m_aiModelCombo, 1);

    m_aiDocsBtn = new QToolButton;
    m_aiDocsBtn->setText(tr("API Docs"));
    m_aiDocsBtn->setIcon(Icons::get(QStringLiteral("link-2"), Icons::Tint::Accent));
    m_aiDocsBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_aiDocsBtn->setToolTip(tr("Open official model documentation in web browser"));
    connect(m_aiDocsBtn, &QToolButton::clicked, this, [this]() {
        int idx = m_aiProviderCombo->currentIndex();
        if (idx >= 0 && idx < m_aiProviders.size()) {
            const QString &docsUrl = m_aiProviders[idx].docsUrl;
            if (!docsUrl.isEmpty()) {
                QDesktopServices::openUrl(QUrl(docsUrl));
            }
        }
    });
    modelRow->addWidget(m_aiDocsBtn);

    form->addRow(tr("Model:"), modelRow);

    // Base URL
    m_aiUrlEdit = new QLineEdit;
    form->addRow(tr("Base URL:"), m_aiUrlEdit);

    vbox->addWidget(grp);

    // ── Support Level Legend ──────────────────────────────────────────────────
    auto *legendGrp = new QGroupBox(tr("Support Level Legend"));
    auto *legendLay = new QVBoxLayout(legendGrp);
    legendLay->setContentsMargins(12, 10, 12, 10);
    legendLay->setSpacing(4);
    legendLay->addWidget(makeLegendRow(0, tr("Best — native API, full tool-calling and streaming")));
    legendLay->addWidget(makeLegendRow(1, tr("Good — OpenAI-compatible, tool-calling available")));
    legendLay->addWidget(makeLegendRow(2, tr("Limited — compatibility varies, some features may not work")));
    vbox->addWidget(legendGrp);

    auto *hint = new QLabel(tr("API keys are stored locally with obfuscation. "
                               "Changes take effect when you click Apply."));
    hint->setObjectName(QStringLiteral("dim"));
    hint->setWordWrap(true);
    vbox->addWidget(hint);

    vbox->addStretch();

    m_stack->addWidget(page);

    // Load saved provider index
    QSettings s("CT14", "romHEX14");
    s.beginGroup("AIAssistant");
    int savedIdx = s.value("provider", 0).toInt();
    s.endGroup();
    savedIdx = qBound(0, savedIdx, m_aiProviders.size() - 1);
    m_aiProviderCombo->setCurrentIndex(savedIdx);
    loadAIProviderFields(savedIdx);

    // When provider changes, reload fields from saved settings and mark dirty
    connect(m_aiProviderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int idx) {
                loadAIProviderFields(idx);
                markDirty();
            });
    connect(m_aiKeyEdit, &QLineEdit::textChanged, this, &ConfigDialog::markDirty);
    connect(m_aiModelCombo, &QComboBox::currentTextChanged, this, &ConfigDialog::markDirty);
    connect(m_aiUrlEdit, &QLineEdit::textChanged, this, &ConfigDialog::markDirty);
}

void ConfigDialog::loadAIProviderFields(int index)
{
    if (index < 0 || index >= m_aiProviders.size()) return;
    const AIProviderEntry &p = m_aiProviders[index];

    QSettings s("CT14", "romHEX14");
    s.beginGroup("AIAssistant");
    QString key     = QString::fromUtf8(deobfuscate(s.value(p.name + "/apiKey").toByteArray()));
    QString model   = s.value(p.name + "/model", p.defaultModel).toString();
    QString baseUrl = s.value(p.name + "/baseUrl", p.baseUrl).toString();
    s.endGroup();

    m_aiKeyEdit->setText(key);

    // Populate model combo with presets + current active model
    m_aiModelCombo->blockSignals(true);
    m_aiModelCombo->clear();
    for (const QString &m : p.presetModels) {
        m_aiModelCombo->addItem(m);
    }
    QString activeModel = model.isEmpty() ? p.defaultModel : model;
    if (!activeModel.isEmpty() && m_aiModelCombo->findText(activeModel) < 0) {
        m_aiModelCombo->addItem(activeModel);
    }
    m_aiModelCombo->setCurrentText(activeModel);
    m_aiModelCombo->blockSignals(false);

    if (m_aiDocsBtn) {
        m_aiDocsBtn->setVisible(!p.docsUrl.isEmpty());
    }

    m_aiUrlEdit->setText(baseUrl.isEmpty() ? p.baseUrl : baseUrl);
    m_aiUrlEdit->setPlaceholderText(p.isClaude ? "https://api.anthropic.com" : p.baseUrl);
    m_aiUrlEdit->setEnabled(!p.isClaude);

    // Update live support badge
    if (m_supportLabel) {
        static const char* const kHex[] = { "#3fb950", "#d29922", "#f85149" };
        const QString tierText =
            (p.tier == 0) ? tr("Best — native API, full tool-calling and streaming")
          : (p.tier == 1) ? tr("Good — OpenAI-compatible, tool-calling available")
                          : tr("Limited — compatibility varies, some features may not work");
        m_supportLabel->setText(
            QString("<span style='color:%1;'>&#9679;</span>&nbsp;%2")
                .arg(QLatin1String(kHex[p.tier])).arg(tierText));
    }
}

void ConfigDialog::saveAISettings()
{
    int idx = m_aiProviderCombo->currentIndex();
    if (idx < 0 || idx >= m_aiProviders.size()) return;
    const AIProviderEntry &p = m_aiProviders[idx];

    QSettings s("CT14", "romHEX14");
    s.beginGroup("AIAssistant");
    s.setValue("provider", idx);
    s.setValue(p.name + "/apiKey",  QString::fromLatin1(obfuscate(m_aiKeyEdit->text().trimmed().toUtf8())));
    s.setValue(p.name + "/model",   m_aiModelCombo->currentText().trimmed());
    s.setValue(p.name + "/baseUrl", m_aiUrlEdit->text().trimmed());
    s.endGroup();
}

void ConfigDialog::markDirty()
{
    setDirty(true);
}

void ConfigDialog::setDirty(bool dirty)
{
    m_isDirty = dirty;
    if (m_btnApply) {
        m_btnApply->setEnabled(dirty);
    }
    if (m_btnCancel) {
        m_btnCancel->setText(dirty ? tr("Cancel") : tr("Close"));
    }
    if (dirty && m_applyStatusLbl) {
        m_applyStatusLbl->clear();
    }
}
