/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QMutex>
#include <QString>
#include <QTranslator>

// Translation for code that runs in worker threads.
//
// A QTranslator answers only one thread at a time: whoever asks while it is busy
// gets nothing, and so the untranslated text. A worker using the one of the
// application therefore gets English texts now and then and, worse, causes them
// in the windows opened meanwhile. Workers have their own, and wait for it.
namespace threadtr {

inline QMutex mutex;

inline QTranslator &own()
{
    static QTranslator translator;
    return translator;
}

// The .qm file to use; empty: none.
inline void use(const QString &file)
{
    QMutexLocker locker(&mutex);
    if (file.isEmpty() || !own().load(file)) (void)own().load(QString());
}

inline QString translate(const char *context, const char *text, const char *comment, int n)
{
    QString s;
    {
        QMutexLocker locker(&mutex);
        s = own().translate(context, text, comment, n);
    }
    if (s.isNull()) s = QString::fromUtf8(text);
    if (n >= 0) s.replace(QLatin1String("%n"), QString::number(n));
    return s;
}

} // namespace threadtr

// Instead of Q_DECLARE_TR_FUNCTIONS in such classes.
#define THREAD_TR_FUNCTIONS(Context)                                                       \
public:                                                                                    \
    static QString tr(const char *text, const char *comment = nullptr, int n = -1)         \
    { return threadtr::translate(#Context, text, comment, n); }                            \
private:
