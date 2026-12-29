/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "TuneReportPdf.h"
#include "edit/MapGrid.h"

#include <QAbstractTextDocumentLayout>
#include <QFont>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextDocument>
#include <cmath>

namespace {

QString esc(const QString &s) { return s.toHtmlEscaped(); }

QString value(const MapInfo &m, double v)
{
    if (!std::isfinite(v)) return QStringLiteral("—");
    return m.hasScaling ? m.scaling.formatValue(v) : QString::number(v, 'g', 7);
}

QString range(const MapInfo &m, double lo, double hi)
{
    return lo == hi ? value(m, lo) : value(m, lo) + QStringLiteral(" … ") + value(m, hi);
}

} // namespace

// QTextDocument knows a small HTML subset, so layout is done with tables.
QString TuneReportPdf::html(const Source &src, const tunereport::Options &opt, bool valueTables)
{
    constexpr int kMaxColumns = 20;
    const auto changes = tunereport::analyze(src.maps, src.stock, src.tuned, src.byteOrder);
    QVector<MapInfo> changed;
    QString rows;
    int cells = 0;
    QHash<QPair<uint32_t, QString>, const MapInfo *> byKey;
    for (const MapInfo &m : src.maps) byKey.insert(qMakePair(m.address, m.name), &m);
    for (const auto &c : changes) {
        if (!c.changed) continue;
        const MapInfo &m = *byKey.value(qMakePair(c.address, c.name));
        changed.append(m);
        cells += c.changedCells;
        QString change = QStringLiteral("—");
        if (c.stockMean != 0.0) {
            const double pct = (c.tunedMean - c.stockMean) / std::fabs(c.stockMean) * 100.0;
            change = (pct >= 0 ? QStringLiteral("+") : QString()) + QString::number(pct, 'f', 1)
                     + QStringLiteral(" %");
        }
        const QString right = QStringLiteral("<td align=\"right\">");
        rows += (changed.size() % 2 ? QStringLiteral("<tr><td><b>")
                                    : QStringLiteral("<tr bgcolor=\"#f6f7f9\"><td><b>")) + esc(c.name) + QStringLiteral("</b></td>")
              + right + (c.rows > 1 ? QStringLiteral("%1 × %2").arg(c.cols).arg(c.rows)
                                    : QString::number(c.cols)) + QStringLiteral("</td>")
              + right + esc(range(m, c.stockMin, c.stockMax)) + QStringLiteral("</td>")
              + right + esc(range(m, c.tunedMin, c.tunedMax)) + QStringLiteral("</td><td>")
              + esc(c.unit) + QStringLiteral("</td>")
              + right + change + QStringLiteral("</td>")
              + right + QStringLiteral("%1 / %2").arg(c.changedCells).arg(c.totalCells)
              + QStringLiteral("</td></tr>\n");
    }

    QString meta;
    auto field = [&](const QString &name, const QString &text) {
        if (!text.isEmpty())
            meta += QStringLiteral("<tr><td><font color=\"#666666\">") + esc(name)
                    + QStringLiteral("</font></td><td>") + esc(text) + QStringLiteral("</td></tr>");
    };
    field(tr("Customer"), opt.customer);
    field(tr("Vehicle"),  opt.vehicle);
    field(tr("Licence plate"), opt.plate);
    field(tr("VIN"),      opt.vin);
    field(tr("ECU"),      opt.ecuName);
    field(tr("Software"), opt.softwareVersion);
    field(tr("Project"),  opt.projectName);
    field(tr("Date"),     opt.generatedAt);

    const QString table = QStringLiteral(
        "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"4\" border=\"0\">");
    const QString head = QStringLiteral("<th bgcolor=\"#eef1f5\">");
    QString out = QStringLiteral("<html><body><h1>") + esc(tr("Tuning report")) + QStringLiteral("</h1>")
        + QStringLiteral("<table cellspacing=\"0\" cellpadding=\"3\">") + meta + QStringLiteral("</table><p>")
        + esc(tr("%1 maps with %2 cells were changed.").arg(changed.size()).arg(cells))
        + QStringLiteral("</p>");
    if (!opt.checksumNote.isEmpty())
        out += QStringLiteral("<p>") + esc(opt.checksumNote) + QStringLiteral("</p>");
    out += table + QStringLiteral("<thead><tr>");
    for (const QString &h : {tr("Map"), tr("Size"), tr("Before"), tr("After"), tr("Unit"),
                             tr("Average change"), tr("Changed cells")})
        out += head + esc(h) + QStringLiteral("</th>");
    out += QStringLiteral("</tr></thead><tbody>") + rows + QStringLiteral("</tbody></table>");

    if (valueTables && !changed.isEmpty()) {
        out += QStringLiteral("<h2 style=\"page-break-before:always;\">") + esc(tr("New values"))
             + QStringLiteral("</h2><p>") + esc(tr("Changed cells are highlighted."))
             + QStringLiteral("</p>");
        for (const MapInfo &m : changed) {
            const auto before = mapgrid::load(src.stock, m, src.byteOrder);
            const auto after  = mapgrid::load(src.tuned, m, src.byteOrder);
            const auto xs = mapgrid::axisValues(src.tuned, m.xAxis, after.cols, src.byteOrder);
            const auto ys = mapgrid::axisValues(src.tuned, m.yAxis, after.rows, src.byteOrder);
            auto label = [](const AxisInfo &a, const QVector<double> &v, int i) {
                if (i >= v.size()) return QString::number(i + 1);
                return a.hasScaling ? a.scaling.formatValue(v[i]) : QString::number(v[i], 'g', 7);
            };
            // A map wider than the page continues in further blocks.
            for (int from = 0; from < after.cols; from += kMaxColumns) {
                const int to = qMin(from + kMaxColumns, after.cols);
                QString title = esc(m.name);
                if (m.hasScaling && !m.scaling.unit.isEmpty())
                    title += QStringLiteral(" [") + esc(m.scaling.unit) + QStringLiteral("]");
                if (after.cols > kMaxColumns)
                    title += QLatin1Char(' ') + esc(tr("(columns %1–%2)").arg(from + 1).arg(to));
                out += QStringLiteral("<h3>") + title + QStringLiteral("</h3>"
                    "<table cellspacing=\"1\" cellpadding=\"2\" border=\"0\" style=\"font-size:7pt;\">"
                    "<thead><tr>") + head
                    + QStringLiteral("</th>");
                for (int c = from; c < to; ++c)
                    out += head + esc(label(m.xAxis, xs, c)) + QStringLiteral("</th>");
                out += QStringLiteral("</tr></thead>");
                for (int r = 0; r < after.rows; ++r) {
                    out += QStringLiteral("<tr>") + head
                         + (after.rows > 1 ? esc(label(m.yAxis, ys, r)) : QString())
                         + QStringLiteral("</th>");
                    for (int c = from; c < to; ++c) {
                        const double a = before.at(r, c), b = after.at(r, c);
                        const bool same = a == b || (std::isnan(a) && std::isnan(b));
                        out += (same ? QStringLiteral("<td align=\"right\">")
                                     : b < a ? QStringLiteral("<td align=\"right\" bgcolor=\"#d6e6ff\">")
                                             : QStringLiteral("<td align=\"right\" bgcolor=\"#ffdcd6\">"))
                             + esc(value(m, b)) + QStringLiteral("</td>");
                    }
                    out += QStringLiteral("</tr>");
                }
                out += QStringLiteral("</table>");
            }
        }
    }
    return out + QStringLiteral("</body></html>");
}

bool TuneReportPdf::write(const QString &path, const Source &src, const tunereport::Options &opt,
                          bool valueTables, QString *error)
{
    QSaveFile file(path);                // an existing report survives a failure
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        return false;
    };
    if (!file.open(QIODevice::WriteOnly)) return fail(file.errorString());

    {
        QPdfWriter pdf(&file);
        pdf.setPageSize(QPageSize(QPageSize::A4));
        pdf.setPageOrientation(QPageLayout::Landscape);
        pdf.setPageMargins(QMarginsF(14, 12, 14, 12), QPageLayout::Millimeter);
        pdf.setResolution(300);
        pdf.setTitle(opt.projectName.isEmpty() ? tr("Tuning report") : opt.projectName);
        pdf.setCreator(QStringLiteral("romHEX14"));

        const QSizeF page = pdf.pageLayout().paintRectPixels(pdf.resolution()).size();
        const double footer = 8.0 / 25.4 * pdf.resolution();     // 8 mm
        const QSizeF body(page.width(), page.height() - footer);

        QTextDocument doc;
        doc.documentLayout()->setPaintDevice(&pdf);
        QFont font = doc.defaultFont();
        font.setPointSizeF(9);
        doc.setDefaultFont(font);
        doc.setDocumentMargin(0);
        doc.setHtml(html(src, opt, valueTables));
        doc.setPageSize(body);

        QPainter painter;
        if (!painter.begin(&pdf)) return fail(tr("The PDF could not be created"));
        const int pages = doc.pageCount();
        for (int i = 0; i < pages; ++i) {
            if (i && !pdf.newPage()) return fail(tr("The PDF could not be created"));
            painter.save();
            painter.translate(0, -i * body.height());
            doc.drawContents(&painter, QRectF(0, i * body.height(), body.width(), body.height()));
            painter.restore();
            painter.setFont(font);
            painter.setPen(QColor(0x88, 0x88, 0x88));
            painter.drawText(QRectF(0, body.height(), page.width(), footer),
                             Qt::AlignRight | Qt::AlignBottom,
                             tr("Page %1 of %2").arg(i + 1).arg(pages));
        }
        if (!painter.end()) return fail(tr("The PDF could not be created"));
    }
    return file.commit() ? true : fail(file.errorString());
}
