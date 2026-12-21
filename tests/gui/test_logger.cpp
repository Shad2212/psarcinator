/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QtTest>
#include "logger.h"

class TestLogger : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
    static QByteArray slurp(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
    QString unwritable() {                       /* a path below a regular file can never become a directory (works as root too) */
        QString f = tmp.path() + "/blocker"; QFile q(f); q.open(QIODevice::WriteOnly); q.write("x"); q.close(); return f + "/sub";
    }
private slots:
    void testFileNamePattern() {
        QString exe = tmp.path() + "/exe1", cfg = tmp.path() + "/cfg1";
        Logger::instance().start(true, false, exe, cfg);
        QDir logs(exe + "/logs"); QVERIFY(logs.exists());
        QStringList files = logs.entryList(QDir::Files);
        QCOMPARE(files.size(), 1);
        QVERIFY2(QRegularExpression("^psarcinator-gui-\\d{8}-\\d{6}\\.log$").match(files[0]).hasMatch(), qPrintable(files[0]));
        QCOMPARE(Logger::instance().logDir(), logs.path()); QVERIFY(!Logger::instance().fileFailed());
    }
    void testTwoStartsSameSecondDoNotOverwrite() {
        QString exe = tmp.path() + "/exe2";
        Logger::instance().start(true, false, exe, tmp.path() + "/c");
        Logger::instance().info("first");
        QString first = Logger::instance().filePath();
        Logger::instance().start(true, false, exe, tmp.path() + "/c");
        Logger::instance().info("second");
        QString second = Logger::instance().filePath();
        QVERIFY(first != second);
        QVERIFY(slurp(first).contains("first")); QVERIFY(!slurp(first).contains("second"));
        QVERIFY(slurp(second).contains("second"));
        QCOMPARE(QDir(exe + "/logs").entryList(QDir::Files).size(), 2);
    }
    void testLibraryWarningsAreAlwaysLogged() {
        Logger::instance().start(true, false, tmp.path() + "/exe9", tmp.path() + "/c9");      /* not verbose */
        Logger::instance().library("warning: no hash rule matched");
        Logger::instance().library("detail: read block 4");
        QByteArray log = slurp(Logger::instance().filePath());
        QVERIFY(log.contains("no hash rule matched")); QVERIFY(log.contains("WARN"));
        QVERIFY(!log.contains("read block 4"));                                          /* plain diagnostics stay -v only */
    }
    void testDisabledWritesNothing() {
        QString exe = tmp.path() + "/exe3";
        Logger::instance().start(false, false, exe, tmp.path() + "/c3");
        Logger::instance().info("x"); Logger::instance().error("y");
        QVERIFY(!QDir(exe + "/logs").exists()); QVERIFY(!QDir(tmp.path() + "/c3/logs").exists());
        QVERIFY(Logger::instance().filePath().isEmpty()); QVERIFY(!Logger::instance().fileFailed());
    }
    void testFallbackToConfigDir() {
        QString cfg = tmp.path() + "/cfg4";
        Logger::instance().start(true, false, unwritable(), cfg);
        QCOMPARE(Logger::instance().logDir(), cfg + "/logs");
        QVERIFY(!Logger::instance().fileFailed());
        Logger::instance().info("hello");
        QVERIFY(slurp(Logger::instance().filePath()).contains("hello"));
    }
    void testBothUnwritable() {
        Logger::instance().start(true, false, unwritable(), unwritable());
        QVERIFY(Logger::instance().fileFailed()); QVERIFY(Logger::instance().logDir().isEmpty());
        Logger::instance().info("a"); Logger::instance().warn("b"); Logger::instance().error("c"); Logger::instance().trace("d");   /* must not crash */
    }
    void testTraceOnlyWhenVerbose() {
        Logger::instance().start(true, false, tmp.path() + "/exe6", tmp.path() + "/c6");
        Logger::instance().trace("quiet-trace"); Logger::instance().info("an-info"); Logger::instance().warn("a-warn"); Logger::instance().error("an-error");
        QByteArray t = slurp(Logger::instance().filePath());
        QVERIFY(!t.contains("quiet-trace")); QVERIFY(t.contains("INFO  an-info")); QVERIFY(t.contains("WARN  a-warn")); QVERIFY(t.contains("ERROR an-error"));
        Logger::instance().start(true, true, tmp.path() + "/exe7", tmp.path() + "/c7");
        Logger::instance().trace("loud-trace");
        QVERIFY(slurp(Logger::instance().filePath()).contains("TRACE loud-trace"));
        QVERIFY(Logger::instance().verbose());
    }
};
QTEST_MAIN(TestLogger)
#include "test_logger.moc"
