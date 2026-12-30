/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mapeditorview.h"
#include "bezel.h"
#include "icons.h"
#include "uiwidgets.h"
#include "mapvaluecodec.h"
#include "edit/AxisEditDlg.h"
#include "edit/BatchEditDlg.h"
#include "project.h"
#include "appconfig.h"
#include "appconstants.h"
#include <QSignalBlocker>
#include "mappropertiesdlg.h"
#include "featuregate.h"
#ifdef RX14_PRO_BUILD
#include "apiclient.h"
#endif
#include "aiprovider.h"
#include "aiassistant.h"
#include "logger.h"
#include <QSettings>
#include <QJsonDocument>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QMenu>
#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QTextStream>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QHeaderView>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QScreen>
#include <QApplication>
#include <QStyledItemDelegate>
#include <QDoubleValidator>
#include <QKeyEvent>
#include <QLocale>
#include <QShortcut>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <cmath>
#include <limits>
#include <algorithm>

static QToolButton *mkBtn(const char *icon, Icons::Tint tint,
                           const QString &tip, bool checkable = false)
{
    auto *b = new QToolButton();
    b->setIcon(Icons::get(QLatin1String(icon), tint));
    b->setIconSize(QSize(17, 17));
    b->setFixedSize(30, 26);
    b->setCheckable(checkable);
    b->setToolTip(tip);
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    b->setStyleSheet(QStringLiteral("QToolButton { padding:0; }"));
    return b;
}

// ═══════════════════════════════════════════════════════════════════════════════
// Cell delegate
// ═══════════════════════════════════════════════════════════════════════════════
class MapCellDelegate : public QStyledItemDelegate {
public:
    bool heatEnabled = true;
    bool ownColors   = false;      // cells bring their colour (difference views)
    QColor cellBg       = QColor(15, 22, 36);
    QColor cellText     = QColor(220, 230, 240);
    QColor cellModified = QColor(255, 200, 60);

    explicit MapCellDelegate(QObject *p) : QStyledItemDelegate(p) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &opt,
               const QModelIndex &idx) const override
    {
        if (!idx.data(Qt::UserRole).isValid()) return;      // no value at this place
        const bool modified = idx.data(Qt::UserRole + 1).toBool();
        const bool pending  = idx.data(Qt::UserRole + 2).toBool();
        const bool selected = (opt.state & QStyle::State_Selected) != 0;
        const QRectF tile   = QRectF(opt.rect).adjusted(1, 1, -1, -1);
        const QColor accent = AppConfig::instance().colors.uiAccent;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        // ── 1. Tile in the colour of the value, lit from above ──
        QColor face = cellBg == Theme::surface()
            ? Theme::blend(Theme::isLight() ? QColor(Qt::black) : QColor(Qt::white), cellBg, 0.035) : cellBg;
        bool quiet = false;                     // nothing to see in this cell
        if (heatEnabled && !ownColors) face = Theme::heat(idx.data(Qt::UserRole).toDouble());
        else if (heatEnabled) {
            const QVariant own = idx.data(Qt::BackgroundRole);
            quiet = !own.isValid();
            if (!quiet) face = own.value<QBrush>().color();
        }
        const bool light = Theme::isLight();
        QLinearGradient body(tile.topLeft(), tile.bottomLeft());
        body.setColorAt(0, Theme::blend(Qt::white, face, light ? 0.24 : 0.09));
        body.setColorAt(1, Theme::blend(Qt::black, face, light ? 0.025 : 0.08));
        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::blend(Qt::black, face, light ? 0.13 : 0.34));
        painter->drawRoundedRect(tile, 4, 4);
        painter->setBrush(body);
        painter->drawRoundedRect(tile.adjusted(0.5, 0.5, -0.5, -1), 3.6, 3.6);

        // ── 2. Selection: tinted cells inside one common outline ──
        if (selected) {
            QColor wash = accent;
            wash.setAlpha(light ? 36 : 70);
            painter->setBrush(wash);
            painter->drawRoundedRect(tile, 4, 4);
        }

        // ── 3. Value ──
        QFont f = opt.font;
        f.setStyleStrategy(QFont::PreferAntialias);
        f.setWeight(modified ? QFont::Bold : QFont::Medium);
        painter->setFont(f);
        painter->setPen(quiet ? Theme::faint() : modified && !heatEnabled ? cellModified : cellText);
        painter->drawText(opt.rect.adjusted(4, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter,
                          idx.data(Qt::DisplayRole).toString());

        // ── 4. A changed cell has a turned-over corner ──
        if (modified) {
            const qreal n = qMin(9.0, tile.height() * 0.36);
            QPainterPath shape, corner;
            shape.addRoundedRect(tile, 4, 4);
            corner.moveTo(tile.topLeft());
            corner.lineTo(tile.left() + n, tile.top());
            corner.lineTo(tile.left(), tile.top() + n);
            corner.closeSubpath();
            painter->fillPath(shape.intersected(corner), Theme::tone(Theme::Tone::Attention, true));
        }

        if (selected) {
            const auto *view = qobject_cast<const QAbstractItemView *>(opt.widget);
            const QItemSelectionModel *sel = view ? view->selectionModel() : nullptr;
            auto open = [&](int dr, int dc) {
                const QModelIndex n = idx.siblingAtRow(idx.row() + dr).siblingAtColumn(idx.column() + dc);
                return !sel || !n.isValid() || !sel->isSelected(n);
            };
            const QRectF o = QRectF(opt.rect).adjusted(1, 1, -1, -1);
            painter->setPen(QPen(Theme::tone(Theme::Tone::Accent), 2, Qt::SolidLine, Qt::RoundCap));
            const QRectF full(opt.rect);
            const bool top = open(-1, 0), bottom = open(1, 0), left = open(0, -1), right = open(0, 1);
            const qreal x1 = left ? o.left() : full.left(), x2 = right ? o.right() : full.right();
            const qreal y1 = top ? o.top() : full.top(), y2 = bottom ? o.bottom() : full.bottom();
            if (top)    painter->drawLine(QPointF(x1, o.top()), QPointF(x2, o.top()));
            if (bottom) painter->drawLine(QPointF(x1, o.bottom()), QPointF(x2, o.bottom()));
            if (left)   painter->drawLine(QPointF(o.left(), y1), QPointF(o.left(), y2));
            if (right)  painter->drawLine(QPointF(o.right(), y1), QPointF(o.right(), y2));
        }
        if (pending) {
            painter->setPen(QPen(Theme::tone(Theme::Tone::Attention), 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(tile.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        }
        painter->restore();
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// Row bar delegate — OLS-style horizontal bar at right edge
// ═══════════════════════════════════════════════════════════════════════════════
class RowBarDelegate : public QStyledItemDelegate {
public:
    explicit RowBarDelegate(QObject *p) : QStyledItemDelegate(p) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &opt,
               const QModelIndex &idx) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRect r = opt.rect;
        const double pct = qBound(0.0, idx.data(Qt::UserRole).toDouble(), 1.0);
        QRectF bar = QRectF(r).adjusted(10, 0, -6, 0);
        bar.setHeight(5);
        bar.moveCenter(QPointF(bar.center().x(), QRectF(r).center().y()));

        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::fill(0.07));
        painter->drawRoundedRect(bar, 2.5, 2.5);
        bar.setWidth(qMax(5.0, pct * bar.width()));
        painter->setBrush(Theme::heat(pct, true));
        painter->drawRoundedRect(bar, 2.5, 2.5);

        painter->restore();
    }
};

// ═══════════════════════════════════════════════════════════════════════════════
// Constructor
// ═══════════════════════════════════════════════════════════════════════════════
MapEditorView::MapEditorView(QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(tr("Map"));
    resize(680, 460);
    setMinimumSize(480, 320);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 6);
    root->setSpacing(8);

    // ── Toolbar ──────────────────────────────────────────────────────────────
    auto *toolbar = new UI::FlowLayout(nullptr, 8);   // wraps in narrow windows

    m_statsLabel = new QLabel();
    m_statsLabel->setObjectName(QStringLiteral("dim"));

    m_cellLabel = new QLabel(tr("Cell:"));
    m_cellLabel->setObjectName(QStringLiteral("dim"));
    toolbar->addWidget(m_cellLabel);
    m_cellSizeCombo = new QComboBox();
    m_cellSizeCombo->addItem(tr("8-bit"),  1);
    m_cellSizeCombo->addItem(tr("16-bit"), 2);
    m_cellSizeCombo->addItem(tr("32-bit"), 4);
    m_cellSizeCombo->setCurrentIndex(1);
    m_cellSizeCombo->setMinimumWidth(78);
    m_cellSizeCombo->setToolTip(tr("Cell:"));
    toolbar->addWidget(m_cellSizeCombo);

    m_orderLabel = new QLabel(tr("Order:"));
    m_orderLabel->setObjectName(QStringLiteral("dim"));
    toolbar->addWidget(m_orderLabel);
    m_byteOrderCombo = new QComboBox();
    m_byteOrderCombo->addItem(tr("Big Endian"),    int(ByteOrder::BigEndian));
    m_byteOrderCombo->addItem(tr("Little Endian"), int(ByteOrder::LittleEndian));
    m_byteOrderCombo->setMinimumWidth(92);
    m_byteOrderCombo->setToolTip(tr("Order:"));
    toolbar->addWidget(m_byteOrderCombo);

    auto *columnsLabel = new QLabel(tr("Cols:"));
    columnsLabel->setObjectName(QStringLiteral("dim"));
    toolbar->addWidget(columnsLabel);
    m_displayColumnsSpin = new QSpinBox();
    m_displayColumnsSpin->setRange(1, 256);
    m_displayColumnsSpin->setMinimumWidth(58);
    m_displayColumnsSpin->setToolTip(tr("Visual columns only — does not change the map dimensions"));
    toolbar->addWidget(m_displayColumnsSpin);

    m_btnUndo = mkBtn("undo-2", Icons::Tint::Dim, tr("Undo  Ctrl+Z"));
    m_btnRedo = mkBtn("redo-2", Icons::Tint::Dim, tr("Redo  Ctrl+Y"));
    m_btnUndo->setEnabled(false);
    m_btnRedo->setEnabled(false);
    auto *steps = new UI::ControlGroup;
    steps->add(m_btnUndo);
    steps->add(m_btnRedo);
    toolbar->addWidget(steps);

    m_btnOri  = mkBtn("history", Icons::Tint::Dim, tr("Show original values (read-only)"), /*checkable*/true);
    m_btnHeat = new QToolButton();
    m_btnHeat->setText(tr("Heat"));
    m_btnHeat->setIcon(Icons::get(QStringLiteral("palette")));
    m_btnHeat->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_btnHeat->setCheckable(true);
    m_btnHeat->setChecked(true);
    m_btnHeat->setToolTip(tr("Toggle heat map coloring on/off"));
    m_btn3D  = mkBtn("box", Icons::Tint::Dim, tr("Toggle 3D view"), /*checkable*/true);
    // 3D Sim button
    m_btn3DSim = new QToolButton();
    m_btn3DSim->setText("3D Sim");
    m_btn3DSim->setCheckable(true);
    m_btn3DSim->setToolTip(tr("3D Simulation View"));

    // Projection selector — physical/raw storage values or differences vs original.
    m_diffCombo = new QComboBox();
    m_diffCombo->addItem(tr("Values"));
    m_diffCombo->addItem(tr("Raw Hex"));
    m_diffCombo->addItem(tr("Raw Dec"));
    m_diffCombo->addItem(tr("Δ Original"));
    m_diffCombo->addItem(tr("% Original"));
    m_diffCombo->setMinimumWidth(100);
    m_diffCombo->setToolTip(tr("Show physical values, raw storage values, or differences from the original ROM"));

    steps->addDivider();
    steps->add(m_btnOri);
    toolbar->addWidget(m_diffCombo);
    auto *looks = new UI::ControlGroup;
    m_btnHeat->setMinimumHeight(26);
    m_btn3DSim->setMinimumHeight(26);
    looks->add(m_btnHeat);
    looks->addDivider();
    looks->add(m_btn3D);
    looks->add(m_btn3DSim);
    toolbar->addWidget(looks);

    // AI translate button — only visible when logged in with translation feature
    m_btnTranslate = new QPushButton(tr("Translate"));
    m_btnTranslate->setToolTip(tr("AI-translate map name and description (Pro)"));
    toolbar->addWidget(m_btnTranslate);

    auto updateTranslateBtn = [this]() {
        const bool can = FeatureGate::isAvailable(QStringLiteral("translation"));
        m_btnTranslate->setVisible(FeatureGate::isLoggedIn());
        m_btnTranslate->setEnabled(can);
        if (!can && FeatureGate::isLoggedIn())
            m_btnTranslate->setToolTip(tr("AI map translation requires a Pro account"));
    };
    updateTranslateBtn();
#ifdef RX14_PRO_BUILD
    connect(&ApiClient::instance(), &ApiClient::loginStateChanged,
            this, updateTranslateBtn);
#endif

#ifdef RX14_PRO_BUILD
    connect(m_btnTranslate, &QPushButton::clicked, this, [this]() {
        m_btnTranslate->setEnabled(false);
        m_btnTranslate->setText(tr("\u2026"));

        const QString lang = QLocale::system().name().left(2); // "en", "es", etc.
        ApiClient::instance().translateMap(
            m_map.name, m_map.description, lang,
            [this](bool ok, const QString &name, const QString &desc) {
                m_btnTranslate->setEnabled(true);
                m_btnTranslate->setText(tr("Translate"));
                if (ok && !name.isEmpty()) {
                    // Update window title with translation
                    QString title = m_map.name + "  \u2014  " + name;
                    if (!desc.isEmpty())
                        title += "\n" + desc;
                    setWindowTitle(title);
                    // Show translated description in axis bar
                    if (!desc.isEmpty()) {
                        m_axisBar->setText(desc);
                        m_axisBar->setVisible(true);
                    }
                }
            });
    });
#endif // RX14_PRO_BUILD

    // AI Explain button — streams Claude response with typewriter effect
    m_btnAIExplain = new QPushButton("AI");
    m_btnAIExplain->setToolTip(tr("AI map explanation — what does this map do?"));
    m_btnAIExplain->setIcon(Icons::get(QStringLiteral("sparkles"), Icons::Tint::Special));
    toolbar->addWidget(m_btnAIExplain);

    connect(m_btnAIExplain, &QPushButton::clicked, this, [this]() {
        // ── Check cache first ───────────────────────────────────────────
        if (m_aiCache.contains(m_map.name)) {
            auto *dlg = new QDialog(this);
            dlg->setWindowTitle(QString::fromUtf8("\xe2\x9c\xa8 AI \xe2\x80\x94 ") + m_map.name);
            dlg->setMinimumSize(420, 120);
            dlg->setFixedWidth(520);
            dlg->setStyleSheet(Theme::css("QDialog{background:#0d1117;}QLabel{background:transparent;border:none;}"));
            auto *lay = new QVBoxLayout(dlg);
            lay->setContentsMargins(16, 14, 16, 14);
            lay->setSpacing(8);
            QString fullTitle = windowTitle();
            auto *hdr = new QLabel(Theme::css(QString("<span style='color:#a78bfa;font-size:10pt;font-weight:bold;'>"))
                + QString::fromUtf8("\xe2\x9c\xa8 ") + fullTitle.toHtmlEscaped() + "</span>", dlg);
            hdr->setWordWrap(true);
            lay->addWidget(hdr);
            auto *sep = new QFrame(dlg); sep->setFrameShape(QFrame::HLine);
            sep->setStyleSheet(Theme::css("background:#21262d;max-height:1px;border:none;"));
            lay->addWidget(sep);
            auto *lbl = new QLabel(m_aiCache[m_map.name], dlg);
            lbl->setWordWrap(true);
            lbl->setTextFormat(Qt::PlainText);
            lbl->setStyleSheet(Theme::css("color:#c9d1d9;font-size:10pt;padding:4px 0;"));
            lay->addWidget(lbl, 1);
            dlg->adjustSize();
            dlg->show();
            return;
        }

        auto *prov = AIAssistant::createOneShotProvider(this);
        if (!prov) {
            QMessageBox::information(this, "AI",
                tr("Configure an AI provider in the AI assistant settings first."));
            return;
        }
        auto *aiProv = prov;

        m_btnAIExplain->setEnabled(false);
        m_btnAIExplain->setText(QString::fromUtf8("\xe2\x9c\xa6")); // ✦

        // Determine language
        QString uiLang = rx14::appSettings().value("language", "en").toString();
        QMap<QString,QString> langMap = {
            {"en","English"}, {"zh","Simplified Chinese"}, {"zh_CN","Simplified Chinese"},
            {"es","Spanish"}, {"th","Thai"}, {"de","German"},
            {"ja","Japanese"}, {"ko","Korean"}, {"fr","French"}, {"ru","Russian"}};
        QString langName = langMap.value(uiLang, "English");

        QString info = QString("%1x%2").arg(m_map.dimensions.x).arg(m_map.dimensions.y);
        if (m_map.hasScaling) info += QString(" factor=%1").arg(m_map.scaling.linA);
        if (!m_map.scaling.unit.isEmpty()) info += " unit=" + m_map.scaling.unit;
        if (!m_map.xAxis.scaling.unit.isEmpty()) info += " X=" + m_map.xAxis.scaling.unit;
        if (!m_map.yAxis.scaling.unit.isEmpty()) info += " Y=" + m_map.yAxis.scaling.unit;

        QString prompt = QString(
            "Map: %1. %2. Dimensions: %3. "
            "Briefly in %4: what does this map control, how does calibration affect the engine, "
            "and what are complementary maps? Under 80 words, practical.")
            .arg(m_map.name,
                 m_map.description.isEmpty() ? "" : "Description: " + m_map.description,
                 info, langName);

        // ── Dialog ──────────────────────────────────────────────────────
        auto *dlg = new QDialog(this);
        dlg->setWindowTitle(QString::fromUtf8("\xe2\x9c\xa8 AI \xe2\x80\x94 ") + m_map.name);
        dlg->setMinimumSize(420, 120);
        dlg->setFixedWidth(520);
        dlg->setStyleSheet(Theme::css(
            "QDialog { background:#0d1117; }"
            "QLabel  { background:transparent; border:none; }"));

        auto *lay = new QVBoxLayout(dlg);
        lay->setContentsMargins(16, 14, 16, 14);
        lay->setSpacing(8);

        // Full map title: name + description + type + dims + axes + unit
        QString fullTitle = windowTitle(); // e.g. "KFMIOP — Kennfeld optimales... · MAP 16×14 ..."
        auto *hdr = new QLabel(
            Theme::css(QString("<span style='color:#a78bfa; font-size:10pt; font-weight:bold;'>"))
            + QString::fromUtf8("\xe2\x9c\xa8 ")
            + fullTitle.toHtmlEscaped() + "</span>", dlg);
        hdr->setWordWrap(true);
        lay->addWidget(hdr);

        auto *sep = new QFrame(dlg);
        sep->setFrameShape(QFrame::HLine);
        sep->setStyleSheet(Theme::css("background:#21262d; max-height:1px; border:none;"));
        lay->addWidget(sep);

        auto *statusLabel = new QLabel(dlg);
        statusLabel->setStyleSheet(Theme::css("color:#8b949e; font-size:9pt;"));
        lay->addWidget(statusLabel);

        auto *textLabel = new QLabel(dlg);
        textLabel->setWordWrap(true);
        textLabel->setTextFormat(Qt::PlainText);
        textLabel->setStyleSheet(Theme::css("color:#c9d1d9; font-size:10pt; padding:4px 0;"));
        textLabel->setMinimumHeight(60);
        lay->addWidget(textLabel, 1);

        QStringList phrases = {
            tr("Analyzing map structure"),
            tr("Reading ECU parameters"),
            tr("Consulting calibration database"),
            tr("Cross-referencing complementary maps"),
            tr("Generating explanation"),
            tr("Almost there"),
        };

        auto *animTimer = new QTimer(dlg);
        auto phase = std::make_shared<int>(0);
        auto pidx = std::make_shared<int>(0);
        animTimer->start(350);
        connect(animTimer, &QTimer::timeout, dlg, [statusLabel, phrases, phase, pidx]() {
            *phase = (*phase + 1) % 4;
            if (*phase == 0) *pidx = (*pidx + 1) % phrases.size();
            QString dots = QString(".").repeated(*phase + 1);
            QString orb = (*phase % 2 == 0)
                ? QString::fromUtf8("\xe2\x9c\xa6 ") : QString::fromUtf8("\xe2\x97\x87 ");
            statusLabel->setText(orb + phrases[*pidx] + dots);
        });
        statusLabel->setText(QString::fromUtf8("\xe2\x9c\xa6 ") + phrases[0] + "...");
        dlg->show();

        // ── Use streaming provider (handles auth correctly) ─────────────
        if (aiProv->providerName().contains("Claude")) {
            aiProv->setModel("claude-haiku-4-5-20251001");
        }

        auto state = std::make_shared<bool>(false); // done flag

        QVector<AIMessage> msgs;
        AIMessage msg;
        msg.role = AIMessage::User;
        msg.content = prompt;
        msgs.append(msg);

        auto accum = std::make_shared<QString>();

        aiProv->send(QString(), msgs, {},
            // onChunk
            [accum, textLabel, animTimer, statusLabel, dlg, this](const QString &text) {
                if (accum->isEmpty()) {
                    animTimer->stop();
                    statusLabel->setText(QString::fromUtf8("\xe2\x9c\xa6 ") + tr("Streaming..."));
                }
                *accum += text;
                textLabel->setText(*accum + QString::fromUtf8(" \xe2\x96\x8c"));
                dlg->adjustSize();
            },
            // onReasoning
            [](const QString &) {},
            // onToolCall
            [](const QString &, const QString &, const QJsonObject &) {},
            // onDone
            [this, state, accum, textLabel, statusLabel, animTimer, aiProv, dlg]() {
                if (*state) return;
                *state = true;
                animTimer->stop();
                QString result = accum->trimmed();
                textLabel->setText(result);
                statusLabel->setText(QString::fromUtf8("\xe2\x9c\x85 ") + tr("Done"));
                dlg->adjustSize();
                if (!result.isEmpty()) m_aiCache[m_map.name] = result;
                m_btnAIExplain->setEnabled(true);
                m_btnAIExplain->setText("AI");
                aiProv->deleteLater();
            },
            // onError
            [this, state, accum, textLabel, statusLabel, animTimer, aiProv, dlg](const QString &err) {
                if (*state) return;
                *state = true;
                animTimer->stop();
                if (accum->isEmpty())
                    textLabel->setText(tr("AI error: %1\n\nPlease try again.").arg(err));
                else
                    textLabel->setText(accum->trimmed());
                statusLabel->setText(QString::fromUtf8("\xe2\x9a\xa0 ") + tr("Error"));
                dlg->adjustSize();
                m_btnAIExplain->setEnabled(true);
                m_btnAIExplain->setText("AI");
                aiProv->deleteLater();
            });

        connect(dlg, &QDialog::finished, this, [this, state, animTimer, aiProv]() {
            if (!*state) {
                *state = true;
                animTimer->stop();
                aiProv->abort();
                aiProv->deleteLater();
            }
            m_btnAIExplain->setEnabled(true);
            m_btnAIExplain->setText("AI");
        });
    });

    m_fontSpin = new QSpinBox();
    m_fontSpin->setRange(7, 18);
    m_fontSpin->setValue(m_fontSize);
    m_fontSpin->setMinimumWidth(58);
    m_fontSpin->setToolTip(tr("Font size"));
    toolbar->addWidget(m_fontSpin);

    root->addLayout(toolbar);

    // ── Operation bar ─────────────────────────────────────────────────────────
    m_opBarWidget = new QWidget();
    auto *opRow = new UI::FlowLayout(m_opBarWidget, 8);
    auto *change = new UI::ControlGroup;
    auto *fill   = new UI::ControlGroup;

    auto *deltaLbl = new QLabel(tr("Δ  "));
    deltaLbl->setObjectName(QStringLiteral("dim"));
    deltaLbl->setContentsMargins(6, 0, 0, 0);
    change->add(deltaLbl);

    m_deltaInput = new QLineEdit();
    m_deltaInput->setFixedWidth(Theme::px(84));
    m_deltaInput->setFont(UI::fixedFont(10));
    m_deltaInput->setPlaceholderText(tr("value"));
    m_deltaInput->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    change->add(m_deltaInput);
    change->addDivider();

    m_btnAddPct = mkBtn("percent", Icons::Tint::Dim,
        tr("Add %  —  new = old × (1 + Δ÷100)\n"
           "Applies to all selected cells"));
    m_btnAddVal = mkBtn("plus", Icons::Tint::Dim,
        tr("Add value  —  new = old + Δ\n"
           "Applies to all selected cells"));
    m_btnSetVal = mkBtn("equal", Icons::Tint::Dim,
        tr("Set value  —  new = Δ\n"
           "Applies to all selected cells\n"
           "Tip: select cells and press Enter to type directly"));

    // Give the op buttons a text label for discoverability
    for (auto *b : {m_btnAddPct, m_btnAddVal, m_btnSetVal}) {
        b->setFixedSize(32, 26);
    }

    // Interpolate — bilinear fill of the selected block from its corners
    m_btnInterp = new QToolButton();
    m_btnInterp->setText(tr("Interp"));
    m_btnInterp->setIcon(Icons::get(QStringLiteral("chart-spline")));
    m_btnInterp->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_btnInterp->setMinimumHeight(26);
    m_btnInterp->setToolTip(
        tr("Interpolate the selected cells\n"
           "Fills a block bilinearly from its four corners; a single row or\n"
           "column is filled linearly between its ends. Select at least 3 cells."));

    change->add(m_btnAddPct);
    change->add(m_btnAddVal);
    change->add(m_btnSetVal);
    fill->add(m_btnInterp);
    m_btnFormula = new QToolButton();
    m_btnFormula->setText(QStringLiteral("ƒ(x)"));
    m_btnFormula->setIcon(Icons::get(QStringLiteral("calculator")));
    m_btnFormula->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_btnFormula->setMinimumHeight(26);
    m_btnFormula->setToolTip(tr("Calculate the selected cells with a formula, e.g. x * 1.05 + 2\n"
                                "Without a selection the whole map is used"));
    fill->add(m_btnFormula);
    m_btnAxis = new QToolButton();
    m_btnAxis->setText(tr("Axis"));
    m_btnAxis->setIcon(Icons::get(QStringLiteral("sliders-horizontal")));
    m_btnAxis->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_btnAxis->setMinimumHeight(26);
    m_btnAxis->setToolTip(tr("Move the breakpoints of this map"));
    fill->add(m_btnAxis);
    opRow->addWidget(change);
    opRow->addWidget(fill);

    m_opHint = new QLabel(
        tr("Select cells  ·  Enter to edit directly  ·  Shift+click / Ctrl+click for multi-select"));
    m_opHint->setObjectName(QStringLiteral("dim"));
    m_opHint->hide();              // the bar below the table says the same

    root->addWidget(m_opBarWidget);

    // ── Axis info bar ─────────────────────────────────────────────────────────
    m_axisBar = new QLabel();
    m_axisBar->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_axisBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);   // must not widen the window
    m_axisBar->setObjectName(QStringLiteral("axisBar"));
    m_legend = new UI::HeatLegend;
    auto *captionRow = new QHBoxLayout();
    captionRow->setContentsMargins(4, 0, 6, 0);
    captionRow->setSpacing(16);
    captionRow->addWidget(m_axisBar, 1);
    captionRow->addWidget(m_legend, 0, Qt::AlignRight);
    root->addLayout(captionRow);

    // ── Table / 3D stack ──────────────────────────────────────────────────────
    m_stack = new QStackedWidget();
    m_stack->setMinimumHeight(120);

    m_table = new QTableWidget();
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(false);
    m_table->setShowGrid(false);
    m_table->setTabKeyNavigation(false);  // we handle Tab ourselves
    m_table->setObjectName(QStringLiteral("mapTable"));
    m_table->setFrameShape(QFrame::NoFrame);
    m_table->horizontalHeader()->setFixedHeight(Theme::px(38));
    m_table->horizontalHeader()->setHighlightSections(true);
    m_table->verticalHeader()->setHighlightSections(true);
    m_table->verticalHeader()->setDefaultAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_table->horizontalHeader()->setDefaultSectionSize(72);
    m_table->horizontalHeader()->setMinimumSectionSize(52);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->verticalHeader()->setDefaultSectionSize(Theme::px(33));
    m_table->verticalHeader()->setMinimumSectionSize(24);
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table->setFont(QFont(Theme::monoFamily(), m_fontSize));
    auto *cellDel = new MapCellDelegate(m_table);
    const auto &ac = AppConfig::instance().colors;
    cellDel->cellBg       = ac.mapCellBg;
    cellDel->cellText     = ac.mapCellText;
    cellDel->cellModified = ac.mapCellModified;
    m_table->setItemDelegate(cellDel);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            [this](int row, int column) {
        if (column < firstDataCol() || column > lastDataCol()) return;
        m_table->setCurrentCell(row, column);
        openInlineEditor();
    });
    connect(m_table, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu menu(this);
        menu.setStyleSheet(Theme::css(
            "QMenu { background:#1c2128; color:#e6edf3; border:1px solid #30363d; }"
            "QMenu::item:selected { background:#2d333b; }"
            "QMenu::separator { height:1px; background:#30363d; margin:4px 8px; }"));

        const bool isFloating = (window() && (window()->windowFlags() & Qt::Window));
        QAction *actFloat = isFloating ? nullptr
                                       : menu.addAction(tr("Float to Desktop (Dual Monitor)  (Alt+F5)"));
        QAction *actRedock = isFloating
            ? menu.addAction(tr("Re-dock into Main Workspace  (Alt+F5)"))
            : nullptr;
        menu.addSeparator();
        auto *actProp   = menu.addAction(tr("Properties…"));
        menu.addSeparator();
        auto *actCopy   = menu.addAction(tr("Copy selection"));
        auto *actPaste  = menu.addAction(tr("Paste values"));
        auto *actChanged = menu.addAction(tr("Select changed cells"));
        auto *actInvert  = menu.addAction(tr("Invert selection"));
        menu.addSeparator();
        auto *actCsv    = menu.addAction(tr("Export to CSV…"));

        QAction *chosen = menu.exec(m_table->viewport()->mapToGlobal(pos));
        if (!chosen) return;

        if (actFloat && chosen == actFloat) {
            emit floatToggleRequested();
        } else if (actRedock && chosen == actRedock) {
            emit redockRequested();
        } else if (chosen == actProp) {
            MapInfo savedMap = m_map;  // snapshot for cancel
            ByteOrder savedBO = m_byteOrder;
            MapPropertiesDialog dlg(m_map, m_byteOrder, this);
            connect(&dlg, &MapPropertiesDialog::previewChanged,
                    this, [this](const MapInfo &preview) {
                previewMapUpdate(preview);
                emit mapInfoPreview(preview);
            });
            if (dlg.exec() == QDialog::Accepted) {
                m_map       = dlg.result();
                m_byteOrder = dlg.byteOrder();
                emit mapInfoChanged(m_map, m_byteOrder);
                previewMapUpdate(m_map);
            } else {
                m_map       = savedMap;
                m_byteOrder = savedBO;
                emit mapInfoPreview(savedMap);
                previewMapUpdate(savedMap);
            }
        } else if (chosen == actCopy) {
            copySelectionToClipboard();
        } else if (chosen == actPaste) {
            pasteFromClipboard();
        } else if (chosen == actChanged) {
            selectChangedCells();
        } else if (chosen == actInvert) {
            invertSelection();
        } else if (chosen == actCsv) {
            QString path = QFileDialog::getSaveFileName(this, tr("Export CSV"),
                m_map.name + ".csv", "CSV files (*.csv)");
            if (path.isEmpty()) return;
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
            QTextStream ts(&f);
            int dataCols = m_map.dimensions.x;
            int dataRows = qMax(1, m_map.dimensions.y);
            // Header row: empty corner + X axis labels
            QStringList hdr;
            hdr << m_map.name;
            for (int c = 0; c < dataCols; ++c) {
                auto *hi = m_table->horizontalHeaderItem(c);
                hdr << (hi ? hi->text() : QString::number(c));
            }
            ts << hdr.join(',') << '\n';
            // Data rows: Y axis label + values
            for (int r = 0; r < dataRows; ++r) {
                QStringList row;
                auto *vi = m_table->verticalHeaderItem(r);
                row << (vi ? vi->text() : QString::number(r));
                for (int c = 0; c < dataCols; ++c) {
                    auto *item = m_table->item(r, c);
                    row << (item ? item->text() : "");
                }
                ts << row.join(',') << '\n';
            }
        }
    });

    m_map3d = new Map3DWidget();
    // The embedded 3D "Edit map" submenu was previously inert here — re-emit
    // its request so the host routes it through the shared edit dispatcher
    // (same path/undo stack as the main window's 3D view).
    connect(m_map3d, &Map3DWidget::editOpRequested,
            this, &MapEditorView::editOpRequested);

    m_map3dSim = new Map3DSimWidget();

    m_tableCard = new UI::TableCard(m_table);
    // The outline of a selection depends on the neighbours of a cell.
    connect(m_table, &QTableWidget::itemSelectionChanged,
            m_table->viewport(), qOverload<>(&QWidget::update));
    m_stack->addWidget(m_tableCard); // 0 = table
    m_stack->addWidget(m_map3d);    // 1 = 3D view
    m_stack->addWidget(m_map3dSim); // 2 = 3D simulation
    root->addWidget(m_stack, 1);

    // ── Low-confidence warning bar ────────────────────────────────────────────
    m_warningBar = new QFrame(this);
    m_warningBar->setStyleSheet(Theme::css(
        "QFrame { background:#3d1f00; border-top:2px solid #f0883e; border-bottom:1px solid #7d3b00; }"
        "QLabel { color:#ffa657; font-size:9pt; font-weight:bold; background:transparent; border:none; }"
        "QPushButton { color:#f0883e; background:#1a0a00; border:1px solid #7d3b00;"
        "  border-radius:3px; padding:2px 10px; font-size:9pt; }"
        "QPushButton:hover { background:#2a1200; border-color:#f0883e; }"));
    auto *warnRow = new QHBoxLayout(m_warningBar);
    warnRow->setContentsMargins(8, 4, 8, 4);
    auto *warnIcon = new QLabel("\u26a0\ufe0f");
    warnIcon->setStyleSheet(Theme::css("font-size:12pt; background:transparent; border:none;"));
    m_warningLabel = new QLabel();
    m_warningLabel->setWordWrap(false);
    auto *btnFix = new QPushButton(tr("Fix address…"));
    warnRow->addWidget(warnIcon);
    warnRow->addWidget(m_warningLabel, 1);
    warnRow->addWidget(btnFix);
    m_warningBar->hide();
    root->addWidget(m_warningBar);

    connect(btnFix, &QPushButton::clicked, this, [this]() {
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Set Correct Address — %1").arg(m_map.name));
        dlg.setMinimumWidth(360);
        auto *lay = new QVBoxLayout(&dlg);

        auto *info = new QLabel(
            tr("<b>%1</b><br>"
               "RomHEX 14 could not verify this map's location in the linked ROM.<br>"
               "Enter the correct hex address from a trusted source (e.g. DAMOS file, EEPROM editor).")
                .arg(m_map.name));
        info->setWordWrap(true);
        lay->addWidget(info);

        auto *addrEdit = new QLineEdit(
            QString("0x%1").arg(m_map.address, 8, 16, QChar('0')).toUpper());
        addrEdit->setPlaceholderText("0x00000000");
        addrEdit->setFont(QFont("monospace"));
        lay->addWidget(addrEdit);

        auto *btns = new QDialogButtonBox(
            QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        lay->addWidget(btns);
        connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

        if (dlg.exec() != QDialog::Accepted) return;

        bool ok = false;
        QString txt = addrEdit->text().trimmed();
        uint32_t addr = txt.toUInt(&ok, 0);
        if (!ok) {
            QMessageBox::warning(this, tr("Invalid address"), tr("Could not parse address."));
            return;
        }
        m_map.address = addr;
        m_map.linkConfidence = 95;   // user-confirmed
        m_warningBar->hide();
        buildTable();
        emit addressCorrected(m_map.name, addr);
    });

    // ── What might this map be for? ───────────────────────────────────────────
    m_purposeBar = new QFrame(this);
    auto *purposeRow = new QHBoxLayout(m_purposeBar);
    purposeRow->setContentsMargins(8, 4, 8, 4);
    m_purposeLabel = new QLabel();
    m_purposeLabel->setTextFormat(Qt::PlainText);
    m_purposeLabel->setWordWrap(true);
    auto *btnPurpose = new QPushButton(tr("Confirm purpose…"));
    connect(btnPurpose, &QPushButton::clicked, this, &MapEditorView::purposeRequested);
    purposeRow->addWidget(m_purposeLabel, 1);
    purposeRow->addWidget(btnPurpose);
    m_purposeBar->hide();
    root->addWidget(m_purposeBar);

    // ── Status bar ────────────────────────────────────────────────────────────
    m_statusBar = new QLabel(tr("No map loaded"));
    m_statusBar->setObjectName(QStringLiteral("hintLine"));
    m_statusBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto *footRow = new QHBoxLayout();
    footRow->setContentsMargins(6, 0, 6, 0);
    footRow->setSpacing(16);
    footRow->addWidget(m_statusBar, 1);
    footRow->addWidget(m_statsLabel);
    root->addLayout(footRow);

    // ── Inline editor (created once, hidden until needed) ─────────────────────
    m_inlineEdit = new QLineEdit(m_table->viewport());
    m_inlineEdit->setAlignment(Qt::AlignCenter);
    m_inlineEdit->setStyleSheet(Theme::css(
        "QLineEdit {"
        "  background:#1a2540;"
        "  color:#f0f6fc;"
        "  border:2px solid #1f6feb;"
        "  border-radius:2px;"
        "  font-family:Consolas; font-size:10pt; font-weight:bold;"
        "  selection-background-color:#1f6feb;"
        "  padding:0;"
        "}"));
    // Physical/raw-decimal values are numeric. Raw hex switches this validator
    // off while the inline editor is open, then parseRaw() validates the final
    // storage bit pattern before any ROM mutation.
    auto *numericInput = new QDoubleValidator(
        -std::numeric_limits<double>::max(),
        std::numeric_limits<double>::max(),
        std::numeric_limits<double>::max_digits10,
        m_inlineEdit);
    numericInput->setLocale(QLocale::c());
    numericInput->setNotation(QDoubleValidator::ScientificNotation);
    m_inlineEdit->setValidator(numericInput);
    m_inlineEdit->hide();
    m_inlineEdit->installEventFilter(this);

    // ── Connections ───────────────────────────────────────────────────────────
    connect(m_fontSpin, &QSpinBox::valueChanged, this, [this](int pt) {
        m_fontSize = pt;
        m_table->setFont(QFont(Theme::monoFamily(), pt));
        m_table->verticalHeader()->setDefaultSectionSize(Theme::px(pt) + 20);
        m_table->horizontalHeader()->setDefaultSectionSize(Theme::px(qMax(44, pt * 6)));
        if (m_editOpen) repositionInlineEditor();
    });

    connect(m_cellSizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int idx) {
        m_cellSize = m_cellSizeCombo->itemData(idx).toInt();
        m_map.dataSize = m_cellSize;
        cancelInlineEditor();
        buildTable();
        if (m_btn3D->isChecked()) m_map3d->showMap(m_data, m_map);
    });

    connect(m_byteOrderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int idx) {
        m_byteOrder = ByteOrder(m_byteOrderCombo->itemData(idx).toInt());
        cancelInlineEditor();
        buildTable();
    });

    connect(m_displayColumnsSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this](int columns) {
        m_displayColumns = columns;
        cancelInlineEditor();
        buildTable();
    });

    connect(m_btn3D, &QToolButton::toggled, this, [this](bool on) {
        cancelInlineEditor();
        if (on) {
            m_btn3DSim->blockSignals(true);
            m_btn3DSim->setChecked(false);
            m_btn3DSim->blockSignals(false);
            m_stack->setCurrentIndex(1);
            m_map3d->showMap(m_data, m_map);
        } else {
            m_stack->setCurrentIndex(0);
        }
    });

    connect(m_btn3DSim, &QToolButton::toggled, this, [this](bool on) {
        cancelInlineEditor();
        if (on) {
            m_btn3D->blockSignals(true);
            m_btn3D->setChecked(false);
            m_btn3D->blockSignals(false);
            m_stack->setCurrentIndex(2);
            m_map3dSim->showMap(m_data, m_map, m_byteOrder);
        } else {
            m_stack->setCurrentIndex(0);
        }
    });

    connect(m_btnOri, &QToolButton::toggled, this, [this](bool on) {
        m_showingOriginal = on;
        // "Show original" and the difference views are mutually exclusive.
        if (on && m_displayMode != DisplayMode::Values) {
            m_displayMode = DisplayMode::Values;
            m_diffCombo->blockSignals(true);
            m_diffCombo->setCurrentIndex(0);
            m_diffCombo->blockSignals(false);
        }
        cancelInlineEditor();
        buildTable();
    });

    connect(m_diffCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int idx) {
        m_displayMode = static_cast<DisplayMode>(qBound(0, idx, 4));
        // Leaving plain-values mode turns off the read-only "original" view.
        if (m_displayMode != DisplayMode::Values && m_showingOriginal) {
            m_showingOriginal = false;
            m_btnOri->blockSignals(true);
            m_btnOri->setChecked(false);
            m_btnOri->blockSignals(false);
        }
        cancelInlineEditor();
        buildTable();
    });

    connect(m_btnHeat, &QToolButton::toggled, this, [this](bool on) {
        m_heatEnabled = on;
        if (auto *d = static_cast<MapCellDelegate*>(m_table->itemDelegate()))
            d->heatEnabled = on;
        buildTable();
    });

    connect(m_btnUndo, &QToolButton::clicked, this, &MapEditorView::undoEdit);
    connect(m_btnRedo, &QToolButton::clicked, this, &MapEditorView::redoEdit);

    connect(m_btnAddPct, &QToolButton::clicked, this, [this]{ applyBatchOp(0); });
    connect(m_btnAddVal, &QToolButton::clicked, this, [this]{ applyBatchOp(1); });
    connect(m_btnSetVal, &QToolButton::clicked, this, [this]{ applyBatchOp(2); });
    connect(m_btnInterp, &QToolButton::clicked, this, &MapEditorView::interpolateSelection);
    connect(m_btnFormula, &QToolButton::clicked, this, &MapEditorView::editSelectionWithFormula);
    connect(m_btnAxis, &QToolButton::clicked, this, &MapEditorView::editAxis);

    // Close inline editor if user scrolls (simple and reliable)
    connect(m_table->horizontalScrollBar(), &QScrollBar::valueChanged,
            this, [this]{ cancelInlineEditor(); });
    connect(m_table->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this]{ cancelInlineEditor(); });

    // Update status bar on selection change
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this]{ updateStatusBar(); });

    // Install event filter on table and its viewport for key interception
    m_table->installEventFilter(this);
    m_table->viewport()->installEventFilter(this);

    // Keyboard shortcuts
    auto *undoSc = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Z), this);
    connect(undoSc, &QShortcut::activated, this, &MapEditorView::undoEdit);
    auto *redoSc = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this);
    connect(redoSc, &QShortcut::activated, this, &MapEditorView::redoEdit);
    auto *closeSc = new QShortcut(QKeySequence::Close, this);
    connect(closeSc, &QShortcut::activated, this, &MapEditorView::closeRequested);
}

// ═══════════════════════════════════════════════════════════════════════════════
// showMap
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::showMap(const QByteArray &romData, const MapInfo &map,
                         ByteOrder byteOrder, const QByteArray &originalData)
{
    const bool mapChanged = (m_map.name != map.name || m_map.address != map.address);

    cancelInlineEditor();
    m_data = romData;
    m_map  = map;

    if (!originalData.isEmpty())
        m_originalData = originalData;
    else if (m_originalData.isEmpty())
        m_originalData = romData;

    if (mapChanged) {
        m_undoStack.clear();
        m_redoStack.clear();
        updateUndoRedoButtons();
        m_showingOriginal = false;
        m_btnOri->blockSignals(true);
        m_btnOri->setChecked(false);
        m_btnOri->blockSignals(false);
        m_displayMode = DisplayMode::Values;
        m_diffCombo->blockSignals(true);
        m_diffCombo->setCurrentIndex(0);
        m_diffCombo->blockSignals(false);
    }

    m_cellSize  = (map.dataSize > 0) ? map.dataSize : 2;
    m_byteOrder = byteOrder;
    if (m_displayColumns <= 0) m_displayColumns = qMax(1, map.dimensions.x);
    if (m_displayColumnsSpin) {
        QSignalBlocker block(m_displayColumnsSpin);
        m_displayColumnsSpin->setValue(qBound(1, m_displayColumns, 256));
    }

    // Window title
    QString display = map.description.isEmpty() ? map.name
                    : QString("%1  —  %2").arg(map.name, map.description);
    auto unitStr = [](const AxisInfo &ax) -> QString {
        if (ax.inputName.isEmpty() || ax.inputName == "NO_INPUT_QUANTITY") return {};
        QString s = ax.inputName;
        if (ax.hasScaling && !ax.scaling.unit.isEmpty()) s += " [" + ax.scaling.unit + "]";
        return s;
    };
    QString xs = unitStr(map.xAxis), ys = unitStr(map.yAxis);
    QString axes;
    if (!xs.isEmpty() && !ys.isEmpty()) axes = QString("  (%1,  %2)").arg(xs, ys);
    else if (!xs.isEmpty()) axes = "  (" + xs + ")";
    else if (!ys.isEmpty()) axes = "  (" + ys + ")";

    QString zUnit;
    if (map.hasScaling && map.scaling.type != CompuMethod::Type::Identical
            && !map.scaling.unit.isEmpty())
        zUnit = "  [" + map.scaling.unit + "]";

    setWindowTitle(QString("%1  ·  %2  %3×%4%5%6")
        .arg(display, map.type)
        .arg(map.dimensions.x).arg(map.dimensions.y)
        .arg(axes, zUnit));

    m_cellSizeCombo->blockSignals(true);
    m_byteOrderCombo->blockSignals(true);
    m_cellSizeCombo->setCurrentIndex(m_cellSize == 1 ? 0 : m_cellSize == 4 ? 2 : 1);
    m_byteOrderCombo->setCurrentIndex(byteOrder == ByteOrder::LittleEndian ? 1 : 0);
    m_cellSizeCombo->blockSignals(false);
    m_byteOrderCombo->blockSignals(false);

    // Warning bar — show for any linked map whose position wasn't directly verified
    const int conf = map.linkConfidence;
    if (conf > 0 && conf < 60) {
        m_warningLabel->setText(
            tr("⚠  RomHEX 14 cannot guarantee this data is correct "
               "(link confidence: %1%).  Verify before editing.").arg(conf));
        m_warningBar->show();
    } else {
        m_warningBar->hide();
    }

    // Hide non-essential UI for small maps to prevent cramming
    const bool isSmall = (map.dimensions.x <= 4 && map.dimensions.y <= 2);
    m_orderLabel->setVisible(!isSmall);
    m_byteOrderCombo->setVisible(!isSmall);
    m_btn3D->setVisible(!isSmall);
    m_btnHeat->setVisible(!isSmall);

    buildTable();
    // Visibility and window activation belong to the host QDockWidget. This
    // content widget must remain usable in any host without creating a
    // tool-window of its own.
}

bool MapEditorView::displaysMap(const MapInfo &map) const
{
    return m_map.name == map.name && m_map.address == map.address;
}

void MapEditorView::setPurpose(const MapPurpose::Guess &guess)
{
    m_purposeBar->setVisible(MapPurpose::isOpen(m_map));
    const QString what = guess.isUseful() ? tr("Guess: %1").arg(guess.label().mid(2))
                                          : tr("The purpose of this map is unknown.");
    m_purposeLabel->setText((QStringList{what} + guess.reasons).join(QStringLiteral("  ·  ")));
}

void MapEditorView::focusEditor()
{
    if (m_table)
        m_table->setFocus(Qt::OtherFocusReason);
}

// ═══════════════════════════════════════════════════════════════════════════════
// setCellSize / setByteOrder
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::setCellSize(int bytes)
{
    m_cellSizeCombo->setCurrentIndex(m_cellSizeCombo->findData(bytes));   // does the rest
}

void MapEditorView::selectChangedCells()
{
    cancelInlineEditor();
    QItemSelection cells;
    for (int r = 0; r <= lastDataRow(); ++r)
        for (int c = 0; c <= lastDataCol(); ++c) {
            if (!isVisualCell(r, c)) continue;
            const int at = int(visualCellOffset(r, c));
            if (at + m_cellSize > m_data.size() || at + m_cellSize > m_originalData.size()
                || !std::memcmp(m_data.constData() + at, m_originalData.constData() + at, m_cellSize)) continue;
            const QModelIndex i = m_table->model()->index(r, c);
            cells.select(i, i);
        }
    m_table->selectionModel()->select(cells, QItemSelectionModel::ClearAndSelect);
    if (cells.isEmpty()) m_statusBar->setText(tr("No cell of this map has been changed"));
}

void MapEditorView::invertSelection()
{
    cancelInlineEditor();
    QItemSelection cells;
    for (int r = 0; r <= lastDataRow(); ++r)
        for (int c = 0; c <= lastDataCol(); ++c) {
            const QModelIndex i = m_table->model()->index(r, c);
            if (isVisualCell(r, c) && !m_table->selectionModel()->isSelected(i)) cells.select(i, i);
        }
    m_table->selectionModel()->select(cells, QItemSelectionModel::ClearAndSelect);
}

void MapEditorView::setByteOrder(ByteOrder byteOrder)
{
    m_byteOrderCombo->setCurrentIndex(m_byteOrderCombo->findData(int(byteOrder)));
}

// ═══════════════════════════════════════════════════════════════════════════════
// retranslateUi
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::retranslateUi()
{
    const int ci = m_cellSizeCombo->currentIndex();
    const int oi = m_byteOrderCombo->currentIndex();
    m_cellSizeCombo->blockSignals(true);
    m_cellSizeCombo->clear();
    m_cellSizeCombo->addItem(tr("8-bit"),  1);
    m_cellSizeCombo->addItem(tr("16-bit"), 2);
    m_cellSizeCombo->addItem(tr("32-bit"), 4);
    m_cellSizeCombo->setCurrentIndex(ci);
    m_cellSizeCombo->blockSignals(false);

    m_byteOrderCombo->blockSignals(true);
    m_byteOrderCombo->clear();
    m_byteOrderCombo->addItem(tr("Big Endian"),    int(ByteOrder::BigEndian));
    m_byteOrderCombo->addItem(tr("Little Endian"), int(ByteOrder::LittleEndian));
    m_byteOrderCombo->setCurrentIndex(oi);
    m_byteOrderCombo->blockSignals(false);

    if (m_diffCombo) {
        const int di = m_diffCombo->currentIndex();
        m_diffCombo->blockSignals(true);
        m_diffCombo->clear();
        m_diffCombo->addItem(tr("Values"));
        m_diffCombo->addItem(tr("Raw Hex"));
        m_diffCombo->addItem(tr("Raw Dec"));
        m_diffCombo->addItem(tr("Δ Original"));
        m_diffCombo->addItem(tr("% Original"));
        m_diffCombo->setCurrentIndex(di);
        m_diffCombo->setToolTip(tr("Show physical values, raw storage values, or differences from the original ROM"));
        m_diffCombo->blockSignals(false);
    }
    if (m_btnAxis) {
        m_btnAxis->setText(tr("Axis"));
        m_btnAxis->setToolTip(tr("Move the breakpoints of this map"));
    }
    if (m_btnFormula)
        m_btnFormula->setToolTip(tr("Calculate the selected cells with a formula, e.g. x * 1.05 + 2\n"
                                    "Without a selection the whole map is used"));
    if (m_btnInterp) {
        m_btnInterp->setText(tr("Interp"));
        m_btnInterp->setToolTip(
            tr("Interpolate the selected cells\n"
               "Fills a block bilinearly from its four corners; a single row or\n"
               "column is filled linearly between its ends. Select at least 3 cells."));
    }

    if (isVisible()) buildTable();
}

// ═══════════════════════════════════════════════════════════════════════════════
// Preview updates
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::previewScalingFormat(const QString &format)
{
    m_map.scaling.format = format;
    buildTable();
}

void MapEditorView::previewMapUpdate(const MapInfo &preview)
{
    m_map = preview;
    setWindowTitle(tr("%1 — %2").arg(m_map.name).arg(m_map.description.isEmpty() ? m_map.type : m_map.description));
    buildTable();
}

// ═══════════════════════════════════════════════════════════════════════════════
// buildTable
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::buildTable()
{
    if (m_cellSize < 1 || m_cellSize > 8) {
        LOG_WARN(QString("MapEditorView::buildTable — invalid cellSize %1, resetting to 2").arg(m_cellSize));
        m_cellSize = 2;
    }

    const QByteArray &src = (m_showingOriginal && !m_originalData.isEmpty())
                            ? m_originalData : m_data;
    const auto *raw = reinterpret_cast<const uint8_t*>(src.constData());
    const int dlen  = src.size();
    const int nativeCols = qBound(1, m_map.dimensions.x, 256);
    const int nativeRows = qBound(1, m_map.dimensions.y, 256);
    const int cellCount = nativeCols * nativeRows;
    const int cols = qBound(1, displayColumns(), 256);
    const int rows = (cellCount + cols - 1) / cols;
    // If the originating dimensions are obviously broken, or the cells fall
    // outside the ROM buffer, show an empty table rather than crashing.
    if (m_map.dimensions.x > 256 || m_map.dimensions.y > 256
        || dlen <= 0
        || static_cast<qint64>(m_map.cellDataStart()) + qint64(cellCount) * m_cellSize > dlen) {
        m_table->setRowCount(0);
        m_table->setColumnCount(0);
        setWindowTitle(tr("%1 — not yet supported").arg(m_map.name));
        return;
    }
    const bool scaled = m_map.hasScaling
                        && m_map.scaling.type != CompuMethod::Type::Identical;
    const CompuMethod &cm = m_map.scaling;

    QVector<QVector<quint64>> rawV(rows, QVector<quint64>(cols, 0));
    QVector<QVector<double>>   physV(rows, QVector<double>(cols, 0.0));
    double minP = 1e300, maxP = -1e300;

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            if (!isVisualCell(r, c)) continue;
            const uint32_t off = visualCellOffset(r, c);
            const CodecResult value = MapValueCodec::decode(src, off, m_map, m_byteOrder);
            rawV[r][c] = value.rawBits;
            const double p = value.physicalValue;
            // Non-finite float cells are rendered explicitly by the codec but
            // must not poison min/max or heat-map arithmetic.
            physV[r][c] = std::isfinite(p) ? p : 0.0;
            if (std::isfinite(p) && p < minP) minP = p;
            if (std::isfinite(p) && p > maxP) maxP = p;
        }
    }

    if (!std::isfinite(minP) || !std::isfinite(maxP)) minP = maxP = 0.0;
    const double range = (maxP > minP) ? (maxP - minP) : 1.0;
    const QString unit = (scaled && !cm.unit.isEmpty()) ? cm.unit : QString();

    // ── Difference view: per-cell delta (or %) vs the original ROM ──────────
    const bool rawMode = m_displayMode == DisplayMode::RawHex
                         || m_displayMode == DisplayMode::RawDec;
    const bool diffMode = (m_displayMode == DisplayMode::DeltaAbs
                           || m_displayMode == DisplayMode::DeltaPct)
                          && !m_originalData.isEmpty();
    QVector<QVector<double>> deltaV;
    double maxAbsDelta = 0.0;
    if (diffMode) {
        deltaV = QVector<QVector<double>>(rows, QVector<double>(cols, 0.0));
        const auto *oraw = reinterpret_cast<const uint8_t*>(m_originalData.constData());
        const int   olen = m_originalData.size();
        const ByteOrder cellBO = cellByteOrder(m_map, m_byteOrder);
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                if (!isVisualCell(r, c)) continue;
                const uint32_t off = visualCellOffset(r, c);
                const CodecResult original = MapValueCodec::decode(m_originalData, off, m_map, m_byteOrder);
                const double op = original.physicalValue;
                double d;
                if (m_displayMode == DisplayMode::DeltaPct)
                    d = (op != 0.0) ? (physV[r][c] - op) / std::fabs(op) * 100.0
                                    : (physV[r][c] == op ? 0.0
                                       : (physV[r][c] > op ? 100.0 : -100.0));
                else
                    d = physV[r][c] - op;
                deltaV[r][c] = d;
                maxAbsDelta = qMax(maxAbsDelta, std::fabs(d));
            }
        }
        if (maxAbsDelta <= 0.0) maxAbsDelta = 1.0;
    }

    // Stats label
    auto fmtN = [&](double v) { return scaled ? cm.formatValue(v) : QString::number(uint32_t(v)); };
    m_statsLabel->setText(
        tr("Rows: %1  Cols: %2  Min: %3  Max: %4  Range: %5%6")
            .arg(rows).arg(cols)
            .arg(fmtN(minP)).arg(fmtN(maxP)).arg(fmtN(maxP - minP))
            .arg(unit.isEmpty() ? QString() : "  " + unit));
    m_legend->setRange(fmtN(minP), fmtN(maxP) + (unit.isEmpty() ? QString() : " " + unit));
    m_legend->setVisible(m_heatEnabled && !diffMode);
    auto axisUnit = [](const AxisInfo &ax) {
        if (ax.hasScaling && !ax.scaling.unit.isEmpty()) return ax.scaling.unit;
        return ax.inputName == QLatin1String("NO_INPUT_QUANTITY") ? QString() : ax.inputName;
    };
    m_tableCard->setAxes(axisUnit(m_map.xAxis), axisUnit(m_map.yAxis));

    // Axis bar
    auto fmtAx = [](const AxisInfo &ax) -> QString {
        if (ax.inputName.isEmpty() || ax.inputName == "NO_INPUT_QUANTITY") return {};
        QString s = ax.inputName;
        if (ax.hasScaling && !ax.scaling.unit.isEmpty()) s += "  [" + ax.scaling.unit + "]";
        return s;
    };
    QString xU = fmtAx(m_map.xAxis), yU = fmtAx(m_map.yAxis);
    QString axisText;
    if (!xU.isEmpty()) axisText += "X:  " + xU;
    if (!xU.isEmpty() && !yU.isEmpty()) axisText += "        ";
    if (!yU.isEmpty()) axisText += "Y:  " + yU;
    if (!unit.isEmpty()) { if (!axisText.isEmpty()) axisText += "        "; axisText += "Z:  [" + unit + "]"; }
    if (m_showingOriginal) axisText += (axisText.isEmpty() ? "" : "     ·     ") + tr("ORIGINAL  (read-only)");
    m_axisBar->setText(axisText);
    m_axisBar->setVisible(!axisText.isEmpty());

    // Axis tick helper
    auto axLabel = [&](const AxisInfo &ax, int idx) -> QString {
        double rv = idx;
        bool have = false;
        if (!ax.fixedValues.isEmpty() && idx < ax.fixedValues.size()) {
            rv = ax.fixedValues[idx]; have = true;
        } else if (ax.hasPtsAddress) {
            uint32_t off = ax.ptsAddress + uint32_t(idx) * ax.ptsDataSize;
            if (off + ax.ptsDataSize <= uint32_t(dlen)) {
                rv = readRomValueAsDouble(raw, dlen, off, ax.ptsDataSize, axisByteOrder(ax, m_byteOrder), ax.ptsSigned);
                have = true;
            }
        }
        if (!have) return QString::number(idx);
        double phys = (ax.hasScaling && ax.scaling.type != CompuMethod::Type::Identical)
                      ? ax.scaling.toPhysical(rv) : rv;
        return ax.hasScaling ? ax.scaling.formatValue(phys) : QString::number(int(phys));
    };

    const auto *origRaw = reinterpret_cast<const uint8_t*>(m_originalData.constData());

    m_table->setUpdatesEnabled(false);
    m_table->clearContents();
    m_table->setRowCount(rows);
    m_table->setColumnCount(cols + 1);  // +1 right heat bar column

    for (int c = 0; c < cols; ++c)
        m_table->setHorizontalHeaderItem(c, new QTableWidgetItem(
            cols == nativeCols ? axLabel(m_map.xAxis, c) : QString::number(c)));
    m_table->setHorizontalHeaderItem(cols, new QTableWidgetItem(""));

    for (int r = 0; r < rows; ++r)
        m_table->setVerticalHeaderItem(r, new QTableWidgetItem(
            cols == nativeCols ? axLabel(m_map.yAxis, r) : QString::number(r)));

    for (int r = 0; r < rows; ++r) {
        double rowPct = 0;
        for (int c = 0; c < cols; ++c) {
            if (!isVisualCell(r, c)) {
                auto *blank = new QTableWidgetItem();
                blank->setFlags(blank->flags() & ~(Qt::ItemIsSelectable | Qt::ItemIsEditable));
                m_table->setItem(r, c, blank);
                continue;
            }
            const quint64  rv  = rawV[r][c];
            const double   pv  = physV[r][c];
            const double   pct = qBound(0.0, (pv - minP) / range, 1.0);
            rowPct += pct;

            bool modified = false;
            if (!m_showingOriginal && !m_originalData.isEmpty()) {
                const uint32_t origOff = visualCellOffset(r, c);
                modified = m_originalData.mid(int(origOff), m_cellSize)
                    != src.mid(int(origOff), m_cellSize);
            }

            QColor bg, fg;
            QString display, fullVal;

            if (diffMode) {
                // Cell shows the signed difference from the original ROM;
                // colored green (increase) / red (decrease), intensity by
                // magnitude relative to the largest change in the map.
                const double d = deltaV[r][c];
                if (m_displayMode == DisplayMode::DeltaPct)
                    display = QString("%1%2%").arg(d > 0 ? "+" : "").arg(d, 0, 'f', 1);
                else if (scaled)
                    display = (d > 0 ? "+" : d < 0 ? "-" : "") + cm.formatValue(std::fabs(d));
                else
                    display = (d > 0 ? "+" : "") + QString::number((qlonglong)std::llround(d));
                fullVal = display;

                const double inten = qBound(0.18, std::fabs(d) / maxAbsDelta, 1.0);
                if (std::fabs(d) >= 1e-9)                    // no colour: unchanged
                    bg = Theme::blend(Theme::tone(d > 0 ? Theme::Tone::Good : Theme::Tone::Bad, true),
                                      Theme::surface(), (Theme::isLight() ? 0.10 : 0.22) + 0.38 * inten);
                fg = AppConfig::instance().colors.mapCellText;
            } else {
                bg = heatColor(pct);
                const int luma = bg.red()*299 + bg.green()*587 + bg.blue()*114;
                fg = (luma > 100000) ? QColor(0x0d,0x0d,0x0d) : QColor(0xf5,0xf5,0xf5);
                const CodecResult current = MapValueCodec::decode(src,
                    visualCellOffset(r, c),
                    m_map, m_byteOrder);
                if (rawMode) {
                    display = MapValueCodec::formatRaw(current, m_map,
                        m_displayMode == DisplayMode::RawHex);
                    fullVal = display;
                } else {
                    display = MapValueCodec::formatPhysical(current, m_map);
                    fullVal = display + (unit.isEmpty() ? QString() : " " + unit);
                }
            }

            auto *item = new QTableWidgetItem(display);
            if (bg.isValid()) item->setBackground(bg);
            item->setForeground(fg);
            item->setTextAlignment(Qt::AlignCenter);
            item->setData(Qt::UserRole,     pct);
            item->setData(Qt::UserRole + 1, modified);
            item->setData(Qt::UserRole + 2, false);   // pending flag — set by inline editor
            item->setToolTip(
                tr("[row %1, col %2]  =  %3  (raw 0x%4)")
                    .arg(r).arg(c).arg(fullVal)
                    .arg(rv, 0, 16).toUpper());
            m_table->setItem(r, c, item);
        }

        // Right-side row bar visualization (OLS style)
        double rowAvgPct = rowPct / qMax(1, cols);
        auto *bar = new QTableWidgetItem();
        bar->setBackground(QColor(0x0d, 0x11, 0x17)); // dark background
        bar->setData(Qt::UserRole, rowAvgPct);
        bar->setFlags(bar->flags() & ~(Qt::ItemIsSelectable | Qt::ItemIsEditable));
        m_table->setItem(r, cols, bar);
    }

    // Column widths
    m_table->resizeColumnsToContents();
    const bool hasX = m_map.xAxis.hasValues();
    const int minW = Theme::px(hasX ? 60 : 52), maxW = Theme::px(hasX ? 92 : 84);
    m_table->horizontalHeader()->ensurePolished();
    const QFontMetrics headFont(m_table->horizontalHeader()->font());
    for (int c = 0; c < cols; ++c) {
        const QTableWidgetItem *head = m_table->horizontalHeaderItem(c);
        const int need = head ? headFont.horizontalAdvance(head->text()) + 16 : 0;
        m_table->setColumnWidth(c, qBound(minW, qMax(need, m_table->columnWidth(c)), maxW));
    }
    // Bar column: proportional width (~40-60px)
    m_table->setColumnWidth(cols, 64);
    m_table->horizontalHeader()->setSectionResizeMode(cols, QHeaderView::Fixed);
    m_table->setItemDelegateForColumn(cols, new RowBarDelegate(m_table));
    m_table->verticalHeader()->setMinimumWidth(Theme::px(m_map.yAxis.hasValues() ? 78 : 44));

    // In a difference view the per-cell sign tints live in BackgroundRole,
    // which the delegate only paints when heat coloring is on — so force it
    // on and lock the Heat toggle while the diff view is active.
    if (auto *d = static_cast<MapCellDelegate*>(m_table->itemDelegate()))
    {
        d->heatEnabled = m_heatEnabled || diffMode;
        d->ownColors = diffMode;
    }
    if (m_btnHeat) m_btnHeat->setEnabled(!diffMode);

    m_table->setUpdatesEnabled(true);

    if (m_btn3D->isChecked()) m_map3d->showMap(m_data, m_map);
    updateStatusBar();
}

// ═══════════════════════════════════════════════════════════════════════════════
// writeCell — write one physical value, return CellEdit for undo
// ═══════════════════════════════════════════════════════════════════════════════
CellEdit MapEditorView::writeCell(int row, int col, double newPhys)
{
    const CodecResult encoded = MapValueCodec::physicalToBytes(newPhys, m_map, m_byteOrder);
    if (!encoded.isUsable()) return {};
    return writeCellBytes(row, col, encoded.rawBytes);
}

CellEdit MapEditorView::writeCellBytes(int row, int col, const QByteArray &newBytes)
{
    const uint32_t offset = visualCellOffset(row, col);
    if (newBytes.size() != m_cellSize || int(offset) + m_cellSize > m_data.size())
        return {};
    const QByteArray oldBytes = m_data.mid(int(offset), m_cellSize);
    if (oldBytes == newBytes) return {};
    m_data.replace(int(offset), m_cellSize, newBytes);
    if (!m_syncProject)
        emit romPatchReady(offset, newBytes);
    return {offset, oldBytes, newBytes};
}

CellEdit MapEditorView::writeRawCell(int row, int col, uint32_t newRaw)
{
    // Keyboard stepping already holds a storage bit pattern. Preserve those
    // bits (especially two's-complement signed values) rather than parsing it
    // as a positive decimal raw value.
    const CodecResult encoded = MapValueCodec::parseRaw(
        QStringLiteral("0x%1").arg(newRaw, m_cellSize * 2, 16, QChar('0')),
        m_map, m_byteOrder, true);
    if (!encoded.isUsable()) return {};
    return writeCellBytes(row, col, encoded.rawBytes);
}

// ═══════════════════════════════════════════════════════════════════════════════
// Shared-undo wiring
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::setProject(Project *project)
{
    m_syncProject = project;
    if (m_syncProject) {
        connect(m_syncProject, &Project::romPatched,
                this, [this](int, int) { reloadFromProject(); });
        connect(m_syncProject, &Project::romUndoStateChanged,
                this, &MapEditorView::updateUndoRedoButtons);
        connect(m_syncProject, &QObject::destroyed, this, [this]{
            m_syncProject = nullptr;
            updateUndoRedoButtons();
        });
    }
    updateUndoRedoButtons();
}

void MapEditorView::commitBatch(const EditBatch &batch)
{
    if (batch.isEmpty()) return;

    if (m_syncProject) {
        QVector<CellEdit> ordered = batch;
        std::sort(ordered.begin(), ordered.end(), [](const CellEdit &a, const CellEdit &b) {
            return a.offset < b.offset;
        });
        QVector<QPair<int, QByteArray>> patches;
        for (const auto &e : ordered) {
            if (!e.newBytes.isEmpty() && int(e.offset) + e.newBytes.size() <= m_data.size())
            {
                // Coalesce exactly adjacent selected cells in storage order.
                // Gaps remain separate, so an L-shaped/sparse 2D selection
                // can never overwrite an unselected intermediate byte.
                if (!patches.isEmpty()
                    && patches.last().first + patches.last().second.size() == int(e.offset)) {
                    patches.last().second += e.newBytes;
                } else {
                    patches.append({int(e.offset), e.newBytes});
                }
            }
        }
        m_syncProject->applyRomPatches(patches, tr("Map edit"));
    } else {
        pushUndo(batch);
    }
}

void MapEditorView::reloadFromProject()
{
    if (!m_syncProject) return;
    if (m_syncProject->currentData.isEmpty()) return;
    m_data = m_syncProject->currentData;
    cancelInlineEditor();
    rebuildTablePreservingGridState();
    updateUndoRedoButtons();
}

void MapEditorView::rebuildTablePreservingGridState()
{
    struct Cell { int row; int column; };
    QVector<Cell> selected;
    selected.reserve(m_table->selectedItems().size());
    for (const auto *item : m_table->selectedItems())
        selected.append({item->row(), item->column()});

    const QModelIndex current = m_table->currentIndex();
    const int verticalScroll = m_table->verticalScrollBar()->value();
    const int horizontalScroll = m_table->horizontalScrollBar()->value();

    buildTable();

    QItemSelectionModel *selectionModel = m_table->selectionModel();
    if (selectionModel) {
        QSignalBlocker block(selectionModel);
        selectionModel->clearSelection();
        for (const Cell &cell : selected) {
            const QModelIndex index = m_table->model()->index(cell.row, cell.column);
            if (index.isValid())
                selectionModel->select(index, QItemSelectionModel::Select);
        }
        if (current.isValid()) {
            const QModelIndex index = m_table->model()->index(current.row(), current.column());
            if (index.isValid())
                selectionModel->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
        }
    }

    m_table->verticalScrollBar()->setValue(verticalScroll);
    m_table->horizontalScrollBar()->setValue(horizontalScroll);
    updateStatusBar();
}

// ═══════════════════════════════════════════════════════════════════════════════
// applyBatchOp — bulk operation via the Δ input
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::applyBatchOp(int mode)
{
    if (isReadOnlyView()) return;
    cancelInlineEditor();

    bool ok;
    double delta = m_deltaInput->text().trimmed().toDouble(&ok);
    if (!ok) {
        if (mode == 2 && m_deltaInput->text().trimmed().isEmpty()) delta = 0.0;
        else return;
    }
    const QVector<QPoint> cells = selectedNativeCells();
    if (cells.isEmpty()) return;

    BatchEdit::Request request;
    request.op = mode == 0 ? BatchEdit::Op::Percent
               : mode == 1 ? BatchEdit::Op::Add : BatchEdit::Op::Set;
    request.value = delta;
    const BatchEdit::Result result =
        BatchEdit::compute(m_data, m_originalData, m_map, m_byteOrder, request, cells);
    if (!result.changed) return;

    if (result.clamped && QMessageBox::question(
            this, tr("Clamp selected cells"),
            tr("One or more calculated values exceed this cell type's range and will be clamped. Continue?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    commitCells(result.cells);
}

void MapEditorView::editSelectionWithFormula()
{
    if (isReadOnlyView()) return;
    cancelInlineEditor();
    BatchEditDlg dlg(m_data, m_originalData, m_byteOrder, {m_map}, selectedNativeCells(), this);
    dlg.setOperation(BatchEdit::Op::Formula);
    if (dlg.exec() == QDialog::Accepted) commitCells(dlg.results().first().cells);
}

void MapEditorView::editAxis()
{
    // An axis can belong to several maps, so this needs the project document.
    if (isReadOnlyView() || !m_syncProject) return;
    cancelInlineEditor();
    AxisEditDlg dlg(m_data, m_byteOrder, m_syncProject->maps, m_map, this);
    if (dlg.exec() == QDialog::Accepted)
        m_syncProject->applyRomPatches(dlg.patches(), tr("Edit axis — %1").arg(m_map.name));
}

QVector<QPoint> MapEditorView::selectedNativeCells() const
{
    const int nativeCols = qMax(1, m_map.dimensions.x);
    QVector<QPoint> cells;
    for (auto *it : m_table->selectedItems()) {
        if (!isVisualCell(it->row(), it->column())) continue;
        const int index = it->row() * displayColumns() + it->column();
        cells.append(QPoint(index % nativeCols, index / nativeCols));
    }
    return cells;
}

void MapEditorView::commitCells(const QVector<BatchEdit::Cell> &cells)
{
    EditBatch batch;
    for (const auto &c : cells) {
        if (c.newBytes == c.oldBytes) continue;
        m_data.replace(int(c.offset), int(c.newBytes.size()), c.newBytes);
        if (!m_syncProject) emit romPatchReady(c.offset, c.newBytes);
        batch.append({c.offset, c.oldBytes, c.newBytes});
    }
    commitBatch(batch);
    if (!m_syncProject) rebuildTablePreservingGridState();
    emit editBatchDone();
}

bool MapEditorView::isReadOnlyView() const
{
    return m_showingOriginal || m_displayMode == DisplayMode::DeltaAbs
        || m_displayMode == DisplayMode::DeltaPct;
}

double MapEditorView::cellPhys(int row, int col) const
{
    return MapValueCodec::decode(m_data, visualCellOffset(row, col), m_map, m_byteOrder).physicalValue;
}

// ═══════════════════════════════════════════════════════════════════════════════
// interpolateSelection — bilinear fill of the selected rectangle from its corners
//   • block (≥3 along one axis): bilinear from the four corners
//   • single row / column:       linear between the two ends
// The corner (anchor) cells are preserved; everything between is recomputed.
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::interpolateSelection()
{
    if (isReadOnlyView()) return;
    cancelInlineEditor();

    const int cols = displayColumns();

    // Bounding rectangle of the current selection (data cells only)
    int r0 = -1, r1 = -1, c0 = -1, c1 = -1;
    for (auto *it : m_table->selectedItems()) {
        if (!isVisualCell(it->row(), it->column())) continue;   // heat/empty cell
        const int r = it->row(), c = it->column();
        if (r0 < 0) { r0 = r1 = r; c0 = c1 = c; }
        else { r0 = qMin(r0, r); r1 = qMax(r1, r); c0 = qMin(c0, c); c1 = qMax(c1, c); }
    }
    if (r0 < 0) return;   // nothing selected

    const int nr = r1 - r0 + 1;
    const int nc = c1 - c0 + 1;
    if (nr < 3 && nc < 3) {
        // A 2×2 (or smaller) block is all corners — nothing to fill.
        m_statusBar->setText(
            tr("Interpolate needs at least 3 cells across a row, column, or block."));
        return;
    }

    const double v00 = cellPhys(r0, c0);   // top-left
    const double v01 = cellPhys(r0, c1);   // top-right
    const double v10 = cellPhys(r1, c0);   // bottom-left
    const double v11 = cellPhys(r1, c1);   // bottom-right

    EditBatch batch;
    for (int r = r0; r <= r1; ++r) {
        const double t = (nr > 1) ? double(r - r0) / (nr - 1) : 0.0;
        for (int c = c0; c <= c1; ++c) {
            // Keep the four corner anchors exactly as they are.
            if ((r == r0 || r == r1) && (c == c0 || c == c1)) continue;
            const double u = (nc > 1) ? double(c - c0) / (nc - 1) : 0.0;
            const double top = v00 + (v01 - v00) * u;
            const double bot = v10 + (v11 - v10) * u;
            const double val = top + (bot - top) * t;
            batch.append(writeCell(r, c, val));
        }
    }
    if (batch.isEmpty()) return;

    commitBatch(batch);
    if (!m_syncProject) rebuildTablePreservingGridState();
    emit editBatchDone();
}

// ═══════════════════════════════════════════════════════════════════════════════
// Inline editor
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::openInlineEditor(const QString &prefill)
{
    if (isReadOnlyView() || m_btn3D->isChecked()) return;

    QTableWidgetItem *cur = m_table->currentItem();
    if (!cur) return;

    if (!isVisualCell(cur->row(), cur->column())) return;

    m_editRow = cur->row();
    m_editCol = cur->column();

    // Mark all selected data cells as "pending"
    markPendingCells(true);

    // Pre-fill with current value (unless a typed character was provided)
    const bool rawHex = m_displayMode == DisplayMode::RawHex;
    const bool rawDec = m_displayMode == DisplayMode::RawDec;
    m_inlineEdit->setValidator(rawHex ? nullptr
        : m_inlineEdit->findChild<QDoubleValidator *>());
    if (prefill.isEmpty()) {
        const uint32_t off = visualCellOffset(m_editRow, m_editCol);
        const CodecResult value = MapValueCodec::decode(m_data, off, m_map, m_byteOrder);
        m_inlineEdit->setText(rawHex ? MapValueCodec::formatRaw(value, m_map, true)
            : rawDec ? MapValueCodec::formatRaw(value, m_map, false)
                     : MapValueCodec::formatPhysical(value, m_map));
        m_inlineEdit->selectAll();
    } else {
        m_inlineEdit->setText(prefill);
        m_inlineEdit->setCursorPosition(prefill.length());
    }

    repositionInlineEditor();
    m_inlineEdit->show();
    m_inlineEdit->setFocus();
    m_editOpen = true;
    updateStatusBar();
}

void MapEditorView::repositionInlineEditor()
{
    // May be called before m_editOpen is set — always reposition if row/col are valid
    if (m_editRow < 0 || m_editCol < 0) return;
    QTableWidgetItem *cur = m_table->item(m_editRow, m_editCol);
    if (!cur) return;
    QRect r = m_table->visualItemRect(cur);
    if (r.isValid())
        m_inlineEdit->setGeometry(r.adjusted(-1, -1, 1, 1));
}

void MapEditorView::markPendingCells(bool mark)
{
    for (auto *it : m_table->selectedItems()) {
        if (isVisualCell(it->row(), it->column()))
            it->setData(Qt::UserRole + 2, mark);
    }
    m_table->viewport()->update();
}

void MapEditorView::commitInlineEditor(int dCol, int dRow)
{
    if (!m_editOpen) return;

    const bool rawHex = m_displayMode == DisplayMode::RawHex;
    const bool rawDec = m_displayMode == DisplayMode::RawDec;
    CodecResult encoded;
    if (rawHex || rawDec) {
        encoded = MapValueCodec::parseRaw(m_inlineEdit->text(), m_map, m_byteOrder, rawHex);
    } else {
        bool ok = false;
        const double newPhys = QLocale::c().toDouble(m_inlineEdit->text().trimmed(), &ok);
        if (ok) encoded = MapValueCodec::physicalToBytes(newPhys, m_map, m_byteOrder);
    }
    if (!encoded.isUsable()) {
        // Empty input is a valid intermediate QLineEdit state, but it is not a
        // value.  Keep the editor open so the user can correct it; never turn
        // an invalid entry into a cancelled or accidental calibration change.
        m_statusBar->setText(tr("Enter a finite numeric value, or press Esc to cancel."));
        m_inlineEdit->setFocus();
        return;
    }
    if (encoded.needsConfirmation()
        && QMessageBox::question(this, tr("Clamp cell value"),
            tr("The entered value exceeds this cell's range and will be clamped. Continue?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        m_inlineEdit->setFocus();
        return;
    }

    // Hide editor before writes (prevents visual glitch)
    m_editOpen = false;
    m_inlineEdit->hide();

    const int cols = displayColumns();

    // Collect selected data cells
    QList<QTableWidgetItem*> selItems = m_table->selectedItems();
    QVector<QTableWidgetItem*> targets;
    for (auto *it : selItems)
        if (isVisualCell(it->row(), it->column())) targets.append(it);

    if (targets.isEmpty()) {
        // Fallback: just write current cell
        auto *cur = m_table->item(m_editRow, m_editCol);
        if (cur) targets.append(cur);
    }

    EditBatch batch;
    for (auto *it : targets) {
        const CellEdit edit = writeCellBytes(it->row(), it->column(), encoded.rawBytes);
        if (!edit.newBytes.isEmpty()) batch.append(edit);
    }

    commitBatch(batch);
    if (!m_syncProject) rebuildTablePreservingGridState();
    emit editBatchDone();

    // Navigate after commit
    if (dCol != 0 || dRow != 0) {
        int nr = qBound(0, m_editRow + dRow, lastDataRow());
        int nc = qBound(0, m_editCol + dCol, lastDataCol());
        m_table->setCurrentCell(nr, nc);
        m_table->scrollToItem(m_table->item(nr, nc));
        openInlineEditor();
    } else {
        m_table->setFocus();
        updateStatusBar();
    }
}

void MapEditorView::cancelInlineEditor()
{
    if (!m_editOpen) return;
    m_editOpen = false;
    m_inlineEdit->hide();
    markPendingCells(false);
    m_table->setFocus();
    updateStatusBar();
}

// ═══════════════════════════════════════════════════════════════════════════════
// Table-level keyboard helpers
// ═══════════════════════════════════════════════════════════════════════════════
int MapEditorView::displayColumns() const
{
    return qBound(1, m_displayColumns > 0 ? m_displayColumns : m_map.dimensions.x, 256);
}

bool MapEditorView::isVisualCell(int row, int col) const
{
    if (row < 0 || col < 0 || col >= displayColumns()) return false;
    const qint64 index = qint64(row) * displayColumns() + col;
    return index >= 0 && index < qint64(qMax(1, m_map.dimensions.x)) * qMax(1, m_map.dimensions.y);
}

uint32_t MapEditorView::visualCellOffset(int row, int col) const
{
    if (!isVisualCell(row, col)) return std::numeric_limits<uint32_t>::max();
    const int nativeCols = qMax(1, m_map.dimensions.x);
    const int nativeRows = qMax(1, m_map.dimensions.y);
    const int index = row * displayColumns() + col;
    const int nativeRow = index / nativeCols;
    const int nativeCol = index % nativeCols;
    const int storageIndex = m_map.columnMajor
        ? nativeCol * nativeRows + nativeRow : index;
    return m_map.cellDataStart() + uint32_t(storageIndex) * m_cellSize;
}

int MapEditorView::firstDataCol() const { return 0; }
int MapEditorView::lastDataCol()  const { return qMax(0, m_table->columnCount() - 2); }
int MapEditorView::firstDataRow() const { return 0; }
int MapEditorView::lastDataRow()  const { return qMax(0, m_table->rowCount() - 1); }

void MapEditorView::navigateCell(int dRow, int dCol, bool extend)
{
    auto *cur = m_table->currentItem();
    if (!cur) return;

    const int fCol = firstDataCol(), lCol = lastDataCol();
    const int fRow = firstDataRow(), lRow = lastDataRow();

    int r = cur->row() + dRow;
    int c = cur->column() + dCol;

    // Left/Right wrap across rows
    if (dCol != 0 && dRow == 0) {
        if (c > lCol) { c = fCol; r = qMin(r + 1, lRow); }
        else if (c < fCol) { c = lCol; r = qMax(r - 1, fRow); }
    }

    r = qBound(fRow, r, lRow);
    c = qBound(fCol, c, lCol);

    if (extend) {
        m_table->setCurrentCell(r, c,
            QItemSelectionModel::Select | QItemSelectionModel::Current);
    } else {
        m_table->setCurrentCell(r, c);
    }
    auto *item = m_table->item(r, c);
    if (item) m_table->scrollToItem(item);
}

void MapEditorView::incrementSelectedCells(int delta)
{
    if (isReadOnlyView()) return;

    const bool scaled = m_map.hasScaling
                        && m_map.scaling.type != CompuMethod::Type::Identical;
    const CompuMethod &cm = m_map.scaling;

    struct Sel { int row, col; };
    QVector<Sel> sel;
    for (auto *it : m_table->selectedItems())
        if (isVisualCell(it->row(), it->column())) sel.append({it->row(), it->column()});
    if (sel.isEmpty()) return;

    // WinOLS treats +/- as an engineering-value step.  A formatted map with
    // two decimals steps by 0.01, for example, rather than by one physical
    // unit.  Keep the same automatic precision rule as formatValue().
    auto displayPrecision = [&cm, scaled]() {
        if (!scaled) return 0;
        if (!cm.format.isEmpty()) {
            const int dot = cm.format.indexOf('.');
            if (dot >= 0) {
                int end = dot + 1;
                while (end < cm.format.size() && cm.format[end].isDigit()) ++end;
                return qBound(0, cm.format.mid(dot + 1, end - dot - 1).toInt(), 100);
            }
        }
        if (cm.type == CompuMethod::Type::Linear && cm.linA != 0.0 && cm.linA != 1.0)
            return qBound(0, int(std::floor(-std::log10(std::abs(cm.linA)))), 3);
        return 0;
    };
    const double engineeringStep = std::pow(10.0, -displayPrecision());
    const double requestedDelta = double(delta) * engineeringStep;

    // Float and 64-bit cells do not fit the legacy integer neighbour probe.
    // Route them through the codec instead; it preserves byte order, rejects
    // non-finite results, and keeps the entire selection one transaction.
    if (m_cellSize > 4 || MapValueCodec::isFloatingPoint(m_map)) {
        EditBatch floatBatch;
        for (const auto &s : sel) {
            const CellEdit edit = writeCell(s.row, s.col,
                cellPhys(s.row, s.col) + requestedDelta);
            if (!edit.newBytes.isEmpty()) floatBatch.append(edit);
        }
        if (floatBatch.isEmpty()) return;
        commitBatch(floatBatch);
        if (!m_syncProject) rebuildTablePreservingGridState();
        emit editBatchDone();
        return;
    }

    const int bits = m_cellSize * 8;
    const qint64 minStored = m_map.dataSigned ? -(qint64(1) << (bits - 1)) : 0;
    const qint64 maxStored = m_map.dataSigned ?  (qint64(1) << (bits - 1)) - 1
                                               :  (qint64(1) << bits) - 1;
    auto storageValue = [this](uint32_t bitsValue) -> qint64 {
        if (!m_map.dataSigned) return qint64(bitsValue);
        if (m_cellSize == 1) return qint8(bitsValue);
        if (m_cellSize == 4) return qint32(bitsValue);
        return qint16(bitsValue);
    };

    EditBatch batch;
    for (const auto &s : sel) {
        const uint32_t off = visualCellOffset(s.row, s.col);
        const auto *raw = reinterpret_cast<const uint8_t*>(m_data.constData());
        const ByteOrder cellBO = cellByteOrder(m_map, m_byteOrder);
        uint32_t rv = readRomValue(raw, m_data.size(), off, m_cellSize, cellBO);
        double sv = m_map.dataSigned ? readRomValueAsDouble(raw, m_data.size(), off, m_cellSize, cellBO, true) : double(rv);
        double phys = scaled ? cm.toPhysical(sv) : sv;
        const double targetPhys = phys + requestedDelta;
        const double rawTarget = scaled ? cm.toRaw(targetPhys) : targetPhys;

        uint32_t candidateRaw;
        if (m_map.dataSigned) {
            candidateRaw = uint32_t(int32_t(qBound(double(minStored), std::round(rawTarget), double(maxStored))));
        } else {
            candidateRaw = uint32_t(qBound(0.0, std::round(rawTarget), double(maxStored)));
        }

        // A converted integer can be different in storage yet still move the
        // displayed value the wrong way for a negative/non-linear conversion.
        // Accept only a representable value that advances in the requested
        // engineering direction.
        const double epsilon = 1e-12 * qMax(1.0, std::abs(phys));
        auto advancesRequestedDirection = [&](uint32_t rawBits) {
            const double candidateStored = double(storageValue(rawBits));
            const double candidatePhys = scaled ? cm.toPhysical(candidateStored) : candidateStored;
            if (!std::isfinite(candidatePhys)) return false;
            return requestedDelta > 0.0 ? candidatePhys > phys + epsilon
                                        : candidatePhys < phys - epsilon;
        };

        if (candidateRaw != rv && !advancesRequestedDirection(candidateRaw))
            candidateRaw = rv;

        // WinOLS does not let scaling quantisation turn a non-zero +/- command
        // into a silent no-op.  Probe the adjacent representable raw values and
        // choose the one that moves physical value towards the requested step.
        if (candidateRaw == rv && requestedDelta != 0.0) {
            const qint64 currentStored = storageValue(rv);
            uint32_t bestRaw = rv;
            double bestDistance = std::numeric_limits<double>::infinity();
            for (const qint64 neighbour : {currentStored - 1, currentStored + 1}) {
                if (neighbour < minStored || neighbour > maxStored) continue;
                const uint32_t neighbourBits = uint32_t(neighbour);
                if (!advancesRequestedDirection(neighbourBits)) continue;
                const double neighbourPhys = scaled ? cm.toPhysical(double(neighbour)) : double(neighbour);
                const double distance = std::abs(targetPhys - neighbourPhys);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    bestRaw = neighbourBits;
                }
            }
            candidateRaw = bestRaw;
        }

        if (candidateRaw != rv)
            batch.append(writeRawCell(s.row, s.col, candidateRaw));
    }

    if (batch.isEmpty()) return;
    commitBatch(batch);
    if (!m_syncProject) rebuildTablePreservingGridState();
    emit editBatchDone();
}

bool MapEditorView::incrementGridSelectionFromMenu(int delta)
{
    // A 3D map command intentionally remains on MainWindow's whole-map path:
    // its view has no grid selection. Only the visible table can own a
    // selection-scoped menu increment.
    if (!isVisible() || m_stack->currentIndex() != 0)
        return false;

    bool hasDataCell = false;
    for (const auto *item : m_table->selectedItems()) {
        if (item && isVisualCell(item->row(), item->column())) {
            hasDataCell = true;
            break;
        }
    }
    if (!hasDataCell)
        return false;

    // Treat a selected read-only / saturated cell as handled too. Falling
    // through would make MainWindow apply the edit to the full map instead.
    incrementSelectedCells(delta);
    return true;
}

void MapEditorView::deleteSelectedCells()
{
    if (isReadOnlyView()) return;

    struct Sel { int row, col; };
    QVector<Sel> sel;
    for (auto *it : m_table->selectedItems())
        if (isVisualCell(it->row(), it->column())) sel.append({it->row(), it->column()});
    if (sel.isEmpty()) return;

    EditBatch batch;
    for (const auto &s : sel)
        batch.append(writeCell(s.row, s.col, 0.0));

    commitBatch(batch);
    if (!m_syncProject) rebuildTablePreservingGridState();
    emit editBatchDone();
}

void MapEditorView::copySelectionToClipboard()
{
    QStringList rows;
    int prevRow = -1;
    QStringList rowVals;
    const auto sel = m_table->selectedItems();
    for (auto *it : sel) {
        if (!isVisualCell(it->row(), it->column())) continue; // skip heat/empty cell
        if (it->row() != prevRow && prevRow != -1) {
            rows << rowVals.join('\t');
            rowVals.clear();
        }
        rowVals << it->text();
        prevRow = it->row();
    }
    if (!rowVals.isEmpty()) rows << rowVals.join('\t');
    QApplication::clipboard()->setText(rows.join('\n'));
}

void MapEditorView::pasteFromClipboard()
{
    if (isReadOnlyView()) return;

    const QString text = QApplication::clipboard()->text().trimmed();
    if (text.isEmpty()) return;

    // Determine top-left corner from current cell
    auto *cur = m_table->currentItem();
    if (!cur) return;
    int startRow = cur->row();
    int startCol = cur->column();
    if (!isVisualCell(startRow, startCol)) return;

    // Parse clipboard as rows of tab-delimited values
    const QStringList lines = text.split('\n');
    EditBatch batch;
    bool clamped = false;
    for (int dr = 0; dr < lines.size(); ++dr) {
        int r = startRow + dr;
        if (r > lastDataRow()) break;
        const QStringList vals = lines[dr].split('\t');
        for (int dc = 0; dc < vals.size(); ++dc) {
            int c = startCol + dc;
            if (c > lastDataCol() || !isVisualCell(r, c)) break;
            CodecResult encoded;
            if (m_displayMode == DisplayMode::RawHex
                || m_displayMode == DisplayMode::RawDec) {
                encoded = MapValueCodec::parseRaw(vals[dc], m_map, m_byteOrder,
                    m_displayMode == DisplayMode::RawHex);
            } else {
                bool ok = false;
                const double value = QLocale::c().toDouble(vals[dc].trimmed(), &ok);
                if (!ok) continue;
                encoded = MapValueCodec::physicalToBytes(value, m_map, m_byteOrder);
            }
            if (!encoded.isUsable()) continue;
            clamped |= encoded.needsConfirmation();
            batch.append(writeCellBytes(r, c, encoded.rawBytes));
        }
    }

    if (!batch.isEmpty() && clamped && QMessageBox::question(
            this, tr("Clamp pasted cells"),
            tr("One or more pasted values exceed this cell type's range and will be clamped. Continue?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    if (!batch.isEmpty()) {
        commitBatch(batch);
        if (!m_syncProject) rebuildTablePreservingGridState();
        emit editBatchDone();
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
// eventFilter — keyboard handling for table and inline editor
// ═══════════════════════════════════════════════════════════════════════════════
bool MapEditorView::event(QEvent *event)
{
    if (event->type() == QEvent::WindowActivate || event->type() == QEvent::FocusIn)
        emit activated(this);
    return QWidget::event(event);
}

bool MapEditorView::eventFilter(QObject *obj, QEvent *ev)
{
    if ((obj == m_table || obj == m_table->viewport())
        && ev->type() == QEvent::FocusIn) {
        emit activated(this);
    }
    // QAction shortcuts are resolved before the corresponding KeyPress.  The
    // main window also owns +/- shortcuts, but when the map grid has focus
    // they must belong to this selection, not the waveform/hex dispatcher.
    if (ev->type() == QEvent::ShortcutOverride
        && (obj == m_table || obj == m_table->viewport()) && !m_editOpen) {
        auto *ke = static_cast<QKeyEvent*>(ev);
        if (ke->key() == Qt::Key_Plus || ke->key() == Qt::Key_Equal
            || ke->key() == Qt::Key_Minus) {
            ke->accept();
            return true;
        }
    }

    if (ev->type() != QEvent::KeyPress)
        return QWidget::eventFilter(obj, ev);

    auto *ke = static_cast<QKeyEvent*>(ev);

    // ── Inline editor key handling ────────────────────────────────────────────
    if (obj == m_inlineEdit) {
        switch (ke->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            commitInlineEditor(0, +1);   // confirm + move down (OLS convention)
            return true;
        case Qt::Key_Tab:
            commitInlineEditor(+1, 0);
            return true;
        case Qt::Key_Backtab:
            commitInlineEditor(-1, 0);
            return true;
        case Qt::Key_Up:
            commitInlineEditor(0, -1);
            return true;
        case Qt::Key_Down:
            commitInlineEditor(0, +1);
            return true;
        case Qt::Key_Escape:
            cancelInlineEditor();
            return true;
        default:
            break;
        }
        return false;
    }

    // ── Table key handling ────────────────────────────────────────────────────
    if (obj == m_table || obj == m_table->viewport()) {
        if (m_editOpen) return false;

        const bool shift = ke->modifiers() & Qt::ShiftModifier;
        const bool ctrl  = ke->modifiers() & Qt::ControlModifier;

        // ── Navigation keys ──────────────────────────────────────────────
        switch (ke->key()) {
        case Qt::Key_Left:
            navigateCell(0, -1, shift);
            return true;
        case Qt::Key_Right:
            navigateCell(0, +1, shift);
            return true;
        case Qt::Key_Up:
            navigateCell(-1, 0, shift);
            return true;
        case Qt::Key_Down:
            navigateCell(+1, 0, shift);
            return true;

        case Qt::Key_Home:
            if (ctrl)
                navigateCell(-(lastDataRow() + 1), -(lastDataCol() + 1), shift);
            else {
                auto *cur = m_table->currentItem();
                if (cur) {
                    int r = cur->row();
                    if (shift)
                        m_table->setCurrentCell(r, firstDataCol(),
                            QItemSelectionModel::Select | QItemSelectionModel::Current);
                    else
                        m_table->setCurrentCell(r, firstDataCol());
                    m_table->scrollToItem(m_table->item(r, firstDataCol()));
                }
            }
            return true;

        case Qt::Key_End:
            if (ctrl)
                navigateCell(lastDataRow() + 1, lastDataCol() + 1, shift);
            else {
                auto *cur = m_table->currentItem();
                if (cur) {
                    int r = cur->row();
                    if (shift)
                        m_table->setCurrentCell(r, lastDataCol(),
                            QItemSelectionModel::Select | QItemSelectionModel::Current);
                    else
                        m_table->setCurrentCell(r, lastDataCol());
                    m_table->scrollToItem(m_table->item(r, lastDataCol()));
                }
            }
            return true;

        case Qt::Key_PageUp: {
            int visRows = m_table->viewport()->height() / m_table->rowHeight(0);
            if (visRows < 1) visRows = 1;
            navigateCell(-visRows, 0, shift);
            return true;
        }
        case Qt::Key_PageDown: {
            int visRows = m_table->viewport()->height() / m_table->rowHeight(0);
            if (visRows < 1) visRows = 1;
            navigateCell(+visRows, 0, shift);
            return true;
        }

        // ── Tab / Shift+Tab ──────────────────────────────────────────────
        case Qt::Key_Tab:
            navigateCell(0, +1, false);
            return true;
        case Qt::Key_Backtab:
            navigateCell(0, -1, false);
            return true;

        // ── Editing shortcuts ────────────────────────────────────────────
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_F2:
            openInlineEditor();
            return true;

        case Qt::Key_Delete:
            deleteSelectedCells();
            return true;

        case Qt::Key_Backspace:
            openInlineEditor("0");
            return true;

        // ── +/- increment/decrement ──────────────────────────────────────
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            incrementSelectedCells(shift ? 10 : 1);
            return true;
        case Qt::Key_Minus:
            incrementSelectedCells(shift ? -10 : -1);
            return true;

        default:
            break;
        }

        // ── Ctrl+C / Ctrl+V / Ctrl+A ─────────────────────────────────────
        if (ke->matches(QKeySequence::Copy)) {
            copySelectionToClipboard();
            return true;
        }
        if (ke->matches(QKeySequence::Paste)) {
            pasteFromClipboard();
            return true;
        }
        if (ke->matches(QKeySequence::SelectAll)) {
            // Select all data cells, excluding the heat bar column
            const int fR = firstDataRow(), lR = lastDataRow();
            const int fC = firstDataCol(), lC = lastDataCol();
            m_table->clearSelection();
            QItemSelection sel(
                m_table->model()->index(fR, fC),
                m_table->model()->index(lR, lC));
            m_table->selectionModel()->select(sel, QItemSelectionModel::Select);
            return true;
        }

        // ── Numeric input opens the editor pre-seeded ────────────────────
        // Arbitrary printable text used to start the editor too, so pressing
        // a letter could leave an invalid word (for example "hello") on a
        // calibration cell. Values are numeric; reserve keyboard editing for
        // a plausible numeric first character and leave other keys untouched.
        if (!ke->text().isEmpty()
                && !(ke->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            const QChar first = ke->text().at(0);
            const bool rawHex = m_displayMode == DisplayMode::RawHex;
            const bool startsNumericValue = first.isDigit()
                || first == QLatin1Char('+') || first == QLatin1Char('-')
                || first == QLatin1Char('.') || first == QLatin1Char(',');
            const bool startsHexValue = first.isDigit() || first == QLatin1Char('x')
                || (first.toLower() >= QLatin1Char('a') && first.toLower() <= QLatin1Char('f'));
            if (!(rawHex ? startsHexValue : startsNumericValue))
                return true;
            openInlineEditor(ke->text());
            return true;
        }
    }

    return QWidget::eventFilter(obj, ev);
}

// ═══════════════════════════════════════════════════════════════════════════════
// Undo / Redo
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::undoEdit()
{
    if (m_syncProject) {
        cancelInlineEditor();
        m_syncProject->undoRomEdit();
        return;
    }
    if (m_undoStack.isEmpty()) return;
    cancelInlineEditor();
    EditBatch batch = m_undoStack.takeLast();
    for (const auto &e : batch) {
        if (int(e.offset) + e.oldBytes.size() > m_data.size()) continue;
        m_data.replace(int(e.offset), e.oldBytes.size(), e.oldBytes);
        emit romPatchReady(e.offset, e.oldBytes);
    }
    m_redoStack.append(batch);
    updateUndoRedoButtons();
    buildTable();
    emit editBatchDone();
}

void MapEditorView::redoEdit()
{
    if (m_syncProject) {
        cancelInlineEditor();
        m_syncProject->redoRomEdit();
        return;
    }
    if (m_redoStack.isEmpty()) return;
    cancelInlineEditor();
    EditBatch batch = m_redoStack.takeLast();
    for (const auto &e : batch) {
        if (int(e.offset) + e.newBytes.size() > m_data.size()) continue;
        m_data.replace(int(e.offset), e.newBytes.size(), e.newBytes);
        emit romPatchReady(e.offset, e.newBytes);
    }
    m_undoStack.append(batch);
    updateUndoRedoButtons();
    buildTable();
    emit editBatchDone();
}

void MapEditorView::pushUndo(const EditBatch &batch)
{
    if (batch.isEmpty()) return;
    m_undoStack.append(batch);
    m_redoStack.clear();
    updateUndoRedoButtons();
}

void MapEditorView::updateUndoRedoButtons()
{
    if (m_syncProject) {
        m_btnUndo->setEnabled(m_syncProject->canUndoRomEdit());
        m_btnRedo->setEnabled(m_syncProject->canRedoRomEdit());
        m_btnUndo->setToolTip(m_syncProject->canUndoRomEdit()
            ? tr("Undo  Ctrl+Z") : tr("Nothing to undo"));
        m_btnRedo->setToolTip(m_syncProject->canRedoRomEdit()
            ? tr("Redo  Ctrl+Y") : tr("Nothing to redo"));
        return;
    }
    m_btnUndo->setEnabled(!m_undoStack.isEmpty());
    m_btnRedo->setEnabled(!m_redoStack.isEmpty());
    m_btnUndo->setToolTip(m_undoStack.isEmpty()
        ? tr("Nothing to undo")
        : tr("Undo (%1 steps)  Ctrl+Z").arg(m_undoStack.size()));
    m_btnRedo->setToolTip(m_redoStack.isEmpty()
        ? tr("Nothing to redo")
        : tr("Redo (%1 steps)  Ctrl+Y").arg(m_redoStack.size()));
}

// ═══════════════════════════════════════════════════════════════════════════════
// updateStatusBar
// ═══════════════════════════════════════════════════════════════════════════════
void MapEditorView::updateStatusBar()
{
    if (m_editOpen) {
        int n = 0;
        for (auto *it : m_table->selectedItems())
            if (isVisualCell(it->row(), it->column())) ++n;
        m_statusBar->setText(
            n > 1
            ? tr("Editing  —  value will be written to %1 selected cells  ·  Enter confirm  ·  Tab next column  ·  ↑↓ next row  ·  Esc cancel").arg(n)
            : tr("Editing  —  Enter to confirm  ·  Tab next column  ·  ↑↓ next row  ·  Esc cancel"));
        return;
    }

    int n = 0;
    for (auto *it : m_table->selectedItems())
        if (isVisualCell(it->row(), it->column())) ++n;

    if (n == 0) {
        m_statusBar->setText(tr("Click a cell to select  ·  Shift+click or Ctrl+click for multi-select  ·  Enter or type to edit"));
    } else if (n == 1) {
        auto *it = m_table->currentItem();
        if (it && isVisualCell(it->row(), it->column()))
            m_statusBar->setText(tr("1 cell selected  [row %1, col %2]  ·  Enter or type to edit  ·  Ctrl+Z undo")
                .arg(it->row()).arg(it->column()));
    } else {
        m_statusBar->setText(
            tr("%1 cells selected  ·  Enter or type to set all to the same value  ·  Use Δ bar for +% or add  ·  Ctrl+Z undo").arg(n));
    }
}
