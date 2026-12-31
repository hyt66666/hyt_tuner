/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "C167.h"

#include <QHash>
#include <QtEndian>

namespace {

const char *const kConditions[16] = {"cc_UC", "cc_NET", "cc_Z", "cc_NZ", "cc_V", "cc_NV", "cc_N", "cc_NN",
                                     "cc_C", "cc_NC", "cc_SGT", "cc_SLE", "cc_SLT", "cc_SGE", "cc_UGT", "cc_ULE"};
const char *const kArithmetic[8] = {"ADD", "ADDC", "SUB", "SUBC", "CMP", "XOR", "AND", "OR"};
const char *const kCompareStep[4] = {"CMPI1", "CMPI2", "CMPD1", "CMPD2"};

QString s(const char *t) { return QString::fromLatin1(t); }
QString hex(int v, int digits = 4) { return QStringLiteral("%1h").arg(QString::number(v, 16).toUpper(), digits, QLatin1Char('0')); }
QString number(int v) { return QLatin1Char('#') + (v < 10 ? QString::number(v) : hex(v, v > 0xFF ? 4 : 2)); }
QString word(int n) { return QStringLiteral("R%1").arg(n); }
QString byteOf(int n) { return QStringLiteral("R%1%2").arg(QLatin1Char(n & 1 ? 'H' : 'L')).arg(n / 2); }
QString at(int n) { return QStringLiteral("[R%1]").arg(n); }

// Registers of the processor by their short address.
QHash<int, QString> makeRegisters()
{
    QHash<int, QString> r;
    const auto add = [&](int from, std::initializer_list<const char *> names) { for (const char *n : names) r.insert(from++, s(n)); };
    const auto row = [&](int from, const char *pattern, int first, int count)
    { for (int i = 0; i < count; ++i) r.insert(from + i, s(pattern).arg(first + i)); };
    add(0x00, {"DPP0", "DPP1", "DPP2", "DPP3", "CSP"});
    add(0x06, {"MDH", "MDL", "CP", "SP", "STKOV", "STKUN"});
    row(0x0C, "ADDRSEL%1", 1, 4);
    row(0x20, "T%1", 2, 5);
    add(0x25, {"CAPREL"});
    add(0x28, {"T0", "T1", "T0REL", "T1REL"});
    row(0x30, "CC%1", 16, 16);
    row(0x40, "CC%1", 0, 16);
    add(0x50, {"ADDAT"});
    add(0x57, {"WDT", "S0TBUF", "S0RBUF", "S0BG"});
    row(0x60, "PECC%1", 0, 8);
    add(0x80, {"P0L", "P0H", "P1L", "P1H"});
    add(0x86, {"BUSCON0", "MDC", "PSW", "SYSCON"});
    row(0x8A, "BUSCON%1", 1, 4);
    add(0x8E, {"ZEROS", "ONES"});
    row(0x91, "CCM%1", 4, 4);
    row(0xA0, "T%1CON", 2, 5);
    add(0xA8, {"T01CON"});
    row(0xA9, "CCM%1", 0, 4);
    row(0xB0, "T%1IC", 2, 5);
    add(0xB5, {"CRIC", "S0TIC", "S0RIC", "S0EIC", "SSCTIC", "SSCRIC", "SSCEIC"});
    row(0xBC, "CC%1IC", 0, 16);
    add(0xCC, {"ADCIC", "ADEIC", "T0IC", "T1IC", "ADCON", "P5"});
    add(0xD6, {"TFR", "WDTCON", "S0CON", "SSCCON"});
    add(0xE0, {"P2", "DP2", "P3", "DP3", "P4", "DP4", "P6", "DP6", "P7", "DP7", "P8", "DP8"});
    return r;
}
const QHash<int, QString> &registers()
{
    static const QHash<int, QString> all = makeRegisters();
    return all;
}

QString shortRegister(int r, bool bytes, bool extended)
{
    if (r >= 0xF0) return bytes ? byteOf(r & 15) : word(r & 15);
    if (extended) return hex(0xF000 + 2 * r);
    const QString name = registers().value(r);
    return name.isEmpty() ? hex(0xFE00 + 2 * r) : name;
}

QString bit(int offset, int n, bool extended)
{
    return (offset < 0x80 ? hex(0xFD00 + 2 * offset) : shortRegister(offset, false, extended)) + QLatin1Char('.') + QString::number(n);
}

} // namespace

QString C167::registerName(int address)
{
    return address >= 0xFE00 && address < 0xFFE0 && address % 2 == 0 ? registers().value((address - 0xFE00) / 2) : QString();
}

C167::Line C167::decode(const QByteArray &rom, int offset, Extend &state)
{
    Line l;
    l.at = offset;
    l.extend = state;
    if (state.left > 0 && --state.left == 0) state = {};
    if (offset < 0 || offset + 2 > rom.size()) return l;
    const auto *p = reinterpret_cast<const uchar *>(rom.constData()) + offset;
    const int op = p[0], arg = p[1], high = op >> 4, low = op & 15, n = arg >> 4, m = arg & 15;
    const bool isLong = (low >= 2 && low <= 7) || low == 10;
    if (isLong && offset + 4 > rom.size()) return l;
    const int operand = isLong ? qFromLittleEndian<quint16>(p + 2) : 0;
    const bool ext = l.extend.registers;
    const int next = offset + (isLong ? 4 : 2);
    const auto file = [&](int cpu) { return cpu & int(rom.size() - 1); };
    const auto set = [&](const char *name, const QString &operands = {}) { l.name = s(name); l.operands = operands; };
    const auto two = [](const QString &a, const QString &b) { return a + QStringLiteral(", ") + b; };
    const auto memory = [&](int bytes, Access a) {
        l.memory = operand;
        l.memoryBytes = bytes;
        l.access = a;
        const QString name = l.extend.page == -1 && l.extend.segment == -1 ? registerName(operand) : QString();
        return name.isEmpty() ? hex(operand) : name;
    };
    const auto data = [&](int bytes) {                       // number of a long instruction
        const int v = bytes == 1 ? operand & 0xFF : operand;
        if (bytes == 2) l.constant = v;
        return number(v);
    };
    const auto reg = [&](bool bytes) { return shortRegister(arg, bytes, ext); };
    const auto loads = [&](int r) { l.reg = r; };
    const auto indexed = [&](int r) { l.index = operand; return QStringLiteral("[R%1+%2]").arg(r).arg(number(operand)); };
    const auto place = [&](int target) {
        l.target = target;
        return QString::number(target, 16).toUpper().rightJustified(6, QLatin1Char('0'));
    };
    const auto relative = [&](int words) { return place(next + 2 * qint8(words)); };
    const auto near = [&] { return place((offset & ~0xFFFF) | operand); };       // in the same 64 KB
    const auto extended = [&](bool page) {
        // 0: segment or none, 1: page, 2 and 3: with the extended registers
        const int kind = arg >> 6, count = (arg >> 4 & 3) + 1;
        state = {};
        state.left = count;
        state.registers = kind >= 2;
        if (low == 7 && page) (kind & 1 ? state.page : state.segment) = kind & 1 ? operand & 0x3FF : operand & 0xFF;
        else if (page) (kind & 1 ? state.page : state.segment) = -2;
        return QStringLiteral("#%1").arg(count);
    };

    l.length = isLong ? 4 : 2;
    switch (low) {
    case 0: case 1: {
        const bool b = low == 1;
        const auto r = [&](int i) { return b ? byteOf(i) : word(i); };
        if (high < 8) {
            l.name = s(kArithmetic[high]);
            l.operands = two(r(n), r(m));
        } else if (op >= 0x80 && op <= 0xB0 && !b) set(kCompareStep[high - 8], two(word(m), number(n)));
        else if (op == 0x81) set("NEG", word(n));
        else if (op == 0x91) set("CPL", word(n));
        else if (op == 0xA1) set("NEGB", byteOf(n));
        else if (op == 0xB1) set("CPLB", byteOf(n));
        else if (op == 0xC0) { set("MOVBZ", two(word(m), byteOf(n))); loads(m); }
        else if (op == 0xD0) { set("MOVBS", two(word(m), byteOf(n))); loads(m); }
        else if (op == 0xD1) { const bool r2 = arg & 0x80; const QString c = extended(false); set(r2 ? "EXTR" : "ATOMIC", c); }
        else if (op == 0xE0 || op == 0xE1) { set(b ? "MOVB" : "MOV", two(r(m), number(n))); if (!b) loads(m); }
        else if (op == 0xF0 || op == 0xF1) { set(b ? "MOVB" : "MOV", two(r(n), r(m))); if (!b) loads(n); }
        if (high < 8 && b) l.name += QLatin1Char('B');
        break;
    }
    case 2: case 3: {
        const bool b = low == 3;
        if (high < 8) {
            l.name = s(kArithmetic[high]) + (b ? QStringLiteral("B") : QString());
            l.operands = two(reg(b), memory(b ? 1 : 2, Access::Read));
        } else if (!b && high < 12) set(kCompareStep[high - 8], two(word(m), memory(2, Access::Read)));
        else if (op == 0xC2 || op == 0xD2) { set(op == 0xC2 ? "MOVBZ" : "MOVBS", two(reg(false), memory(1, Access::Read))); if (arg >= 0xF0) loads(m); }
        else if (op == 0xE2) {
            l.flow = Flow::Call;
            set("PCALL", two(reg(false), near()));
        } else if (op == 0xF2 || op == 0xF3) { set(b ? "MOVB" : "MOV", two(reg(b), memory(b ? 1 : 2, Access::Read))); if (!b && arg >= 0xF0) loads(m); }
        break;
    }
    case 4: case 5: {
        const bool b = low == 5;
        if (high < 8 && high != 4) {
            l.name = s(kArithmetic[high]) + (b ? QStringLiteral("B") : QString());
            l.operands = two(memory(b ? 1 : 2, Access::Write), reg(b));
        } else if (op == 0x84 || op == 0xA4) set(op == 0x84 ? "MOV" : "MOVB", two(at(m), memory(op == 0x84 ? 2 : 1, Access::Read)));
        else if (op == 0x94 || op == 0xB4) set(op == 0x94 ? "MOV" : "MOVB", two(memory(op == 0x94 ? 2 : 1, Access::Write), at(m)));
        else if (op == 0xC4) set("MOV", two(indexed(m), word(n)));
        else if (op == 0xE4) set("MOVB", two(indexed(m), byteOf(n)));
        else if (op == 0xD4) { set("MOV", two(word(n), indexed(m))); loads(n); }
        else if (op == 0xF4) set("MOVB", two(byteOf(n), indexed(m)));
        else if (op == 0xA5 && arg == 0x5A && operand == 0xA5A5) set("DISWDT");
        else if (op == 0xB5 && arg == 0x4A && operand == 0xB5B5) set("EINIT");
        else if (op == 0xC5 || op == 0xD5) set(op == 0xC5 ? "MOVBZ" : "MOVBS", two(memory(2, Access::Write), reg(true)));
        break;
    }
    case 6: case 7: {
        const bool b = low == 7;
        if (high < 8) {
            l.name = s(kArithmetic[high]) + (b ? QStringLiteral("B") : QString());
            l.operands = two(reg(b), data(b ? 1 : 2));
        } else if (!b && high < 12) set(kCompareStep[high - 8], two(word(m), data(2)));
        else if (op == 0x87 && arg == 0x78 && operand == 0x8787) set("IDLE");
        else if (op == 0x97 && arg == 0x68 && operand == 0x9797) set("PWRDN");
        else if (op == 0xA7 && arg == 0x58 && operand == 0xA7A7) set("SRVWDT");
        else if (op == 0xB7 && arg == 0x48 && operand == 0xB7B7) { set("SRST"); l.flow = Flow::Return; }
        else if (op == 0xC6) set("SCXT", two(reg(false), data(2)));
        else if (op == 0xD6) set("SCXT", two(reg(false), memory(2, Access::Read)));
        else if (op == 0xD7) {
            static const char *const names[] = {"EXTS", "EXTP", "EXTSR", "EXTPR"};
            const QString c = extended(true);
            const bool page = arg & 0x40;
            set(names[arg >> 6], two(QLatin1Char('#') + hex(page ? operand & 0x3FF : operand & 0xFF, page ? 3 : 2), c));
        } else if (op == 0xE6 || op == 0xE7) { set(b ? "MOVB" : "MOV", two(reg(b), data(b ? 1 : 2))); if (!b && arg >= 0xF0) loads(m); }
        else if (op == 0xF6 || op == 0xF7) set(b ? "MOVB" : "MOV", two(memory(b ? 1 : 2, Access::Write), reg(b)));
        break;
    }
    case 8: case 9: {
        const bool b = low == 9;
        const auto r = [&](int i) { return b ? byteOf(i) : word(i); };
        const auto plus = [](int i) { return QStringLiteral("[R%1+]").arg(i); };
        const char *mov = b ? "MOVB" : "MOV";
        if (high < 8) {
            l.name = s(kArithmetic[high]) + (b ? QStringLiteral("B") : QString());
            l.operands = two(r(n), m < 8 ? number(m) : m < 12 ? at(m & 3) : plus(m & 3));
        }
        else if (high == 8)  set(mov, two(QStringLiteral("[-R%1]").arg(m), r(n)));
        else if (high == 9)  { set(mov, two(r(n), plus(m))); if (!b) loads(n); }
        else if (high == 10) { set(mov, two(r(n), at(m))); if (!b) loads(n); }
        else if (high == 11) set(mov, two(at(m), r(n)));
        else if (high == 12) set(mov, two(at(n), at(m)));
        else if (high == 13) set(mov, two(plus(n), at(m)));
        else if (high == 14) set(mov, two(at(n), plus(m)));
        break;
    }
    case 10: {
        const int second = operand & 0xFF, third = operand >> 8;
        const QString field = bit(arg, 0, ext).section(QLatin1Char('.'), 0, 0);
        static const char *const bits[] = {"BCMP", "BMOVN", "BMOV", "BOR", "BAND", "BXOR"};
        static const char *const jumps[] = {"JB", "JNB", "JBC", "JNBS"};
        if (op == 0x0A)      set("BFLDL", two(two(field, QLatin1Char('#') + hex(second, 2)), QLatin1Char('#') + hex(third, 2)));
        else if (op == 0x1A) set("BFLDH", two(two(field, QLatin1Char('#') + hex(third, 2)), QLatin1Char('#') + hex(second, 2)));
        else if (high < 8)   set(bits[high - 2], two(bit(second, third & 15, ext), bit(arg, third >> 4, ext)));
        else if (high < 12)  { l.flow = Flow::Branch; set(jumps[high - 8], two(bit(arg, third >> 4, ext), relative(second))); }
        else if (op == 0xCA || op == 0xEA) {
            l.condition = n;
            l.flow = op == 0xCA ? Flow::Call : n ? Flow::Branch : Flow::Jump;
            set(op == 0xCA ? "CALLA" : "JMPA", two(s(kConditions[n]), near()));
        } else {
            l.target = file(arg << 16 | operand);
            l.flow = op == 0xDA ? Flow::Call : Flow::Jump;
            set(op == 0xDA ? "CALLS" : "JMPS", hex(arg, 2).chopped(1) + QLatin1Char(':') + hex(operand).chopped(1));
        }
        break;
    }
    case 11:
        if (op == 0x0B) set("MUL", two(word(n), word(m)));
        else if (op == 0x1B) set("MULU", two(word(n), word(m)));
        else if (op == 0x2B) set("PRIOR", two(word(n), word(m)));
        else if (op == 0x4B) set("DIV", word(n));
        else if (op == 0x5B) set("DIVU", word(n));
        else if (op == 0x6B) set("DIVL", word(n));
        else if (op == 0x7B) set("DIVLU", word(n));
        else if (op == 0x9B) { set("TRAP", number(arg >> 1)); l.flow = Flow::Call; }
        else if (op == 0xAB) { set("CALLI", two(s(kConditions[n]), at(m))); l.flow = Flow::Call; l.condition = n; }
        else if (op == 0xBB) { l.flow = Flow::Call; set("CALLR", relative(arg)); }
        else if (op >= 0xCB) {
            static const char *const names[] = {"RET", "RETS", "RETP", "RETI"};
            l.flow = Flow::Return;
            set(names[high - 12], op == 0xEB ? reg(false) : QString());
        }
        break;
    case 12: {
        static const char *const shifts[] = {"ROL", "ROR", "SHL", "SHR", nullptr, "ASHR"};
        const char *shift = high < 12 ? shifts[high / 2] : nullptr;
        if (shift) set(shift, high % 2 ? two(word(m), number(n)) : two(word(n), word(m)));
        else if (op == 0x9C) { set("JMPI", two(s(kConditions[n]), at(m))); l.condition = n; l.flow = n ? Flow::Branch : Flow::Jump; }
        else if (op == 0xCC) set("NOP");
        else if (op == 0xDC) {
            static const char *const names[] = {"EXTS", "EXTP", "EXTSR", "EXTPR"};
            const QString c = extended(true);
            set(names[arg >> 6], two(word(m), c));
        } else if (op == 0xEC) set("PUSH", reg(false));
        else if (op == 0xFC) set("POP", reg(false));
        break;
    }
    case 13:
        l.condition = high;
        l.flow = high ? Flow::Branch : Flow::Jump;
        set("JMPR", two(s(kConditions[high]), relative(arg)));
        break;
    case 14: set("BCLR", bit(arg, high, ext)); break;
    case 15: set("BSET", bit(arg, high, ext)); break;
    }
    return l;
}

QString C167::conditionText(int condition)
{
    switch (condition) {
    case 1:  return tr("if not equal and not the end of a table");
    case 2:  return tr("if equal or zero");
    case 3:  return tr("if not equal or not zero");
    case 4:  return tr("if the result did not fit");
    case 5:  return tr("if the result did fit");
    case 6:  return tr("if negative");
    case 7:  return tr("if not negative");
    case 8:  return tr("if less");
    case 9:  return tr("if greater or equal");
    case 10: return tr("if greater (with sign)");
    case 11: return tr("if less or equal (with sign)");
    case 12: return tr("if less (with sign)");
    case 13: return tr("if greater or equal (with sign)");
    case 14: return tr("if greater");
    case 15: return tr("if less or equal");
    }
    return {};
}

QString C167::explain(const Line &l)
{
    const QString a = l.operands.section(QStringLiteral(", "), 0, 0), b = l.operands.section(QStringLiteral(", "), 1);
    QString n = l.name;
    if (n.isEmpty()) return tr("Not an instruction, probably data.");
    const auto is = [&](std::initializer_list<const char *> names) { for (const char *x : names) if (n == QLatin1String(x)) return true; return false; };
    const QString when = conditionText(l.condition);
    const auto conditional = [&](const QString &text) { return when.isEmpty() ? text : tr("%1, %2.").arg(text.chopped(1), when); };

    if (is({"MOV", "MOVB"}))     return tr("Copies %1 to %2.").arg(b, a);
    if (n == QLatin1String("MOVBZ")) return tr("Copies the byte %1 to the word %2, upper half zero.").arg(b, a);
    if (n == QLatin1String("MOVBS")) return tr("Copies the byte %1 to the word %2, keeping its sign.").arg(b, a);
    if (is({"ADD", "ADDB"}))     return tr("Adds %1 to %2.").arg(b, a);
    if (is({"ADDC", "ADDCB"}))   return tr("Adds %1 and the carry to %2.").arg(b, a);
    if (is({"SUB", "SUBB"}))     return tr("Subtracts %1 from %2.").arg(b, a);
    if (is({"SUBC", "SUBCB"}))   return tr("Subtracts %1 and the carry from %2.").arg(b, a);
    if (is({"CMP", "CMPB"}))     return tr("Compares %1 with %2. The next jump depends on it.").arg(a, b);
    if (is({"CMPI1", "CMPI2"}))  return tr("Compares %1 with %2, then adds %3 to %1.").arg(a, b, n.right(1));
    if (is({"CMPD1", "CMPD2"}))  return tr("Compares %1 with %2, then subtracts %3 from %1.").arg(a, b, n.right(1));
    if (is({"AND", "ANDB"}))     return tr("Keeps only the bits of %1 that are set in %2.").arg(a, b);
    if (is({"OR", "ORB"}))       return tr("Sets the bits of %1 that are set in %2.").arg(a, b);
    if (is({"XOR", "XORB"}))     return tr("Inverts the bits of %1 that are set in %2.").arg(a, b);
    if (is({"NEG", "NEGB"}))     return tr("Changes the sign of %1.").arg(a);
    if (is({"CPL", "CPLB"}))     return tr("Inverts all bits of %1.").arg(a);
    if (is({"MUL", "MULU"}))     return tr("Multiplies %1 by %2. The result is in MDH and MDL.").arg(a, b);
    if (is({"DIV", "DIVU"}))     return tr("Divides MDL by %1. The result is in MDL, the rest in MDH.").arg(a);
    if (is({"DIVL", "DIVLU"}))   return tr("Divides MDH:MDL by %1. The result is in MDL, the rest in MDH.").arg(a);
    if (n == QLatin1String("SHL"))   return tr("Shifts %1 left by %2 bits: each one doubles it.").arg(a, b);
    if (is({"SHR", "ASHR"}))     return tr("Shifts %1 right by %2 bits: each one halves it.").arg(a, b);
    if (is({"ROL", "ROR"}))      return tr("Rotates the bits of %1 by %2.").arg(a, b);
    if (n == QLatin1String("PRIOR")) return tr("Counts the zeros in front of %1 and stores the number in %2.").arg(b, a);
    if (n == QLatin1String("BSET"))  return tr("Sets the bit %1.").arg(a);
    if (n == QLatin1String("BCLR"))  return tr("Clears the bit %1.").arg(a);
    if (n == QLatin1String("BMOV"))  return tr("Copies the bit %1 to %2.").arg(b, a);
    if (n == QLatin1String("BMOVN")) return tr("Copies the inverted bit %1 to %2.").arg(b, a);
    if (n == QLatin1String("BCMP"))  return tr("Compares the bit %1 with %2.").arg(a, b);
    if (is({"BAND", "BOR", "BXOR"})) return tr("Combines the bit %1 with %2 (%3).").arg(a, b, n.mid(1));
    if (is({"BFLDL", "BFLDH"}))  return tr("Changes several bits of %1 at once: %2 (which ones, to what).").arg(a, b);
    if (n == QLatin1String("JB"))    return tr("Jumps to %1 if the bit %2 is set.").arg(b, a);
    if (n == QLatin1String("JNB"))   return tr("Jumps to %1 if the bit %2 is not set.").arg(b, a);
    if (n == QLatin1String("JBC"))   return tr("Jumps to %1 if the bit %2 is set, and clears it.").arg(b, a);
    if (n == QLatin1String("JNBS"))  return tr("Jumps to %1 if the bit %2 is not set, and sets it.").arg(b, a);
    const QString to = l.target < 0 ? QString() : QStringLiteral("0x%1").arg(l.target, 6, 16, QLatin1Char('0'));
    if (is({"JMPR", "JMPA"}) || n == QLatin1String("JMPS")) return conditional(tr("Goes on at %1.").arg(to));
    if (n == QLatin1String("JMPI"))  return conditional(tr("Goes on at the address in %1.").arg(b));
    if (is({"CALLA", "CALLS", "CALLR", "PCALL"})) return conditional(tr("Runs the subroutine at %1 and comes back.").arg(to));
    if (n == QLatin1String("CALLI")) return conditional(tr("Runs the subroutine whose address is in %1 and comes back.").arg(b));
    if (n == QLatin1String("TRAP"))  return tr("Runs the interrupt routine %1.").arg(a);
    if (is({"RET", "RETS", "RETP"})) return tr("End of the subroutine: goes back to where it was called.");
    if (n == QLatin1String("RETI"))  return tr("End of the interrupt routine.");
    if (n == QLatin1String("PUSH"))  return tr("Saves %1 on the stack.").arg(a);
    if (n == QLatin1String("POP"))   return tr("Gets %1 back from the stack.").arg(a);
    if (n == QLatin1String("SCXT"))  return tr("Saves %1 on the stack and loads it with %2.").arg(a, b);
    if (n == QLatin1String("NOP"))   return tr("Does nothing.");
    if (n == QLatin1String("ATOMIC")) return tr("The next instructions (%1) are not interrupted.").arg(a);
    if (n == QLatin1String("EXTR"))  return tr("The next instructions (%1) use the extended registers.").arg(a);
    if (n.startsWith(QLatin1String("EXTP"))) return tr("The next instructions (%1) use data page %2.").arg(b, a);
    if (n.startsWith(QLatin1String("EXTS"))) return tr("The next instructions (%1) use data segment %2.").arg(b, a);
    if (n == QLatin1String("SRVWDT")) return tr("Tells the watchdog that the program is still running.");
    if (n == QLatin1String("DISWDT")) return tr("Switches the watchdog off.");
    if (n == QLatin1String("EINIT"))  return tr("End of the start-up.");
    if (n == QLatin1String("SRST"))   return tr("Restarts the ECU.");
    if (n == QLatin1String("IDLE"))   return tr("Waits for the next interrupt.");
    if (n == QLatin1String("PWRDN"))  return tr("Switches the processor off.");
    return {};
}
