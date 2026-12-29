/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QCoreApplication>
#include <QString>
#include <QVector>

// Small arithmetic expression, e.g.  if(xaxis > 3000, x * 1.05, x)
//
//   x      current cell value        ori    the same cell in the original ROM
//   xaxis  column breakpoint         yaxis  row breakpoint
//   col    column number (from 1)    row    row number (from 1)
//   + - * / ^ ( )   < > <= >= == !=
//   min max clamp(v,lo,hi) round floor ceil abs sqrt if(cond,a,b)
class Formula {
    Q_DECLARE_TR_FUNCTIONS(Formula)
public:
    enum Var { X, Original, XAxis, YAxis, Col, Row, VarCount };
    struct Inputs { double v[VarCount] = {0, 0, 0, 0, 0, 0}; };

    // Returns false and sets errorString() when the text is not a valid formula.
    bool parse(const QString &text);
    bool isValid() const { return m_root >= 0; }
    QString errorString() const { return m_error; }

    bool uses(Var v) const { return m_used & (1u << v); }
    // NaN / infinity when the maths has no result (division by zero, …).
    double evaluate(const Inputs &in) const;

private:
    struct Node { int op = 0; double num = 0; int a = -1, b = -1, c = -1; };
    double eval(int node, const Inputs &in) const;
    int add(int op, int a = -1, int b = -1, int c = -1, double num = 0);

    int comparison();
    int sum();
    int product();
    int unary();
    int power();
    int primary();
    void skipSpace();
    bool accept(const char *token);
    int fail(const QString &message);

    QVector<Node> m_nodes;
    int      m_root  = -1;
    unsigned m_used  = 0;
    QString  m_error;
    QString  m_text;          // only while parsing
    int      m_pos   = 0;
    int      m_depth = 0;
};
