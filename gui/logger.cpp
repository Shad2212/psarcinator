/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "logger.h"
#include <QDateTime>
#include <QDir>
#include <QMutexLocker>
#include <cstdio>

Logger &Logger::instance() { static Logger l; return l; }

/* Tries to create a brand-new log file in dir/logs; NewOnly makes an existing name fail, so we pick the next suffix. */
static bool openIn(const QString &dir, QFile &f, QString &logDir, QString &path) {
    const QString d = QDir(dir).filePath("logs");
    if (!QDir().mkpath(d)) return false;
    const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    for (int n = 1; n < 1000; n++) {
        const QString name = n == 1 ? QString("psarcinator-gui-%1.log").arg(stamp) : QString("psarcinator-gui-%1-%2.log").arg(stamp).arg(n);
        f.setFileName(QDir(d).filePath(name));
        if (f.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Text)) { logDir = d; path = f.fileName(); return true; }
        if (f.exists()) continue;           /* taken: try the next suffix */
        return false;                       /* some other failure (permissions, ...) */
    }
    return false;
}

void Logger::start(bool enabled, bool verbose, const QString &exeDir, const QString &configDir) {
    QMutexLocker l(&mu_);
    if (file_.isOpen()) file_.close();
    dir_.clear(); path_.clear();
    enabled_ = enabled; verbose_ = verbose; failed_ = false;
    if (!enabled) return;
    if (!openIn(exeDir, file_, dir_, path_) && !openIn(configDir, file_, dir_, path_)) { failed_ = true; return; }
}

QString Logger::logDir() const { QMutexLocker l(&mu_); return dir_; }
QString Logger::filePath() const { QMutexLocker l(&mu_); return path_; }
bool Logger::fileFailed() const { QMutexLocker l(&mu_); return failed_; }
bool Logger::verbose() const { QMutexLocker l(&mu_); return verbose_; }

void Logger::write(const char *level, const QString &msg, bool echo) {
    QMutexLocker l(&mu_);
    const QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz") + " " + level + " " + msg + "\n";
    if (file_.isOpen()) { file_.write(line.toUtf8()); file_.flush(); }
    if (echo && verbose_) { std::fputs(line.toUtf8().constData(), stderr); }
}

void Logger::info(const QString &m) { write("INFO ", m, true); }
void Logger::warn(const QString &m) { write("WARN ", m, true); }
void Logger::error(const QString &m) { write("ERROR", m, true); }
void Logger::trace(const QString &m) { if (verbose()) write("TRACE", m, true); }

void Logger::library(const char *msg) {
    const QString m = QString::fromUtf8(msg);
    if (m.startsWith("warning")) warn("lib: " + m); else trace("lib: " + m);
}
