/*
 * This file is part of romHEX14.
 * Copyright (C) 2026 Cristian Tabuyo <contact@romhex14.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "icons.h"
#include "theme.h"

#include <QApplication>
#include <QFile>
#include <QFontMetricsF>
#include <QHash>
#include <QIconEngine>
#include <QLoggingCategory>
#include <QPainter>
#include <QPainterPath>

namespace {

// "M3 4L5 6C1 2 3 4 5 6Z" on a 24x24 grid, see scripts/make-icons.py.
QPainterPath parse(const QByteArray &d)
{
    QPainterPath path;
    for (qsizetype i = 0; i < d.size();) {
        const char cmd = d[i++];
        qsizetype end = i;
        while (end < d.size() && !strchr("MLCZ", d[end])) ++end;
        double v[6] = {};
        int n = 0;
        for (const QByteArray &part : d.mid(i, end - i).split(' '))
            if (!part.isEmpty() && n < 6) v[n++] = part.toDouble();
        i = end;
        if      (cmd == 'M') path.moveTo(v[0], v[1]);
        else if (cmd == 'L') path.lineTo(v[0], v[1]);
        else if (cmd == 'C') path.cubicTo(v[0], v[1], v[2], v[3], v[4], v[5]);
        else if (cmd == 'Z') path.closeSubpath();
    }
    return path;
}

const QHash<QString, QPainterPath> &shapes()
{
    static const QHash<QString, QPainterPath> all = [] {
        QHash<QString, QPainterPath> h;
        QFile f(QStringLiteral(":/icons.txt"));
        if (f.open(QIODevice::ReadOnly))
            for (const QByteArray &line : f.readAll().split('\n'))
                if (const qsizetype bar = line.indexOf('|'); bar > 0)
                    h.insert(QString::fromLatin1(line.left(bar)), parse(line.mid(bar + 1)));
        return h;
    }();
    return all;
}

class Engine : public QIconEngine {
public:
    Engine(QString name, bool isText, Icons::Tint tint)
        : m_name(std::move(name)), m_isText(isText), m_tint(tint) {}

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const QColor col = mode == QIcon::Disabled
            ? Theme::blend(Theme::faint(), AppConfig::instance().colors.uiPanel, 0.55)
            : Icons::color(m_tint);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (m_isText) {
            QFont f = QApplication::font();
            f.setWeight(QFont::DemiBold);
            f.setPixelSize(qMax(8, qRound(rect.height() * 0.68)));
            const double w = QFontMetricsF(f).horizontalAdvance(m_name);
            if (w > rect.width()) f.setPixelSize(qMax(7, int(f.pixelSize() * rect.width() / w)));
            p->setFont(f);
            p->setPen(col);
            p->drawText(rect, Qt::AlignCenter, m_name);
        } else {
            const double size = qMin(rect.width(), rect.height());
            // A wide box is an icon followed by a gap, see UI::installDialogDefaults.
            const double x = rect.width() > rect.height() ? rect.left() : rect.center().x() + 0.5 - size / 2;
            p->translate(x, rect.center().y() + 0.5 - size / 2);
            p->scale(size / 24.0, size / 24.0);
            // Small icons get a slightly bolder line so they do not fade out.
            p->setPen(QPen(col, size < 17 ? 2.1 : 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawPath(shapes().value(m_name));
        }
        p->restore();
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(), size), mode, state);
        return pm;
    }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        // Current Qt versions ask with the size in device-independent pixels.
        // Older ones ask in device pixels and then get a finer picture than
        // needed, which QIcon scales to the right size.
        QPixmap pm((QSizeF(size) * scale).toSize());
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(), size), mode, state);
        return pm;
    }
    QIconEngine *clone() const override { return new Engine(*this); }
    QString key() const override { return QStringLiteral("rx14"); }
    QString iconName() override { return m_name; }
    bool isNull() override { return false; }

private:
    QString     m_name;
    bool        m_isText;
    Icons::Tint m_tint;
};

QIcon make(const QString &name, bool isText, Icons::Tint tint)
{
    QIcon icon(new Engine(name, isText, tint));
    // Uncoloured icons may be recoloured by the system in a native menu bar.
    if (tint == Icons::Tint::Text || tint == Icons::Tint::Dim) icon.setIsMask(true);
    return icon;
}

} // namespace

namespace Icons {

QColor color(Tint tint)
{
    const AppColors &c = AppConfig::instance().colors;
    switch (tint) {
    case Tint::Text:      return c.uiText;
    case Tint::Dim:       return c.uiTextDim;
    case Tint::Faint:     return Theme::faint();
    case Tint::Accent:    return Theme::tone(Theme::Tone::Accent);
    case Tint::Good:      return Theme::tone(Theme::Tone::Good);
    case Tint::Bad:       return Theme::tone(Theme::Tone::Bad);
    case Tint::Attention: return Theme::tone(Theme::Tone::Attention);
    case Tint::Special:   return Theme::tone(Theme::Tone::Special);
    case Tint::OnAccent:  return Qt::white;
    }
    return c.uiText;
}

bool exists(const QString &name) { return shapes().contains(name); }

QIcon get(const QString &name, Tint tint)
{
    if (!exists(name)) qWarning("no icon called %s", qPrintable(name));
    return make(name, false, tint);
}

QIcon text(const QString &label, Tint tint) { return make(label, true, tint); }

QPixmap pixmap(const QString &name, int size, Tint tint)
{
    return get(name, tint).pixmap(QSize(size, size), qApp->devicePixelRatio());
}

} // namespace Icons
