/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Simk4xFixes.h"
#include "SiemensNames.h"
#include "edit/MapGrid.h"

#include <cmath>

namespace {

constexpr double kIgaStep = 0.375 / 256;             // 16 bit ignition angle
constexpr double kPercent = 100 / 65536.0;

// `name` is the start of a name without its axes and without _AT, "" any.
struct Cell { const char *name; double a, b, newA, newB; bool isSigned; const char *unit; };   // unit null: as it is
constexpr Cell kCells[] = {
    // Signed bytes, stretched over 0…127
    {"ID_TPS_GRD_ADD_", 23.5276, -1500, 11.7176, 0, true, "°/s"},
    {"ID_ADD_KNK", 0.0392163, -2.5, 5 / 256.0, 0, true, "V"},
    // Range divided by the number of values, with one step as the offset
    {"ID_CYCNR_IS", 0.0398431, 0.04, 0.04, 0, false, nullptr},
    {"ID_IGA_DEC_", 0.372047, 0.375, 0.375, 0, false, nullptr},
    {"ID_IGA_LGRD_", 0.373529, 0.375, 0.375, 0, false, nullptr},
    {"", 0.0014648, 0.00146484, kIgaStep, 0, false, nullptr},
    {"", 0.00305157, 0.00305176, 2 * kPercent, 0, false, nullptr},
    {"", 0.00305176, -100, 2 * kPercent, -100, false, nullptr},
    {"ID_MAX_DTP_REC_DIAGCP", 0.996078, 1, 1, 0, false, nullptr},
    {"ID_N_MAX_CYCNR", 0.996078, 1, 1, 0, false, nullptr},
    {"IP_TPS_CYCNR_AE", 0.996078, 1, 1, 0, false, nullptr},
    {"IP_TPS_SUM_CYCNR_AE", 0.96875, 1, 1, 0, false, nullptr},
    {"IP_TI_CYCNR_AE", 0.999985, 1, 1, 0, false, nullptr},
    {"IP_T_MAX_LSH_ST", 0.999985, 1, 1, 0, false, "s"},
    {"IP_N_SP_LGRD_IS", 0.24902, 0.25, 0.25, 0, false, nullptr},
    {"IP_ACCIN_DLY_", 0.00999985, 0.01, 0.01, 0, false, nullptr},
    {"ID_T_TCO_MIN", 0.499992, 0.5, 0.5, 0, false, "s"},
    {"IP_TI_LGRD_AST", 0.00399023, 0.04, 0.004, 0, false, nullptr},
    {"IP_LAM_", 1.52588e-05, 1.52588e-05, 1 / 65536.0, 0, false, nullptr},
    {"", 0.00194547, 0.5, 1 / 512.0, 0.5, false, nullptr},
    {"", 0.00783922, 0, 1 / 128.0, 0, false, nullptr},
    {"", 0.00390588, 0, 1 / 256.0, 0, false, nullptr},
    {"", 0.00390588, -0.5, 1 / 256.0, -0.5, false, nullptr},
    {"", 0.00390622, 0, 1 / 256.0, 0, false, nullptr},
    {"", 0.000244133, 0, 1 / 4096.0, 0, false, nullptr},
    {"", 0.00195314, 0, 1 / 512.0, 0, false, nullptr},
    // The high byte of the 16 bit value has 256 times its step
    {"", 5.44706, 0, 5.4258, 0, false, "mg/stroke"},
    {"", 0.468627, 0, 0.46875, 0, false, "°"},
    // Both share one scale: 0 is −50 %, 32768 no correction
    {"IP_LAM_MAX", 0.000586877, 0, kPercent, -50, false, "%"},
    {"IP_LAM_MIN", 0.000953674, -31.25, kPercent, -50, false, "%"},
    {"IP_THD_ER", -0.999969, -1, 1, 0, false, ""},
    {"IP_SOI_TCO", -5.26316, 600, 1, 0, false, ""},          // would be up to 600 degrees: not known
    {"hpa 6 axis", 0.165835, 0, 0.0829187, 0, false, "hPa"},
    {"sstm_dk_2_3", 0.390625, 0, 0.46875, 0, false, "°"},
};

struct Unit { const char *name; const char *unit; };
constexpr Unit kUnits[] = {
    {"ID_IGA_TPS_GRD_TRA", "°/s"},       {"ID_N_GRD_MAX_KNK", "RPM/s"},      {"IP_NL_SP", "V"},
    {"IP_IGA_TCO_CH", "×"},              {"IP_ISAPWM_ACCIN_N_MAF", "×"},     {"IP_T_MES_GRD_", ""},
    {"IP_TCO_SUB_DIF_MIN_DIAG", "°C"},   {"IP_MAF_INT_DLY_PUC", "g"},        {"Injection Time Multiplier", "×"},
    {"RPM ", "RPM"},                     {"rpm ", "RPM"},                    {"Vehicle Speed Limiter 1 (MPH)", "mph"},
    {"Vehicle Speed Limiter 2 (MPH)", "mph"}, {"Vehicle Speed Limiter 1 (KMH)", "km/h"}, {"Vehicle Speed Limiter 2 (KMH)", "km/h"},
    {"Radiator Fan Trigger Temperature (C)", "°C"}, {"Radiator Fan Trigger Temperature (F)", "°F"},
    {"voltage iat 16 axis", "V"},        {"load ", "mg/stroke"},             {"sstm_n_", "RPM"},
};
constexpr Unit kSpelling[] = {
    {"PWM percent", "%"}, {"Degrees of Advance", "°CRK"}, {"mg/stk", "mg/stroke"}, {"kg/hr", "kg/h"},
    {"C", "°C"}, {"F", "°F"}, {"rpm", "RPM"}, {"RPM to correct", "RPM"}, {"16", ""},
};

// One protection against revving a hot engine at a standstill: above the first
// speed a timer starts, and when it has run out the limit falls to the second.
struct Standstill { const char *name; const char *siemens; int bytes; double a, b; const char *unit; };
constexpr Standstill kStandstill[] = {
    {"RPM Launch Limit 1", "C_N_FCUT", 1, 32, 0, "RPM"},
    {"RPM Launch Limit 2", "C_N_MAX_FCUT", 1, 32, 0, "RPM"},
    {"Launch Control Enable 1", "C_TCO_N_MAX_FCUT", 1, 0.75, -48, "°C"},
    {"Launch Control Enable 2", "C_T_N_MAX_FCUT", 2, 1, 0, ""},                    // known as two switches
};

// By the quantity in the name, longer ones before those they start with.
struct Axis { const char *quantity; int bytes; double a, b; const char *unit; const char *name; };   // name null: as it is
constexpr Axis kAxes[] = {
    {"TPS_VIM", 1, 0.46875, 0, "°", nullptr},          {"TPS_GRD", 1, 11.7176, 0, "°/s", nullptr},
    {"TPS", 1, 0.46875, 0, "°", nullptr},              {"TOIL_SUB", 1, 0.75, -48, "°C", nullptr},
    {"TAM", 1, 0.75, -48, "°C", nullptr},              {"TEMP_AT", 1, 1, 0, "°C", QT_TRANSLATE_NOOP("Simk4xFixes", "Transmission oil temperature")},
    {"LAM_SUB", 1, 1 / 128.0, 0, "×", QT_TRANSLATE_NOOP("Simk4xFixes", "Mixture (lambda)")},
    {"IGA_DIF_REF", 1, -0.375, 0, "°CRK", nullptr},    {"LAM_MV_DIF_CP", 2, kPercent, -50, "%", nullptr},
    {"FAC_TQR", 1, 1 / 256.0, 0, "×", nullptr},        {"FAC_IGA_TQR", 1, 1 / 256.0, 0, "×", nullptr},
    {"SEG_CTR_FAC_AE", 1, 1 / 256.0, 0, "×", QT_TRANSLATE_NOOP("Simk4xFixes", "Share still to go")},
    {"CYC_REAC", 1, 1 / 256.0, 0, "×", QT_TRANSLATE_NOOP("Simk4xFixes", "Share already done")},     // 1 − cycles left / all
    {"CYC", 1, 1 / 256.0, 0, "×", QT_TRANSLATE_NOOP("Simk4xFixes", "Share still to go")},
    {"MAF_INT_PUC", 2, 0.177777777778, 0, "g", QT_TRANSLATE_NOOP("Simk4xFixes", "Air since the fuel cut-off")},
    {"MAF_TPS_DIAG", 2, 0.25, 0, "kg/h", QT_TRANSLATE_NOOP("Simk4xFixes", "Air mass flow")},
    {"DTP_GRD", 2, 1, -32768, "", nullptr},            {"TI_AD_ADD_MMV", 2, 1, -32768, "", nullptr},
    {"N_GRD", 1, 1, -128, "", nullptr},                {"VLS_DIF_DLY", 2, 1, -1024, "", nullptr},
};

// Without its axes and _AT, the automatic has the same scalings.
QString stem(const MapInfo &m)
{
    const QString siemens = SiemensNames::of(m);
    if (siemens.isEmpty()) return m.name;
    QStringList words = siemens.section(QStringLiteral("__"), 0, 0).split(QLatin1Char('_'));
    if (words.size() > 2) words.removeAll(QStringLiteral("AT"));
    return words.join(QLatin1Char('_'));
}

bool near(double have, double want, double tolerance) { return std::fabs(have - want) <= tolerance * std::fabs(want) + 1e-9; }
double factor(const CompuMethod &c) { return c.type == CompuMethod::Type::Linear ? c.linA : 1; }
double offset(const CompuMethod &c) { return c.type == CompuMethod::Type::Linear ? c.linB : 0; }

CompuMethod linear(double a, double b, const QString &unit)
{
    CompuMethod c;
    c.unit = unit;
    c.linA = a;
    c.linB = b;
    if (a != 1 || b != 0) c.type = CompuMethod::Type::Linear;
    return c;
}

// Compares what the values mean, not how the format spells it.
bool differs(const CompuMethod &x, const CompuMethod &y)
{
    return x.unit != y.unit || std::fabs(factor(x) - factor(y)) > 1e-9 * std::fabs(factor(y))
           || std::fabs(offset(x) - offset(y)) > 1e-9 * (std::fabs(offset(y)) + std::fabs(factor(y)));
}

bool respell(QString &unit)
{
    for (const Unit &s : kSpelling)
        if (unit == QString::fromUtf8(s.name)) { unit = QString::fromUtf8(s.unit); return true; }
    return false;
}

bool fixCells(MapInfo &m, const QString &name)
{
    CompuMethod c = m.scaling;
    if (c.type == CompuMethod::Type::RationalFunction) return false;
    bool isSigned = m.dataSigned;
    respell(c.unit);
    for (const Unit &u : kUnits)
        if (name.startsWith(QLatin1String(u.name))) { c.unit = QString::fromUtf8(u.unit); break; }
    for (const Cell &f : kCells) {
        if (!name.startsWith(QLatin1String(f.name)) || !near(factor(c), f.a, 0.002) || !near(offset(c), f.b, 0.02)) continue;
        const QString format = c.format;
        c = linear(f.newA, f.newB, f.unit ? QString::fromUtf8(f.unit) : c.unit);
        c.format = format;
        isSigned |= f.isSigned;
        break;
    }
    // Typed in with six digits: the middle would be 0.0000001 instead of 0.
    const double middle = m.dataSize == 1 ? 128 : 32768;
    if (offset(c) != 0 && std::fabs(offset(c) + middle * factor(c)) < 1e-4 * std::fabs(factor(c)) * middle) {
        if (c.unit == QLatin1String("mg/stroke")) c.linB = -middle * (c.linA = 0.021194781);
        else c.linA = -c.linB / middle;
    }
    if (!differs(m.scaling, c) && isSigned == m.dataSigned) return false;
    m.scaling = c;
    m.hasScaling = true;
    if (isSigned != m.dataSigned) m.dataSigned = isSigned;
    return true;
}

bool fixAxis(AxisInfo &axis, const QString &quantity)
{
    const AxisInfo before = axis;
    const int bytes = axis.ptsDataSize;
    if (!quantity.isEmpty()) {
        const auto named = SiemensNames::axis(quantity, bytes);
        // Some definitions have the unit where the quantity belongs.
        const bool wrong = quantity == QLatin1String("CYC_REAC") && axis.inputName == Simk4xFixes::tr("Share still to go");   // as it was called before
        const bool given = !wrong && !axis.inputName.isEmpty() && axis.inputName != axis.scaling.unit && axis.inputName != quantity && axis.inputName != named.name;
        if (!named.name.isEmpty() && !given && axis.hasValues())
            axis.inputName = named.name;
        for (const Axis &a : kAxes) {
            const QLatin1String q(a.quantity);
            if (a.bytes != bytes || !(quantity == q || quantity.startsWith(q + QLatin1Char('_')))) continue;
            axis.scaling = linear(a.a, a.b, QString::fromUtf8(a.unit));
            axis.hasScaling = true;
            if (a.name && !given) axis.inputName = Simk4xFixes::tr(a.name);
            break;
        }
        if (quantity.startsWith(QLatin1String("CYCNR_")) && axis.scaling.unit.isEmpty()) {
            axis.scaling.unit = SiemensNames::cellUnit(QStringLiteral("ID_") + quantity, axis.scaling);
            axis.hasScaling = true;
        }
    }
    respell(axis.scaling.unit);
    respell(axis.inputName);
    return before.inputName != axis.inputName || differs(before.scaling, axis.scaling);
}

} // namespace

QStringList Simk4xFixes::apply(QVector<MapInfo> &maps)
{
    QStringList fixed;
    for (MapInfo &m : maps) {
        bool changed = false;
        const int width = mapgrid::cellWidth(m), x = mapgrid::columns(m), y = mapgrid::rows(m);
        // The maps are in alphabetical order, and the one of the automatic is
        // the next: same size, same axes, threshold of the engine roughness.
        if (m.name == QLatin1String("Radiator Fan Duty Cycle Map") && width == 2 && x == 6 && y == 10) {
            m.name = QStringLiteral("IP_THD_ER__N__MAF");
            m.description = tr("Known as “Radiator Fan Duty Cycle Map”, which is wrong: it has the place, the size and the axes "
                               "of the threshold for misfire detection.");
            m.folderPath = SiemensNames::group(m.name);
            changed = true;
        }
        // Looked up with the filtered fuel level (15 … 100 %), not with a temperature.
        if (m.name == QLatin1String("ID_TCO_LAM_MIN__TCO_ST") && width == 1 && m.xAxis.ptsDataSize == 2 && m.xAxis.hasPtsAddress) {
            m.name = QStringLiteral("ID_T_… %1").arg(QString::number(m.address, 16).toUpper());
            m.description = tr("Its name in other versions does not fit here: the ECU looks it up with the fuel tank level.");
            m.xAxis.inputName = SiemensNames::axis(QStringLiteral("FTL"), 2).name;
            m.xAxis.scaling = linear(kPercent, 0, QStringLiteral("%"));
            m.xAxis.hasScaling = true;
            m.scaling = {};                                      // compared with a counter
            m.hasScaling = false;
            changed = true;
        }
        for (const Standstill &s : kStandstill) {
            if (m.name != QLatin1String(s.name) || width * x * y != s.bytes) continue;
            m.description = tr("Known as “%1”.").arg(m.name) + QLatin1Char(' ') + m.description;
            m.name = QString::fromLatin1(s.siemens);
            m.type = QStringLiteral("VALUE");
            m.dimensions = {1, 1};
            m.dataSize = s.bytes;
            m.cellDataType = s.bytes == 1 ? 1 : 3;
            m.cellBigEndian = false;
            m.xAxis = m.yAxis = {};
            m.scaling = linear(s.a, s.b, QString::fromUtf8(s.unit));
            m.hasScaling = m.scaling.type == CompuMethod::Type::Linear;
            changed = true;
            break;
        }
        const QString siemens = SiemensNames::of(m), name = stem(m);
        changed |= fixCells(m, name);

        QStringList by = siemens.isEmpty() ? QStringList() : SiemensNames::axes(siemens);
        if (name == QLatin1String("IP_FAC_TAM_DIAGCP") && by.isEmpty()) by << QStringLiteral("TAM");
        if (name.startsWith(QLatin1String("Dynamic IGA corr. in Idle"))) by = {QStringLiteral("N_DIF_COR")};
        const bool curve = x == 1 || y == 1;
        if (by.size() != (curve ? 1 : 2)) by.clear();
        const auto quantity = [&](bool column) {
            if (by.isEmpty() || (curve && column != (y == 1))) return QString();
            return curve ? by[0] : by[column ? 1 : 0];
        };
        changed |= fixAxis(m.xAxis, quantity(true));
        changed |= fixAxis(m.yAxis, quantity(false));

        for (AxisInfo *axis : {&m.xAxis, &m.yAxis}) {    // the unit of the cells at the voltage of the sensor
            if (axis->inputName != QLatin1String("V") || !axis->scaling.unit.endsWith(QLatin1Char('C'))) continue;
            axis->inputName = SiemensNames::axis(QStringLiteral("VTIA"), axis->ptsDataSize).name;
            axis->scaling.unit = QStringLiteral("V");
            changed = true;
        }

        // Row and column make up the byte that is the voltage.
        if (m.name.contains(QLatin1String("MAF Definition")) && m.xAxis.fixedValues.size() == 16 && m.yAxis.fixedValues.size() == 16) {
            const CompuMethod volts = linear(5 / 256.0, 0, QStringLiteral("V"));
            for (AxisInfo *axis : {&m.xAxis, &m.yAxis}) {
                if (!differs(axis->scaling, volts)) continue;
                axis->scaling = volts;
                axis->hasScaling = true;
                axis->inputName = tr("Air flow meter voltage");
                changed = true;
            }
        }
        if (changed) fixed << m.name;
    }
    return fixed;
}
