/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QApplication>
#include <QStatusBar>
#include <QDir>
#include <QFileInfo>
#include "logger.h"
#include "mainwindow.h"
extern "C" {
#include "psarc/psarc.h"
}

/* Qt's own warnings and errors go to the log too, then on to the default handler (terminal). */
static QtMessageHandler previousHandler;
static void qtMessageToLog(QtMsgType type, const QMessageLogContext &ctx, const QString &msg) {
    Logger &l = Logger::instance();
    if (type == QtWarningMsg) l.warn("Qt: " + msg);
    else if (type == QtCriticalMsg || type == QtFatalMsg) l.error("Qt: " + msg);
    if (previousHandler) previousHandler(type, ctx, msg);
}

/* Library warnings are always logged; other library diagnostics are trace lines (only written with -v). */
static void libraryToLog(const char *msg, void *) { Logger::instance().library(msg); }

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("PSARCinator");
    bool verbose = false;
    QString archive;
    for (const QString &a : QApplication::arguments().mid(1)) {
        if (a == "-v" || a == "--verbose") verbose = true;
        else if (archive.isEmpty()) archive = a;
    }
    psarc_settings s; psarc_settings_load(&s);
    char cfgPath[2048] = "";
    psarc_settings_path(cfgPath, sizeof cfgPath);
    Logger::instance().start(s.log_enabled != 0, verbose, QApplication::applicationDirPath(), QFileInfo(QString::fromUtf8(cfgPath)).absolutePath());
    previousHandler = qInstallMessageHandler(qtMessageToLog);
    psarc_set_log(libraryToLog, nullptr);
    Logger::instance().info(QString("PSARCinator %1 started").arg(PSARCINATOR_VERSION));
    MainWindow w;
    if (Logger::instance().fileFailed())          /* say so once, in the window: there is no log to hold the message */
        w.statusBar()->showMessage(QObject::tr("Logging is on but no log folder is writable; this session is not logged."), 20000);
    if (!archive.isEmpty()) w.openArchive(archive);
    w.show();
    return app.exec();
}
