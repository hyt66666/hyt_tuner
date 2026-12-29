/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "Formula.h"

#include <cmath>
#include <limits>

namespace {
enum Op {
    Num, Var0, /* Var0 + Formula::Var */
    Add = 20, Sub, Mul, Div, Pow, Neg,
    Lt, Gt, Le, Ge, Eq, Ne,
    Min, Max, Clamp, Round, Floor, Ceil, Abs, Sqrt, If
};
struct Function { const char *name; int op; int args; };
constexpr Function kFunctions[] = {
    {"min", Min, 2}, {"max", Max, 2}, {"clamp", Clamp, 3}, {"round", Round, 1},
    {"floor", Floor, 1}, {"ceil", Ceil, 1}, {"abs", Abs, 1}, {"sqrt", Sqrt, 1},
    {"if", If, 3},
};
constexpr const char *kVariables[Formula::VarCount] = {
    "x", "ori", "xaxis", "yaxis", "col", "row"
};
constexpr int kMaxDepth = 100;
bool isDigit(QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); }
} // namespace

bool Formula::parse(const QString &text)
{
    m_nodes.clear();
    m_root = -1;
    m_used = 0;
    m_error.clear();
    m_text = text;
    m_pos = m_depth = 0;

    int root = -1;
    if (text.trimmed().isEmpty())
        fail(tr("Enter a formula"));
    else
        root = comparison();
    skipSpace();
    if (m_error.isEmpty() && m_pos < m_text.size()) {
        const QChar c = m_text[m_pos];
        if (c == QLatin1Char('%'))
            fail(tr("Percent signs are not supported — write x * 1.05 for +5 %"));
        else if (c == QLatin1Char('='))
            fail(tr("Write only the new value, for example x * 1.05"));
        else
            fail(tr("Unexpected \"%1\" at position %2").arg(c).arg(m_pos + 1));
    }
    if (m_error.isEmpty()) m_root = root;
    m_text.clear();
    return isValid();
}

int Formula::fail(const QString &message)
{
    if (m_error.isEmpty()) m_error = message;
    return -1;
}

int Formula::add(int op, int a, int b, int c, double num)
{
    m_nodes.append({op, num, a, b, c});
    return m_nodes.size() - 1;
}

void Formula::skipSpace()
{
    while (m_pos < m_text.size() && m_text[m_pos].isSpace()) ++m_pos;
}

bool Formula::accept(const char *token)
{
    skipSpace();
    const QLatin1String t(token);
    if (!QStringView(m_text).mid(m_pos).startsWith(t)) return false;
    m_pos += t.size();
    return true;
}

int Formula::comparison()
{
    if (++m_depth > kMaxDepth) return fail(tr("The formula is nested too deeply"));
    int left = sum();
    static constexpr struct { const char *token; int op; } ops[] = {
        {"<=", Le}, {">=", Ge}, {"==", Eq}, {"!=", Ne}, {"<", Lt}, {">", Gt}};
    for (const auto &o : ops) {
        if (!m_error.isEmpty()) break;
        if (accept(o.token)) { left = add(o.op, left, sum()); break; }
    }
    --m_depth;
    return m_error.isEmpty() ? left : -1;
}

int Formula::sum()
{
    int left = product();
    while (m_error.isEmpty()) {
        if (accept("+"))      left = add(Add, left, product());
        else if (accept("-")) left = add(Sub, left, product());
        else break;
    }
    return left;
}

int Formula::product()
{
    int left = unary();
    while (m_error.isEmpty()) {
        if (accept("*"))      left = add(Mul, left, unary());
        else if (accept("/")) left = add(Div, left, unary());
        else break;
    }
    return left;
}

int Formula::unary()
{
    if (++m_depth > kMaxDepth) return fail(tr("The formula is nested too deeply"));
    int n;
    if (accept("-"))      n = add(Neg, unary());
    else if (accept("+")) n = unary();
    else                  n = power();
    --m_depth;
    return n;
}

int Formula::power()
{
    const int base = primary();
    if (m_error.isEmpty() && accept("^")) return add(Pow, base, unary());
    return base;
}

int Formula::primary()
{
    if (!m_error.isEmpty()) return -1;
    if (accept("(")) {
        const int inner = comparison();
        if (m_error.isEmpty() && !accept(")")) return fail(tr("A closing bracket is missing"));
        return inner;
    }
    skipSpace();
    const int start = m_pos;
    auto at = [&](int i) { return i < m_text.size() ? m_text[i] : QChar(); };

    if (isDigit(at(m_pos)) || at(m_pos) == QLatin1Char('.')) {
        while (isDigit(at(m_pos)) || at(m_pos) == QLatin1Char('.')) ++m_pos;
        if (at(m_pos).toLower() == QLatin1Char('e')) {          // 1e-3
            int p = m_pos + 1;
            if (at(p) == QLatin1Char('+') || at(p) == QLatin1Char('-')) ++p;
            if (isDigit(at(p))) {
                while (isDigit(at(p))) ++p;
                m_pos = p;
            }
        }
        const QString number = m_text.mid(start, m_pos - start);
        bool ok = false;
        const double v = number.toDouble(&ok);
        return ok ? add(Num, -1, -1, -1, v) : fail(tr("\"%1\" is not a number").arg(number));
    }

    while (at(m_pos).isLetterOrNumber() || at(m_pos) == QLatin1Char('_')) ++m_pos;
    const QString name = m_text.mid(start, m_pos - start).toLower();
    if (name.isEmpty())
        return fail(start < m_text.size()
            ? tr("Unexpected \"%1\" at position %2").arg(m_text[start]).arg(start + 1)
            : tr("The formula is incomplete"));

    for (int i = 0; i < VarCount; ++i)
        if (name == QLatin1String(kVariables[i])) {
            m_used |= 1u << i;
            return add(Var0 + i);
        }
    for (const Function &f : kFunctions) {
        if (name != QLatin1String(f.name)) continue;
        int args[3] = {-1, -1, -1};
        if (!accept("(")) return fail(tr("%1 needs brackets").arg(name));
        for (int i = 0; i < f.args; ++i) {
            if (i && !accept(","))
                return fail(tr("%1 needs %2 values, separated by commas").arg(name).arg(f.args));
            args[i] = comparison();
            if (!m_error.isEmpty()) return -1;
        }
        if (!accept(")"))
            return fail(tr("%1 needs %2 values, separated by commas").arg(name).arg(f.args));
        return add(f.op, args[0], args[1], args[2]);
    }
    return fail(tr("Unknown name \"%1\"").arg(name));
}

double Formula::evaluate(const Inputs &in) const
{
    return isValid() ? eval(m_root, in) : std::numeric_limits<double>::quiet_NaN();
}

double Formula::eval(int i, const Inputs &in) const
{
    const Node &n = m_nodes[i];
    if (n.op == Num) return n.num;
    if (n.op >= Var0 && n.op < Var0 + VarCount) return in.v[n.op - Var0];

    const double a = eval(n.a, in);
    if (n.op == If) return std::isnan(a) ? a : eval(a != 0.0 ? n.b : n.c, in);
    const double b = n.b >= 0 ? eval(n.b, in) : 0.0;
    const double c = n.c >= 0 ? eval(n.c, in) : 0.0;
    // Comparisons and min/max would silently swallow a NaN operand.
    if (std::isnan(a) || std::isnan(b) || std::isnan(c))
        return std::numeric_limits<double>::quiet_NaN();
    switch (n.op) {
    case Add: return a + b;
    case Sub: return a - b;
    case Mul: return a * b;
    case Div: return b != 0.0 ? a / b : std::numeric_limits<double>::quiet_NaN();
    case Pow: return std::pow(a, b);
    case Neg: return -a;
    case Lt:  return a < b;
    case Gt:  return a > b;
    case Le:  return a <= b;
    case Ge:  return a >= b;
    case Eq:  return a == b;
    case Ne:  return a != b;
    case Min: return std::fmin(a, b);
    case Max: return std::fmax(a, b);
    case Clamp: return std::fmin(std::fmax(a, b), c);
    case Round: return std::round(a);
    case Floor: return std::floor(a);
    case Ceil:  return std::ceil(a);
    case Abs:   return std::fabs(a);
    case Sqrt:  return std::sqrt(a);
    default: break;
    }
    return std::numeric_limits<double>::quiet_NaN();
}
