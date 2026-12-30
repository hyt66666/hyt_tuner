/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "theme.h"
#include "uiscale.h"
#include "uiwidgets.h"

#include <QApplication>
#include <QFile>
#include <QFontDatabase>
#include <QHash>
#include <QLabel>
#include <QRegularExpression>
#include <QSet>
#include <QWidget>

namespace {

struct Semantic { QColor soft[5]; QColor solid[5]; QColor faint; };

Semantic semanticFor(const AppColors &c)
{
    const bool light = c.uiBg.lightness() >= 128;
    Semantic s;
    if (light) {
        const QColor soft[] = { c.uiAccent, "#1a7f5a", "#c5303f", "#a85f06", "#6d4fc4" };
        for (int i = 0; i < 5; ++i) s.soft[i] = s.solid[i] = soft[i];
        s.faint = "#8a8a94";
    } else {
        const QColor soft[]  = { Theme::blend(Qt::white, c.uiAccent, 0.32),
                                 "#4fc592", "#ff7b86", "#f0a63c", "#b49cf6" };
        const QColor solid[] = { c.uiAccent, "#23805b", "#c23f4c", "#b0690c", "#6f52c4" };
        for (int i = 0; i < 5; ++i) { s.soft[i] = soft[i]; s.solid[i] = solid[i]; }
        s.faint = "#7c7c87";
    }
    return s;
}

const Semantic &semantic()
{
    static QRgb key[3] = {};
    static Semantic s;
    const AppColors &c = AppConfig::instance().colors;
    const QRgb now[3] = { c.uiBg.rgba(), c.uiAccent.rgba(), c.uiText.rgba() };
    if (!s.faint.isValid() || !std::equal(key, key + 3, now)) {
        s = semanticFor(c);
        std::copy(now, now + 3, key);
    }
    return s;
}

// Every colour the active theme uses itself: css() must leave those alone,
// because style sheets mix literals with values taken from AppConfig.
QList<QColor> paletteOf(const AppColors &c)
{
    QList<QColor> all = { c.uiBg, c.uiPanel, c.buttonBg, c.uiBorder, c.uiText, c.uiTextDim,
                          c.uiAccent, c.uiAccent.darker(112), c.uiAccent.darker(130),
                          c.topBarBg, c.toolbarBg, c.statusBarBg, c.treeBg, c.treeSelected,
                          c.buttonText, c.inputBg, c.inputBorder };
    const Semantic s = semanticFor(c);
    for (const QColor &x : s.soft)  all << x;
    for (const QColor &x : s.solid) all << x;
    all << s.faint;
    return all;
}

QColor withAlpha(QColor c, double a) { c.setAlphaF(float(qBound(0.0, a, 1.0))); return c; }

QColor convert(const QColor &in)
{
    const AppColors &c = AppConfig::instance().colors;
    const double a = in.alphaF();
    const QRgb rgb = in.rgb() & 0xffffff;
    if (rgb == 0 || (rgb == 0xffffff && a > 0.99)) return in;       // shadows, text on accents
    if (rgb == 0xffffff) return withAlpha(c.uiText, a);             // translucent highlight

    const double h = in.hslHueF() * 360.0, s = in.hslSaturationF(), l = in.lightnessF();
    const bool blue = h >= 185 && h < 255;
    const Theme::Tone tone = h < 15 || h >= 335 ? Theme::Tone::Bad
                           : h < 75  ? Theme::Tone::Attention
                           : h < 185 ? Theme::Tone::Good
                           : h < 255 ? Theme::Tone::Accent : Theme::Tone::Special;

    // Greys and the navy tints that served as greys.
    if (s < 0.25 || (blue && ((l < 0.155 && s < 0.7) || (l > 0.70 && s < 0.5) || l > 0.9))) {
        const QColor out = l < 0.085 ? c.uiBg
                         : l < 0.125 ? c.uiPanel
                         : l < 0.185 ? c.buttonBg
                         : l < 0.270 ? c.uiBorder
                         : l < 0.500 ? semantic().faint
                         : l < 0.680 ? c.uiTextDim : c.uiText;
        return withAlpha(out, a);
    }
    if (a < 0.99) {                                                  // translucent tints
        if (tone == Theme::Tone::Accent && a <= 0.25) return withAlpha(c.uiText, a * 0.35);
        return withAlpha(Theme::tone(tone), a * 0.8);
    }
    if (l < 0.30)                                                    // dark tinted surfaces
        return Theme::blend(Theme::tone(tone), c.uiPanel, Theme::isLight() ? 0.13 : 0.20);
    return Theme::tone(tone, l < 0.52);
}

} // namespace

namespace Theme {

bool isLight() { return AppConfig::instance().colors.uiBg.lightness() >= 128; }

QColor tone(Tone t, bool solid)
{
    return solid ? semantic().solid[int(t)] : semantic().soft[int(t)];
}

QColor faint() { return semantic().faint; }

QColor fill(double alpha)
{
    return withAlpha(AppConfig::instance().colors.uiText, isLight() ? alpha : alpha * 1.4);
}

QColor blend(const QColor &over, const QColor &under, double amount)
{
    return QColor::fromRgbF(float(over.redF()   * amount + under.redF()   * (1 - amount)),
                            float(over.greenF() * amount + under.greenF() * (1 - amount)),
                            float(over.blueF()  * amount + under.blueF()  * (1 - amount)));
}

QColor color(const QColor &literal)
{
    static QHash<QRgb, QColor> cache;
    static QSet<QRgb> own;
    static QRgb key[4] = {};
    const AppColors &c = AppConfig::instance().colors;
    const QRgb now[4] = { c.uiBg.rgba(), c.uiAccent.rgba(), c.uiPanel.rgba(), c.uiText.rgba() };
    if (own.isEmpty() || !std::equal(key, key + 4, now)) {
        std::copy(now, now + 4, key);
        cache.clear();
        own.clear();
        for (const QColor &x : paletteOf(c)) own.insert(x.rgb());
    }
    if (own.contains(literal.rgb())) return literal;
    auto it = cache.constFind(literal.rgba());
    if (it == cache.cend()) it = cache.insert(literal.rgba(), convert(literal));
    return it.value();
}

static QString cssName(const QColor &c)
{
    if (c.alpha() == 255) return c.name();
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue())
        .arg(QString::number(c.alphaF(), 'f', 3));
}

// Calls `replace` for each "#rrggbb" and "rgba(r,g,b,a)" and puts its result in.
template <typename F>
static QString mapColors(const QString &text, F replace)
{
    static const QRegularExpression re(QStringLiteral(
        "#([0-9a-fA-F]{6})\\b|rgba?\\(\\s*(\\d+)\\s*,\\s*(\\d+)\\s*,\\s*(\\d+)\\s*(?:,\\s*([\\d.]+)\\s*)?\\)"));
    QString out;
    qsizetype last = 0;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        QColor in;
        if (m.capturedLength(1)) in = QColor(m.captured(0));
        else {
            in = QColor(m.captured(2).toInt(), m.captured(3).toInt(), m.captured(4).toInt());
            if (m.capturedLength(5)) {
                const double a = m.captured(5).toDouble();
                in.setAlphaF(float(qBound(0.0, a > 1.0 ? a / 255.0 : a, 1.0)));
            }
        }
        const QColor mapped = replace(in);
        out += QStringView(text).mid(last, m.capturedStart() - last);
        out += mapped == in ? m.captured(0) : cssName(mapped);
        last = m.capturedEnd();
    }
    return last ? out + QStringView(text).mid(last) : text;
}

int px(int size) { return qRound(size * qMax(1.0, UiScale::appliedTextSize())); }

int pt(int size) { return qMax(1, qRound(size * UiScale::pointFactor())); }

// "font-size:10pt" times the text size
static void scalePoints(QString &sheet)
{
    const double f = UiScale::pointFactor();
    if (qAbs(f - 1.0) < 0.005) return;
    static const QRegularExpression re(QStringLiteral("(font-size:\\s*)([0-9.]+)pt"));
    QString out;
    qsizetype last = 0;
    for (auto it = re.globalMatch(sheet); it.hasNext();) {
        const auto m = it.next();
        out += QStringView(sheet).mid(last, m.capturedStart() - last);
        out += m.captured(1) + QString::number(m.captured(2).toDouble() * f, 'f', 1) + QStringLiteral("pt");
        last = m.capturedEnd();
    }
    sheet = out + QStringView(sheet).mid(last);
}

QString css(const QString &sheet)
{
    QString out = mapColors(sheet, [](const QColor &c) { return color(c); });
    out.replace(QLatin1String("Segoe UI"), uiFamily());
    out.replace(QLatin1String("Consolas"), monoFamily());
    scalePoints(out);
    return out;
}

QString uiFamily()
{
#ifdef Q_OS_MACOS
    static const QString f = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    return f;
#else
    return QStringLiteral("Segoe UI");
#endif
}

QString monoFamily()
{
#if defined(Q_OS_MACOS)
    return QStringLiteral("Menlo");
#elif defined(Q_OS_WIN)
    return QStringLiteral("Consolas");
#else
    static const QString f = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    return f;
#endif
}

QString appStyleSheet()
{
    QFile file(QStringLiteral(":/style.qss"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    QString sheet = QString::fromUtf8(file.readAll());

    const AppColors &c = AppConfig::instance().colors;
    const QPair<const char *, QString> values[] = {
        { "${uiBg}",          c.uiBg.name() },
        { "${uiPanel}",       c.uiPanel.name() },
        { "${buttonBg}",      c.buttonBg.name() },
        { "${uiBorder}",      c.uiBorder.name() },
        { "${uiAccent}",      c.uiAccent.name() },
        { "${uiAccentHover}", c.uiAccent.darker(112).name() },
        { "${uiAccentLight}", tone(Tone::Accent).name() },
        { "${uiTextDim}",     c.uiTextDim.name() },
        { "${uiText}",        c.uiText.name() },
        { "${toolbarBg}",     c.toolbarBg.name() },
        { "${statusBarBg}",   c.statusBarBg.name() },
        { "${treeBg}",        c.treeBg.name() },
        { "${faint}",         faint().name() },
        { "${hover}",         cssName(fill()) },
        { "${selected}",      cssName(fill(0.10)) },
        { "${pressed}",       cssName(fill(0.15)) },
        // Opaque where Qt would otherwise paint a translucent colour twice.
        { "${selectedSolid}", blend(c.uiText, c.uiBg, isLight() ? 0.095 : 0.14).name() },
        { "${control}",       (isLight() ? c.uiBg : blend(c.uiText, c.uiPanel, 0.035)).name() },
        { "${segmentOn}",     (isLight() ? c.uiBg : blend(c.uiText, c.uiPanel, 0.27)).name() },
        { "${scroll}",        blend(c.uiText, c.uiBg, 0.20).name() },
        { "${monoFont}",      monoFamily() },
    };
    for (const auto &v : values) sheet.replace(QLatin1String(v.first), v.second);
    scalePoints(sheet);
    return sheet + css(objectStyles());
}

void restyleWidgets(const AppColors &before)
{
    const QList<QColor> from = paletteOf(before), to = paletteOf(AppConfig::instance().colors);
    QHash<QRgb, QColor> swap;
    for (int i = 0; i < from.size(); ++i)
        if (from[i].rgb() != to[i].rgb() && !swap.contains(from[i].rgb()))
            swap.insert(from[i].rgb(), to[i]);
    if (swap.isEmpty()) return;
    auto recolor = [&](const QString &text) {
        return mapColors(text, [&](const QColor &c) {
            const auto it = swap.constFind(c.rgb());
            return it == swap.cend() ? c : withAlpha(it.value(), c.alphaF());
        });
    };
    const auto widgets = QApplication::allWidgets();
    for (QWidget *w : widgets) {
        const QString sheet = w->styleSheet();
        if (!sheet.isEmpty()) {
            const QString next = recolor(sheet);
            if (next != sheet) w->setStyleSheet(next);
        }
        if (auto *label = qobject_cast<QLabel *>(w)) {
            const QString text = label->text(), next = recolor(text);
            if (text.contains(QLatin1Char('<')) && next != text) label->setText(next);
        }
    }
}

} // namespace Theme
