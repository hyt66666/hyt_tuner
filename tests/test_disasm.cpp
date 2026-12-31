/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "testutil.h"
#include "ecu/C167.h"
#include <QCoreApplication>
#include <QRandomGenerator>

namespace {

// Name and length of all opcodes, copied from the table "Encoding" in the
// Instruction Set Manual for the C166 Family, V2.0.  "-" is undefined.
const char kManual[] =
    "ADD:2 ADDB:2 ADD:4 ADDB:4 ADD:4 ADDB:4 ADD:4 ADDB:4 ADD:2 ADDB:2 BFLDL:4 MUL:2 ROL:2 JMPR:2 BCLR:2 BSET:2 "
    "ADDC:2 ADDCB:2 ADDC:4 ADDCB:4 ADDC:4 ADDCB:4 ADDC:4 ADDCB:4 ADDC:2 ADDCB:2 BFLDH:4 MULU:2 ROL:2 JMPR:2 BCLR:2 BSET:2 "
    "SUB:2 SUBB:2 SUB:4 SUBB:4 SUB:4 SUBB:4 SUB:4 SUBB:4 SUB:2 SUBB:2 BCMP:4 PRIOR:2 ROR:2 JMPR:2 BCLR:2 BSET:2 "
    "SUBC:2 SUBCB:2 SUBC:4 SUBCB:4 SUBC:4 SUBCB:4 SUBC:4 SUBCB:4 SUBC:2 SUBCB:2 BMOVN:4 - ROR:2 JMPR:2 BCLR:2 BSET:2 "
    "CMP:2 CMPB:2 CMP:4 CMPB:4 - - CMP:4 CMPB:4 CMP:2 CMPB:2 BMOV:4 DIV:2 SHL:2 JMPR:2 BCLR:2 BSET:2 "
    "XOR:2 XORB:2 XOR:4 XORB:4 XOR:4 XORB:4 XOR:4 XORB:4 XOR:2 XORB:2 BOR:4 DIVU:2 SHL:2 JMPR:2 BCLR:2 BSET:2 "
    "AND:2 ANDB:2 AND:4 ANDB:4 AND:4 ANDB:4 AND:4 ANDB:4 AND:2 ANDB:2 BAND:4 DIVL:2 SHR:2 JMPR:2 BCLR:2 BSET:2 "
    "OR:2 ORB:2 OR:4 ORB:4 OR:4 ORB:4 OR:4 ORB:4 OR:2 ORB:2 BXOR:4 DIVLU:2 SHR:2 JMPR:2 BCLR:2 BSET:2 "
    "CMPI1:2 NEG:2 CMPI1:4 - MOV:4 - CMPI1:4 IDLE:4 MOV:2 MOVB:2 JB:4 - - JMPR:2 BCLR:2 BSET:2 "
    "CMPI2:2 CPL:2 CMPI2:4 - MOV:4 - CMPI2:4 PWRDN:4 MOV:2 MOVB:2 JNB:4 TRAP:2 JMPI:2 JMPR:2 BCLR:2 BSET:2 "
    "CMPD1:2 NEGB:2 CMPD1:4 - MOVB:4 DISWDT:4 CMPD1:4 SRVWDT:4 MOV:2 MOVB:2 JBC:4 CALLI:2 ASHR:2 JMPR:2 BCLR:2 BSET:2 "
    "CMPD2:2 CPLB:2 CMPD2:4 - MOVB:4 EINIT:4 CMPD2:4 SRST:4 MOV:2 MOVB:2 JNBS:4 CALLR:2 ASHR:2 JMPR:2 BCLR:2 BSET:2 "
    "MOVBZ:2 - MOVBZ:4 - MOV:4 MOVBZ:4 SCXT:4 - MOV:2 MOVB:2 CALLA:4 RET:2 NOP:2 JMPR:2 BCLR:2 BSET:2 "
    "MOVBS:2 ATOMIC:2 MOVBS:4 - MOV:4 MOVBS:4 SCXT:4 EXTP:4 MOV:2 MOVB:2 CALLS:4 RETS:2 EXTP:2 JMPR:2 BCLR:2 BSET:2 "
    "MOV:2 MOVB:2 PCALL:4 - MOVB:4 - MOV:4 MOVB:4 MOV:2 MOVB:2 JMPA:4 RETP:2 PUSH:2 JMPR:2 BCLR:2 BSET:2 "
    "MOV:2 MOVB:2 MOV:4 MOVB:4 MOVB:4 - MOV:4 MOVB:4 - - JMPS:4 RETI:2 POP:2 JMPR:2 BCLR:2 BSET:2 ";

C167::Line one(const QByteArray &hex, int at = 0x20000)
{
    QByteArray rom(0x80000, char(0xCC));
    const QByteArray b = QByteArray::fromHex(hex);
    rom.replace(at, b.size(), b);
    C167::Extend none;
    return C167::decode(rom, at, none);
}

void testManual()
{
    const QStringList all = QString::fromLatin1(kManual).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    CHECK(all.size() == 256, "table" << all.size());
    const QHash<int, QByteArray> fixed = {                   // valid with these bytes only
        {0x87, "87788787"}, {0x97, "97689797"}, {0xA7, "A758A7A7"}, {0xB7, "B748B7B7"}, {0xA5, "A55AA5A5"}, {0xB5, "B54AB5B5"},
        {0xD7, "D7402200"}, {0xDC, "DC41CC00"}};
    for (int op = 0; op < 256 && op < all.size(); ++op) {
        const auto l = one(fixed.value(op, QByteArray(1, char(op)).toHex() + "120000"));
        if (all[op] == QLatin1String("-")) { CHECK(l.name.isEmpty(), "undefined" << Qt::hex << op << l.name); continue; }
        CHECK(l.name == all[op].section(QLatin1Char(':'), 0, 0), "name" << Qt::hex << op << l.name << all[op]);
        CHECK(l.length == all[op].section(QLatin1Char(':'), 1).toInt(), "length" << Qt::hex << op << l.length);
        CHECK(!C167::explain(l).isEmpty() && !C167::explain(l).contains(QLatin1Char('%')), "explained" << l.text());
    }
}

void testOperands()
{
    const struct { const char *bytes, *text; } cases[] = {
        {"0045", "ADD R4, R5"},             {"2945", "SUBB RL2, #5"},           {"0849", "ADD R4, [R1]"},
        {"084D", "ADD R4, [R1+]"},          {"E6FC980F", "MOV R12, #0F98h"},    {"F2FD64F5", "MOV R13, F564h"},
        {"C2FDCAC5", "MOVBZ R13, C5CAh"},   {"F7F85DC3", "MOVB C35Dh, RL4"},    {"E054", "MOV R4, #5"},
        {"C084", "MOVBZ R4, RL4"},          {"D4450600", "MOV R4, [R5+#6]"},    {"C4450600", "MOV [R5+#6], R4"},
        {"8845", "MOV [-R5], R4"},          {"B845", "MOV [R5], R4"},           {"A845", "MOV R4, [R5]"},
        {"84040080", "MOV [R4], 8000h"},    {"5C34", "SHL R4, #3"},             {"4C34", "SHL R3, R4"},
        {"DA0C9C7E", "CALLS 0C:7E9C"},      {"EA002632", "JMPA cc_UC, 023226"}, {"9D04", "JMPR cc_NC, 02000A"},
        {"2DFF", "JMPR cc_Z, 020000"},      {"9A0D2D50", "JNB FD1Ah.5, 02005E"}, {"3EA3", "BCLR T5CON.3"},
        {"4A0D0E21", "BMOV FD1Ch.1, FD1Ah.2"}, {"0A0DF012", "BFLDL FD1Ah, #F0h, #12h"}, {"1A0D12F0", "BFLDH FD1Ah, #F0h, #12h"},
        {"EC88", "PUSH PSW"},               {"E6000022", "MOV DPP0, #2200h"},   {"AB0C", "CALLI cc_UC, [R12]"},
        {"9B08", "TRAP #4"},                {"4B44", "DIV R4"},                 {"C6031000", "SCXT DPP3, #10h"},
        {"F6F60EFE", "MOV MDL, R6"},        {"D7402200", "EXTP #022h, #1"},     {"D1B0", "EXTR #4"}};
    for (const auto &c : cases) CHECK(one(c.bytes).text() == QLatin1String(c.text), one(c.bytes).text() << "instead of" << c.text);

    using Flow = C167::Flow;
    const auto call = one("DA0C9C7E"), jump = one("0D7F"), back = one("3D80"), branch = one("EA202632");
    CHECK(call.flow == Flow::Call && call.target == 0x47E9C, "call into another segment" << Qt::hex << call.target);
    CHECK(jump.flow == Flow::Jump && jump.target == 0x20100 && back.flow == Flow::Branch && back.target == 0x1FF02, "relative");
    CHECK(branch.flow == Flow::Branch && branch.condition == 2 && branch.target == 0x23226, "JMPA");
    CHECK(one("DB00").flow == Flow::Return && one("CC00").flow == Flow::Next, "return");
    const auto load = one("E6FC980F"), read = one("F2FD64F5"), table = one("D4450680");
    CHECK(load.constant == 0x0F98 && load.reg == 12 && load.memory < 0, "number");
    CHECK(read.memory == 0xF564 && read.memoryBytes == 2 && read.access == C167::Access::Read && one("F6FD64F5").access == C167::Access::Write, "memory");
    CHECK(table.index == 0x8006, "table");
    CHECK(one("87000000").name.isEmpty(), "damaged protected instruction");
}

void testExtend()
{
    // EXTP #22h, #2 rules two instructions, EXTR names other registers
    const QByteArray rom = QByteArray::fromHex("D7502200F2F40040F2F40040F2F40040D180E6010100E6010100DC05F2F40040F2F40040").leftJustified(64, char(0xCC));
    C167::Extend state;
    QVector<C167::Line> l;
    for (int at = 0; l.size() < 10;) { l.append(C167::decode(rom, at, state)); at += l.last().length; }
    CHECK(l[0].text() == "EXTP #022h, #2", l[0].text());
    CHECK(l[1].extend.page == 0x22 && l[2].extend.page == 0x22 && l[3].extend.page == -1, "two instructions");
    CHECK(l[4].text() == "EXTR #1" && l[5].text() == "MOV F002h, #1" && l[6].text() == "MOV DPP1, #1", l[5].text() << l[6].text());
    CHECK(l[7].text() == "EXTS R5, #1" && l[8].extend.segment == -2 && l[9].extend.segment == -1, "in a register" << l[7].text());
}

void testAnything()
{
    QRandomGenerator rnd(5);
    QByteArray rom(4096, 0);
    for (char &c : rom) c = char(rnd.bounded(256));
    C167::Extend state;
    for (int at = -2; at < rom.size() + 4; ++at) {
        const auto l = C167::decode(rom, at, state);
        CHECK(l.length == 2 || l.length == 4, "length");
        CHECK(!C167::explain(l).isEmpty(), "explained" << l.text());
        CHECK(state.left >= 0 && state.left <= 4, "state");
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testManual();
    testOperands();
    testExtend();
    testAnything();
    return finish();
}
