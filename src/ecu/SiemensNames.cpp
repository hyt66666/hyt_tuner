/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "SiemensNames.h"
#include "io/ols/MapAutoDetect.h"

#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <cmath>

namespace {

using Group = SiemensNames::Group;
struct Word { const char *key; Group group; const char *text; };
constexpr Word kWords[] = {
    {"IGAB", Group::Ignition, QT_TRANSLATE_NOOP("SiemensNames", "Basic ignition angle")},
    {"IGA", Group::Ignition, QT_TRANSLATE_NOOP("SiemensNames", "Ignition angle")},
    {"IGC", Group::Ignition, QT_TRANSLATE_NOOP("SiemensNames", "Ignition coil")},
    {"TD", Group::Ignition, QT_TRANSLATE_NOOP("SiemensNames", "Coil dwell time")},
    {"KNKWB", Group::Knock, QT_TRANSLATE_NOOP("SiemensNames", "Start of the knock window")},
    {"KNKWE", Group::Knock, QT_TRANSLATE_NOOP("SiemensNames", "End of the knock window")},
    {"NL", Group::Knock, QT_TRANSLATE_NOOP("SiemensNames", "Noise level")},
    {"V_KNK", Group::Knock, QT_TRANSLATE_NOOP("SiemensNames", "Knock sensor amplification")},
    {"TIB", Group::Fuel, QT_TRANSLATE_NOOP("SiemensNames", "Basic injection time")},
    {"TIPR", Group::Fuel, QT_TRANSLATE_NOOP("SiemensNames", "Pre-injection time")},
    {"TI", Group::Fuel, QT_TRANSLATE_NOOP("SiemensNames", "Injection time")},
    {"SOI", Group::Fuel, QT_TRANSLATE_NOOP("SiemensNames", "Start of injection")},
    {"EOI", Group::Fuel, QT_TRANSLATE_NOOP("SiemensNames", "End of injection")},
    {"PAT_INH_IV", Group::Fuel, QT_TRANSLATE_NOOP("SiemensNames", "Pattern of the injectors switched off")},
    {"SEG_CTR", Group::Fuel, QT_TRANSLATE_NOOP("SiemensNames", "Segment counter")},
    {"ISAPWM", Group::Idle, QT_TRANSLATE_NOOP("SiemensNames", "Idle valve duty cycle")},
    {"ISA", Group::Idle, QT_TRANSLATE_NOOP("SiemensNames", "Idle speed actuator")},
    {"N_SP", Group::Idle, QT_TRANSLATE_NOOP("SiemensNames", "Target speed")},
    {"MAF_KGH", Group::Air, QT_TRANSLATE_NOOP("SiemensNames", "Air mass flow")},
    {"MAF", Group::Air, QT_TRANSLATE_NOOP("SiemensNames", "Air mass per stroke")},
    {"TPS_GRD", Group::Air, QT_TRANSLATE_NOOP("SiemensNames", "Throttle speed")},
    {"TPS", Group::Air, QT_TRANSLATE_NOOP("SiemensNames", "Throttle position")},
    {"VIM", Group::Air, QT_TRANSLATE_NOOP("SiemensNames", "Variable intake manifold")},
    {"MAP", Group::Air, QT_TRANSLATE_NOOP("SiemensNames", "Manifold pressure")},
    {"AMP", Group::Air, QT_TRANSLATE_NOOP("SiemensNames", "Ambient pressure")},
    {"N_GRD", Group::Speed, QT_TRANSLATE_NOOP("SiemensNames", "Speed gradient")},
    {"N", Group::Speed, QT_TRANSLATE_NOOP("SiemensNames", "Engine speed")},
    {"CRK_SEG", Group::Speed, QT_TRANSLATE_NOOP("SiemensNames", "Crankshaft segment")},
    {"LAM", Group::Lambda, QT_TRANSLATE_NOOP("SiemensNames", "Lambda controller")},
    {"LSHPWM", Group::Lambda, QT_TRANSLATE_NOOP("SiemensNames", "O2 sensor heater duty cycle")},
    {"LSH", Group::Lambda, QT_TRANSLATE_NOOP("SiemensNames", "O2 sensor heater")},
    {"VLS", Group::Lambda, QT_TRANSLATE_NOOP("SiemensNames", "O2 sensor voltage")},
    {"VTCO", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Coolant sensor voltage")},
    {"VTIA", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Intake air sensor voltage")},
    {"TCO", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Coolant temperature")},
    {"TIA", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Intake air temperature")},
    {"TOIL", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Oil temperature")},
    {"TEG", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Exhaust gas temperature")},
    {"TAM", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Ambient temperature")},
    {"TEMP", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Temperature")},
    {"CFA", Group::Temperature, QT_TRANSLATE_NOOP("SiemensNames", "Cooling fan")},
    {"CPPWM", Group::Tank, QT_TRANSLATE_NOOP("SiemensNames", "Purge valve duty cycle")},
    {"FTL", Group::Tank, QT_TRANSLATE_NOOP("SiemensNames", "Fuel tank level")},
    {"DTP", Group::Tank, QT_TRANSLATE_NOOP("SiemensNames", "Tank pressure difference")},
    {"DIAGCP", Group::Tank, QT_TRANSLATE_NOOP("SiemensNames", "Purge system diagnosis")},
    {"THD_ER", Group::Diagnosis, QT_TRANSLATE_NOOP("SiemensNames", "Engine roughness threshold")},
    {"MIS", Group::Diagnosis, QT_TRANSLATE_NOOP("SiemensNames", "Misfire")},
    {"FSD", Group::Diagnosis, QT_TRANSLATE_NOOP("SiemensNames", "Fuel system diagnosis")},
    {"TQI", Group::Torque, QT_TRANSLATE_NOOP("SiemensNames", "Indicated torque")},
    {"TQFR", Group::Torque, QT_TRANSLATE_NOOP("SiemensNames", "Friction torque")},
    {"TQR", Group::Torque, QT_TRANSLATE_NOOP("SiemensNames", "Torque reduction")},
    {"WHEEL", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Wheel speed")},
    {"VS", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Vehicle speed")},
    {"CRK_VS_RR_N_RATIO", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Speed to engine speed ratio")},
    {"GR_MT", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Gear")},
    {"VB", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Battery voltage")},
    {"T_AST", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Time after start")},
    {"T", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Time")},
    // Only describe one of the above
    {"FAC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "factor")},
    {"ADD", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "added")},
    {"CRLC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "filter constant")},
    {"AT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "automatic")},
    {"DRI", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "gear engaged")},
    {"IS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "idle")},
    {"PL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "part load")},
    {"FL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "full load")},
    {"ST", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "start")},
    {"AST", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "after start")},
    {"CST", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "cold start")},
    {"CAST", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "after a cold start")},
    {"WUP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "warm-up")},
    {"CH", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "catalyst heating")},
    {"CAT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "catalyst")},
    {"COP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "catalyst overheating protection")},
    {"NOT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "not")},
    {"AE", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "acceleration enrichment")},
    {"PUR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "enrichment cut on lifting off")},
    {"PUC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "overrun fuel cut-off")},
    {"PU", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "overrun")},
    {"RPL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "return to part load")},
    {"RIS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "return to idle")},
    {"REAC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "reactivation")},
    {"DHP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "dashpot")},
    {"AJ", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "anti-jerk")},
    {"KNK", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "knock control")},
    {"TRA", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "transient")},
    {"SCC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "single cylinder cut-off")},
    {"AD", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "learned")},
    {"LSCL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "closed loop")},
    {"WF", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "wall film")},
    {"RST", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "reset")},
    {"REST", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "restart")},
    {"DEAC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "fading out")},
    {"ACT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "switching on")},
    {"ACCIN", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "A/C compressor")},
    {"ACIN", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "A/C on")},
    {"PSTE", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "power steering")},
    {"LOAD", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "load")},
    {"ALTI", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "altitude")},
    {"COR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "correction")},
    {"LGRD", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "rate limit")},
    {"GRD", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "gradient")},
    {"MIN", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "minimum")},
    {"MAX", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "maximum")},
    {"BOL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "lower limit")},
    {"TOL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "upper limit")},
    {"DIF", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "difference")},
    {"DEC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "decrease")},
    {"INC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "increase")},
    {"POS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "positive")},
    {"NEG", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "negative")},
    {"P", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "P part")},
    {"I", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "I part")},
    {"D", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "D part")},
    {"DLY", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "delay")},
    {"CYCNR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "number of cycles")},
    {"CYC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "cycles")},
    {"SUB", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "substitute")},
    {"MES", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "measured")},
    {"MMV", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "moving average")},
    {"MV", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "mean value")},
    {"MDL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "model")},
    {"ESTIM", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "estimated")},
    {"DIAG", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "diagnosis")},
    {"ER", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "engine roughness")},
    {"OSC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "oscillation")},
    {"THD", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "threshold")},
    {"DRV0", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "value")},
    {"DRV2", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "2nd derivative")},
    {"IV", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "injector")},
    {"A", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "catalyst damage")},
    {"VOL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "flow")},
    {"05MM", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "0.5 mm leak")},
    {"REC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "recording")},
    {"AR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "valve area")},
    {"SQRT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "square root")},
    {"CP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "tank ventilation")},
    {"CPS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "purge valve")},
    {"ASA", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "service adjustment")},
    {"ES", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "engine stop")},
    {"SP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "target")},
    {"REL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "relative")},
    {"GS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "gear shift")},
    {"ASR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "traction control")},
    {"SUM", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "sum")},
    {"TRIG", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "trigger")},
    {"END", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "end")},
    {"STAT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "steady state")},
    {"STATE", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "state")},
    {"ON", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "on")},
    {"STOP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "stop")},
    {"CDN", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "condition")},
    {"SEG", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "segment")},
    {"CTR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "counter")},
    {"INI", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "initial value")},
    {"INT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "integral")},
    {"INF", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "influence")},
    {"FRQ", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "frequency")},
    {"CRK", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "crankshaft")},
    {"DUR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "duration")},
    {"AFL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "lean")},
    {"AFR", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "rich")},
    {"RATIO", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "ratio")},
    {"TAB", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "table")},
    {"MPL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "multiple spark")},
    {"RG", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "residual gas")},
    {"PRS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "pressure")},
    {"ACC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "A/C")},
    {"POW", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "power")},
    {"LV", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "yes or no")},
    {"REF", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "reference")},
    {"AV", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "average")},
    {"ADJ", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "adjustment")},
    {"CO", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "correction")},
    {"MM", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "average")},
    {"M", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "average")},
    {"NV", Group::None, ""},
    {"V", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "voltage")},
    {"TOT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "total")},
    {"LSH_STATE", Group::Lambda, QT_TRANSLATE_NOOP("SiemensNames", "Step of the O2 sensor heater")},
    {"SEG_CTR_FAC_AE", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Share still to go")},
    {"R", Group::Other, QT_TRANSLATE_NOOP("SiemensNames", "Internal resistance")},
    {"LS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "O2 sensor")},
    {"UP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "before the catalyst")},
    {"DOWN", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "after the catalyst")},
    {"EFC", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "effective")},
    {"CTL", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "control")},
    {"COLD", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "cold")},
    {"DYN", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "dynamic")},
    {"EFF", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "efficiency")},
    {"OFS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "offset")},
    {"SLOP", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "slope")},
    {"SUBT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "deduction")},
    {"EXO", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "heat of the reaction")},
    {"LOCK", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "locked")},
    {"RFU", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "returnless fuel system")},
    {"DRV1", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "1st derivative")},
    {"ABS", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "absolute")},
    {"TTIP", Group::Lambda, QT_TRANSLATE_NOOP("SiemensNames", "Temperature of the O2 sensor")},
    {"32", Group::None, ""},
    {"PAT", Group::None, QT_TRANSLATE_NOOP("SiemensNames", "pattern")},
};

const Word *find(const QString &key)
{
    static const QHash<QString, const Word *> all = [] {
        QHash<QString, const Word *> h;
        for (const Word &w : kWords) h.insert(QLatin1String(w.key), &w);
        return h;
    }();
    return all.value(key);
}

struct Part { const Word *word = nullptr; QString raw; };
QVector<Part> parts(const QStringList &words)
{
    QVector<Part> out;
    for (qsizetype i = 0; i < words.size();) {
        qsizetype used = 1;
        Part p{nullptr, words[i]};
        for (qsizetype n = qMin<qsizetype>(5, words.size() - i); n > 0; --n)
            if (const Word *w = find(words.mid(i, n).join(QLatin1Char('_')))) { p.word = w; used = n; break; }
        out.append(p);
        i += used;
    }
    return out;
}

const Word *subject(const QVector<Part> &all)
{
    for (const Part &p : all) if (p.word && p.word->group != Group::None) return p.word;
    return nullptr;
}

struct Scale { const char *quantity; int bytes; double factor, offset; const char *unit; };
// The breakpoints of all known maps are round numbers with these.
constexpr Scale kAxes[] = {
    {"N", 1, 32, 0, "RPM"},                   {"N", 2, 1, 0, "RPM"},
    {"N_DIF", 2, 1, -32768, "RPM"},           {"N_SP_CH", 2, 1, 0, "RPM"},
    {"TCO", 1, 0.75, -48, "°C"},              {"TIA", 1, 0.75, -48, "°C"},
    {"TOIL", 1, 0.75, -48, "°C"},             {"MAF", 1, 5.4258, 0, "mg/stroke"},
    {"MAF", 2, 0.021194781, 0, "mg/stroke"},  {"MAF_KGH", 2, 0.25, 0, "kg/h"},
    {"MAF_FAC", 1, 0.0078125, 0, "×"},        {"MAF_ALTI", 1, 5.4258, 0, "mg/stroke"},
    {"MAF_RATIO", 1, 0.00390625, 0, "×"},     {"TPS", 1, 0.46875, 0, "°"},
    {"TPS_VIM", 1, 0.46875, 0, "°"},         {"TPS_GRD", 1, 11.7176, 0, "°/s"},
    {"AMP", 2, 0.0829187, 0, "hPa"},          {"VB", 1, 0.1016, 0, "V"},
    {"VS", 1, 1, 0, "km/h"},                  {"GR_MT", 1, 1, 0, ""},
    {"T_AST", 2, 0.1, 0, "s"},                {"TI_MV", 2, 0.004, 0, "ms"},
    {"TI_AD_FAC", 2, 1 / 32768.0, 0, "×"},    {"IGA_COP", 1, 0.375, -48, "°CRK"},
    {"IGA_CH", 2, 0.375 / 256, -48, "°CRK"},  {"ISAPWM", 2, 100 / 65536.0, 0, "%"},
    {"CPPWM", 1, 0.390625, 0, "%"},           {"FTL", 1, 0.392157, 0, "%"},
    {"DIAGCP_VOL", 1, 0.390625, 0, "%"},      {"DTP", 2, 0.00125, -40.96, "hPa"},
    {"TQR_REL", 1, 0.390625, 0, "%"},         {"VTIA", 1, 0.0196, 0, "V"},
    {"VTCO", 2, 5 / 65536.0, 0, "V"},         {"V_DTP", 2, 5 / 65536.0, 0, "V"},
    {"V_FTL", 1, 0.0196, 0, "V"},
};
// Factor 0: whatever it is.
constexpr Scale kCells[] = {
    {"IGA_T_CH", 0, 0.1, 0, "s"},       {"N_SP_T_CH", 0, 0.1, 0, "s"},    {"TI_T_CH", 0, 0.1, 0, "s"},
    {"IGA", 0, 0.375, 0, "°CRK"},       {"IGA", 0, 0.3735, 0, "°CRK"},    {"IGA", 0, 0.372, 0, "°CRK"},
    {"IGA", 0, 0.0014648, 0, "°CRK"},   {"IGAB", 0, 0.375, 0, "°CRK"},    {"KNKWB", 0, 0, 0, "°CRK"},
    {"KNKWE", 0, 0, 0, "°CRK"},         {"SOI", 0, 0, 0, "°CRK"},         {"EOI", 0, 0, 0, "°CRK"},
    {"TI", 0, 0.004, 0, "ms"},          {"TI", 0, 0.00399, 0, "ms"},      {"TI", 0, 0.032, 0, "ms"},
    {"TIB", 0, 0.004, 0, "ms"},         {"TIPR", 0, 0.004, 0, "ms"},      {"TD", 0, 0.004, 0, "ms"},
    {"T_IGC", 0, 0.004, 0, "ms"},       {"T", 0, 0.1, 0, "s"},            {"T", 0, 0.01, 0, "s"},
    {"ACCIN_DLY", 0, 0.01, 0, "s"},     {"N", 0, 32, 0, "RPM"},           {"N", 0, 1, 0, "RPM"},
    {"N", 0, 0.249, 0, "RPM"},          {"N_GRD", 0, 0, 0, ""},          {"ACIN_N_SP", 0, 1, 0, "RPM"},    {"DRI_ACIN_N_SP", 0, 1, 0, "RPM"},
    {"DRI_N_SP", 0, 1, 0, "RPM"},       {"DRI_2_ACIN_N_SP", 0, 1, 0, "RPM"}, {"DRI_2_N_SP", 0, 1, 0, "RPM"},
    {"TCO", 0, 0.75, 0, "°C"},          {"TIA", 0, 0.75, 0, "°C"},        {"TOIL", 0, 0.75, 0, "°C"},
    {"TEG", 0, 0.0625, 0, "°C"},        {"TEG", 0, 1.5686, 0, "°C"},      {"TEMP", 0, 0, 0, "°C"},
    {"MAF", 0, 5.447, 0, "mg/stroke"},  {"MAF", 0, 0.021195, 0, "mg/stroke"}, {"MAF", 0, 0.25, 0, "kg/h"},
    {"MAF_TAB", 0, 0.015625, 0, "kg/h"}, {"CPPWM", 0, 0.390625, 0, "%"},  {"DIAGCP_VOL", 0, 0.390625, 0, "%"},
    {"FTL", 0, 0.392157, 0, "%"},       {"ISAPWM", 0, 0.390625, 0, "%"},  {"ISAPWM", 0, 0.1953125, 0, "%"},
    {"ISAPWM", 0, 0.097656, 0, "%"},    {"ISAPWM", 0, 0.0972733, 0, "%"}, {"ISAPWM", 0, 0.0243183, 0, "%"},
    {"ISAPWM", 0, 0.00305157, 0, "%"},  {"ISAPWM", 0, 0.00152588, 0, "%"}, {"LSHPWM", 0, 0.390625, 0, "%"},
    {"LSHPWM", 0, 0.00152588, 0, "%"},  {"VLS_SP", 0, 0.01953125, 0, "V"}, {"TPS", 0, 0.468627, 0, "°"},
    {"TPS_GRD", 0, 11.7176, 0, "°/s"},  {"TPS_GRD", 0, 23.5276, 0, "°/s"}, {"DTP", 0, 0.00125, 0, "hPa"},
    {"TQI", 0, 2, 0, "Nm"},             {"TQFR", 0, 1, 0, "Nm"},
};

bool startsWith(const QString &body, const char *quantity)
{
    const QLatin1String q(quantity);
    return body.startsWith(q) && (body.size() == q.size() || body[q.size()] == QLatin1Char('_'));
}

} // namespace

QString SiemensNames::of(const MapInfo &m)
{
    static const QRegularExpression whole(QStringLiteral("^I[PD]_\\w+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression inside(QStringLiteral("\\bI[PD]_[A-Z0-9]\\w*"), QRegularExpression::CaseInsensitiveOption);
    if (const auto name = whole.match(m.name); name.hasMatch()) return name.captured().toUpper();
    if (ols::MapAutoDetect::isAutoName(m.name)) return {};       // describes its neighbours
    QString found;
    for (auto i = inside.globalMatch(m.description); i.hasNext();) {
        const QString name = i.next().captured().toUpper();
        if (name.startsWith(found)) found = name;                // some are cut off or lack their axes
        else if (!found.startsWith(name)) return {};
    }
    return found;
}

QStringList SiemensNames::words(const QString &name)
{
    return name.section(QStringLiteral("__"), 0, 0).toUpper().split(QLatin1Char('_'), Qt::SkipEmptyParts).mid(1);
}

QStringList SiemensNames::axes(const QString &name)
{
    return name.toUpper().split(QStringLiteral("__"), Qt::SkipEmptyParts).mid(1);
}

QString SiemensNames::explain(const QString &name, bool withAxes)
{
    const QVector<Part> all = parts(words(name));
    const Word *main = subject(all);
    QStringList about;
    for (const Part &p : all) {
        if (p.word == main && main) continue;
        const QString text = !p.word ? p.raw : *p.word->text ? tr(p.word->text) : QString();
        if (!text.isEmpty() && !about.contains(text)) about << text;
    }
    if (!main && about.isEmpty()) return {};
    QString s = main ? tr(main->text) : about.takeFirst();
    if (!about.isEmpty()) s = tr("%1 (%2)").arg(s, about.join(tr(", ")));
    QStringList by;
    if (withAxes) for (const QString &a : axes(name)) by << (axis(a, 0).name.isEmpty() ? a : axis(a, 0).name);
    return by.isEmpty() ? s : tr("%1, by %2").arg(s, by.join(QStringLiteral(" × ")));
}

SiemensNames::Purpose SiemensNames::purpose(const MapInfo &m, QString language)
{
    if (language.isEmpty()) language = tr("en", "language of the file with the purposes of maps");
    static QMutex mutex;                                         // also asked by worker threads
    static QHash<QString, QHash<QString, Purpose>> files;
    QMutexLocker locker(&mutex);
    auto file = files.constFind(language);
    if (file == files.cend()) {
        QHash<QString, Purpose> all;
        QFile f(QStringLiteral(":/maps_%1.tsv").arg(language));
        if (f.open(QIODevice::ReadOnly)) {
            const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
            for (const QString &line : lines) {
                const QStringList fields = line.split(QLatin1Char('\t'));
                if (!line.startsWith(QLatin1Char('#')) && fields.size() >= 3) all.insert(fields[0], {fields[1], fields[2]});
            }
        }
        file = files.insert(language, all);
    }
    if (file->isEmpty()) return {};
    if (const auto own = file->constFind(m.name); own != file->cend()) return *own;
    const QString name = of(m).section(QStringLiteral("__"), 0, 0);
    if (name.isEmpty()) return {};
    // One for the automatic, one for the manual gearbox: the same text, and which it is.
    const auto with = [&](const QString &key, const char *gearbox) {
        Purpose p = file->value(key);
        const Purpose which = file->value(QLatin1String(gearbox));
        if (p.title.isEmpty() || which.title.isEmpty()) return p;
        return Purpose{which.title.arg(p.title), p.text + which.text};
    };
    if (file->contains(name)) return with(name, file->contains(QLatin1Char('=') + name) ? "@manual" : "");
    QStringList parts = name.split(QLatin1Char('_'));
    if (!parts.removeAll(QStringLiteral("AT"))) return {};
    return with(parts.join(QLatin1Char('_')), "@automatic");
}

QString SiemensNames::group(const QString &name)
{
    const Word *w = subject(parts(words(name)));
    // A knock window or a diagnosis threshold is one, whatever it is made of.
    Group g = w ? w->group : Group::Other;
    const QStringList all = words(name);
    if (all.contains(QLatin1String("KNK"))) g = Group::Knock;
    else if (all.contains(QLatin1String("DIAG")) || all.contains(QLatin1String("ER"))) g = Group::Diagnosis;
    switch (g) {
    case Group::Ignition:    return tr("Ignition");
    case Group::Fuel:        return tr("Fuel");
    case Group::Idle:        return tr("Idle");
    case Group::Air:         return tr("Air and load");
    case Group::Knock:       return tr("Knock control");
    case Group::Lambda:      return tr("Lambda control");
    case Group::Temperature: return tr("Temperatures");
    case Group::Tank:        return tr("Tank ventilation");
    case Group::Diagnosis:   return tr("Diagnosis");
    case Group::Torque:      return tr("Torque");
    case Group::Speed:       return tr("Engine speed");
    case Group::None: case Group::Other: break;
    }
    return tr("Other");
}

SiemensNames::Quantity SiemensNames::axis(const QString &quantity, int bytes)
{
    Quantity out;
    const QStringList words = quantity.toUpper().split(QLatin1Char('_'), Qt::SkipEmptyParts);
    const QVector<Part> all = parts(words);
    const Word *main = subject(all);
    const bool known = std::any_of(all.cbegin(), all.cend(), [](const Part &p) { return p.word != nullptr; });
    if (!main && (!known || all.size() < 2)) return out;
    QStringList about;
    for (const Part &p : all) {
        if (main && p.word == main) continue;
        const QString text = !p.word ? p.raw : *p.word->text ? tr(p.word->text) : QString();
        if (!text.isEmpty() && !about.contains(text)) about << text;
    }
    if (!main) {
        out.name = about.join(tr(", "));
        return out;
    }
    out.name = about.isEmpty() ? tr(main->text) : tr("%1 (%2)").arg(tr(main->text), about.join(tr(", ")));
    const Scale *best = nullptr;
    for (const Scale &s : kAxes)
        if (s.bytes == bytes && startsWith(words.join(QLatin1Char('_')), s.quantity)
            && (!best || qstrlen(s.quantity) > qstrlen(best->quantity))) best = &s;
    // The scaling of a quantity does not hold for what is derived from it.
    static const QStringList derived = {QStringLiteral("GRD"), QStringLiteral("DIF"), QStringLiteral("SUB"), QStringLiteral("SP"),
                                        QStringLiteral("INT"), QStringLiteral("FAC"), QStringLiteral("RATIO"), QStringLiteral("DIAG"),
                                        QStringLiteral("AD"), QStringLiteral("VS")};
    if (!best) return out;
    const QStringList covered = QString::fromLatin1(best->quantity).split(QLatin1Char('_'));
    for (const QString &w : words) if (!covered.contains(w) && derived.contains(w)) return out;
    out.scaling.unit = QString::fromUtf8(best->unit);
    out.scaling.linA = best->factor;
    out.scaling.linB = best->offset;
    if (best->factor != 1 || best->offset != 0) out.scaling.type = CompuMethod::Type::Linear;
    out.hasScaling = true;
    return out;
}

QString SiemensNames::cellUnit(const QString &name, const CompuMethod &scaling)
{
    if (scaling.type == CompuMethod::Type::RationalFunction) return {};
    const double factor = scaling.type == CompuMethod::Type::Linear ? std::fabs(scaling.linA) : 1;
    const QStringList all = words(name);
    const QString body = all.join(QLatin1Char('_'));
    const Scale *best = nullptr;
    for (const Scale &s : kCells)
        if (startsWith(body, s.quantity) && (s.factor == 0 || std::fabs(s.factor - factor) < 0.003 * s.factor)
            && (!best || qstrlen(s.quantity) > qstrlen(best->quantity))) best = &s;
    const bool counts = all.contains(QLatin1String("CYCNR")) || all.contains(QLatin1String("STATE"));
    if (all.contains(QLatin1String("CYCNR")) && all.first() != QLatin1String("FAC")) return tr("cycles");
    if (best && !counts) return QString::fromUtf8(best->unit);
    // Limits of the lambda controller are in percent of the injection.
    if (body.startsWith(QLatin1String("LAM_MAX")) || body.startsWith(QLatin1String("LAM_MIN")) || body.startsWith(QLatin1String("LAM_DIF_MAX")))
        return QStringLiteral("%");
    static const QStringList multiplies = {QStringLiteral("FAC"), QStringLiteral("CRLC"), QStringLiteral("TI"), QStringLiteral("TQR"),
                                           QStringLiteral("LAM"), QStringLiteral("AJ")};
    if (factor < 0.2 && !all.contains(QLatin1String("STATE")) && std::any_of(all.cbegin(), all.cend(), [](const QString &w) { return multiplies.contains(w); }))
        return QStringLiteral("×");
    return {};
}
