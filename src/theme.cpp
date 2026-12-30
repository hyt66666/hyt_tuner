/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "theme.h"
#include "uiscale.h"
#include "uiwidgets.h"

#include <cmath>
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

QColor surface()
{
    const AppColors &c = AppConfig::instance().colors;
    return isLight() ? blend(Qt::white, c.uiPanel, 0.6) : c.uiPanel;
}
QColor faceTop()    { return isLight() ? QColor(Qt::white) : blend(Qt::white, AppConfig::instance().colors.uiPanel, 0.105); }
QColor faceBottom()
{
    const AppColors &c = AppConfig::instance().colors;
    return isLight() ? blend(c.uiText, Qt::white, 0.028) : blend(Qt::white, c.uiPanel, 0.055);
}
QColor edgeTop()
{
    const AppColors &c = AppConfig::instance().colors;
    return isLight() ? blend(c.uiText, Qt::white, 0.115) : blend(Qt::white, c.uiPanel, 0.20);
}
QColor edgeBottom()
{
    const AppColors &c = AppConfig::instance().colors;
    return isLight() ? blend(c.uiText, Qt::white, 0.215) : blend(Qt::black, c.uiPanel, 0.30);
}
QColor accentSoft()
{
    const AppColors &c = AppConfig::instance().colors;
    return blend(c.uiAccent, surface(), isLight() ? 0.115 : 0.30);
}

// Mixing in Oklab keeps the steps even and the colours between two stops clean.
static QColor mixOklab(const QColor &a, const QColor &b, double t)
{
    struct Lab { double l, a, b; };
    auto lin   = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    auto gamma = [](double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
    auto toLab = [&](const QColor &c) {
        const double r = lin(c.redF()), g = lin(c.greenF()), bl = lin(c.blueF());
        const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * bl);
        const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * bl);
        const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * bl);
        return Lab{ 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
                    1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
                    0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s };
    };
    const Lab x = toLab(a), y = toLab(b);
    const double L = x.l + (y.l - x.l) * t, A = x.a + (y.a - x.a) * t, B = x.b + (y.b - x.b) * t;
    const double l = std::pow(L + 0.3963377774 * A + 0.2158037573 * B, 3);
    const double m = std::pow(L - 0.1055613458 * A - 0.0638541728 * B, 3);
    const double s = std::pow(L - 0.0894841775 * A - 1.2914855480 * B, 3);
    auto out = [&](double v) { return float(qBound(0.0, gamma(qMax(0.0, v)), 1.0)); };
    return QColor::fromRgbF(out( 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s),
                            out(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
                            out(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s));
}

QColor heat(double t, bool strong)
{
    // blue - cyan - green - yellow - orange - red
    static const QColor full[]  = { "#3b6fe0", "#2fa9c9", "#45b983", "#e6c84a", "#ee9140", "#df4f4f" };
    static const QColor light[] = { "#a3bff8", "#a2dcea", "#b3e4c5", "#fbeaa0", "#fcc894", "#f79f97" };
    static const QColor dark[]  = { "#2a4691", "#1d6377", "#276a4c", "#77671f", "#91531f", "#963335" };
    const QColor *stops = strong ? full : isLight() ? light : dark;
    const double x = qBound(0.0, t, 1.0) * 5;
    const int i = qMin(4, int(x));
    return mixOklab(stops[i], stops[i + 1], x - i);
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
    if (!last) return text;
    out += QStringView(text).mid(last);
    return out;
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
    out += QStringView(sheet).mid(last);
    sheet = out;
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
        { "${selectedSolid}", accentSoft().name() },
        { "${control}",       (isLight() ? surface() : blend(Qt::black, c.uiPanel, 0.22)).name() },
        { "${surface}",       surface().name() },
        { "${box}",           (isLight() ? edgeBottom() : blend(Qt::white, c.uiPanel, 0.34)).name() },
        { "${sunken}",        blend(isLight() ? c.uiText : QColor(Qt::white), surface(), 0.04).name() },
        { "${faceTop}",       faceTop().name() },
        { "${faceBottom}",    faceBottom().name() },
        { "${edge}",          blend(edgeTop(), edgeBottom(), 0.6).name() },
        { "${edgeTop}",       edgeTop().name() },
        { "${edgeBottom}",    edgeBottom().name() },
        { "${accentSoft}",    accentSoft().name() },
        { "${accentTop}",     c.uiAccent.lighter(isLight() ? 114 : 118).name() },
        { "${accentBottom}",  c.uiAccent.darker(105).name() },
        { "${accentEdge}",    c.uiAccent.darker(122).name() },
        { "${accentDeep}",    c.uiAccent.darker(145).name() },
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
