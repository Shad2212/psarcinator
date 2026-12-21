/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QFile>
#include <QMutex>
#include <QString>

/* Process-wide GUI log. Calls before start() or with logging disabled do nothing (apart from the -v terminal echo).
   Safe to call from the worker thread. */
class Logger {
public:
    static Logger &instance();
    /* Creates <exeDir>/logs/psarcinator-gui-YYYYMMDD-HHMMSS.log (a "-2", "-3"... suffix if that name is taken, so a
       file is never overwritten). If <exeDir>/logs is not writable, <configDir>/logs is used instead. */
    void start(bool enabled, bool verbose, const QString &exeDir, const QString &configDir);
    QString logDir() const;          /* folder holding the active log; empty when no file is open */
    QString filePath() const;
    bool fileFailed() const;         /* logging was enabled but no folder could be written */
    bool verbose() const;
    void info(const QString &);
    void warn(const QString &);
    void error(const QString &);
    void library(const char *msg);   /* a libpsarc message: "warning..." is always logged, anything else is trace */
    void trace(const QString &);     /* only when verbose: per-file reads/writes */
private:
    Logger() = default;
    void write(const char *level, const QString &msg, bool echo);
    mutable QMutex mu_;
    QFile file_;
    QString dir_, path_;
    bool enabled_ = false, verbose_ = false, failed_ = false;
};
