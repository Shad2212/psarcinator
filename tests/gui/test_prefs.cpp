/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QtTest>
#include "prefsdialog.h"
#include "logger.h"
#include "guiutil.h"
#include <QComboBox>
#include <QCheckBox>

class TestPrefs : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    QString cfg;
private slots:
    void init() {
        cfg = dir.path() + "/cfg/config.ini";
        qputenv("PSARC_CONFIG", cfg.toUtf8());
        QFile::remove(cfg);
    }
    void testLogLabelDistinguishesOffFromFailed() {
        QString blocker = QDir::tempPath() + "/psarc-blocker-" + QString::number(QCoreApplication::applicationPid());
        { QFile f(blocker); f.open(QIODevice::WriteOnly); f.write("x"); }
        Logger::instance().start(false, false, blocker + "/a", blocker + "/b");
        { PrefsDialog d; QVERIFY(d.logFolderText().contains("off")); }
        Logger::instance().start(true, false, blocker + "/a", blocker + "/b");                 /* enabled, nowhere to write */
        { PrefsDialog d; QVERIFY2(d.logFolderText().contains("failed"), qPrintable(d.logFolderText())); }
        QFile::remove(blocker);
    }
    void testPrefsRoundtrip() {
        PrefsDialog d; d.setExtractDir("/tmp/ex"); d.setBuildDir("/tmp/bd"); d.accept();
        QFile f(cfg); QVERIFY(f.open(QIODevice::ReadOnly));
        QString text = f.readAll();
        QVERIFY(text.contains("extract_dir=/tmp/ex")); QVERIFY(text.contains("build_dir=/tmp/bd"));
        psarc_settings s; QCOMPARE(psarc_settings_load(&s), PSARC_OK);      /* what the CLI would see */
        QCOMPARE(QString(s.extract_dir), QString("/tmp/ex")); QCOMPARE(QString(s.build_dir), QString("/tmp/bd"));
        PrefsDialog again; QCOMPARE(again.extractDir(), QString("/tmp/ex")); QCOMPARE(again.buildDir(), QString("/tmp/bd"));
    }
    void testPrefsCancelKeepsOld() {
        { PrefsDialog d; d.setExtractDir("/old"); d.accept(); }
        PrefsDialog d; d.setExtractDir("/new"); d.setBuildDir("/newb"); d.reject();
        psarc_settings s; psarc_settings_load(&s);
        QCOMPARE(QString(s.extract_dir), QString("/old")); QCOMPARE(QString(s.build_dir), QString(""));
    }
    void testExtractDefaultDirUsed() {
        { PrefsDialog d; d.setExtractDir("/tmp/ex"); d.accept(); }
        QCOMPARE(defaultExtractDir("/some/where/my.archive.psarc"), QString("/tmp/ex/my.archive"));
        { PrefsDialog d; d.setExtractDir(""); d.accept(); }
        QVERIFY(defaultExtractDir("/some/where/x.psarc").endsWith("/x"));
    }
    void testDefaultsShownOnEmptyConfig() {
        PrefsDialog d;
        QCOMPARE(d.saveMode(), int(PSARC_SAVE_IN_PLACE)); QVERIFY(d.logEnabled());
        QCOMPARE(d.expandLevels(), 2); QCOMPARE(d.sizeUnits(), int(PSARC_UNITS_SI_BINARY));
    }
    void testAllFieldsRoundtrip() {
        { PrefsDialog d; d.setSaveMode(PSARC_SAVE_BUILD_DIR); d.setLogEnabled(false); d.setExpandLevels(-1); d.setSizeUnits(PSARC_UNITS_DECIMAL); d.accept(); }
        psarc_settings s; QCOMPARE(psarc_settings_load(&s), PSARC_OK);                      /* what the CLI sees */
        QCOMPARE(int(s.save_mode), int(PSARC_SAVE_BUILD_DIR)); QCOMPARE(s.log_enabled, 0);
        QCOMPARE(s.expand_levels, -1); QCOMPARE(int(s.size_units), int(PSARC_UNITS_DECIMAL));
        PrefsDialog again;
        QCOMPARE(again.saveMode(), int(PSARC_SAVE_BUILD_DIR)); QVERIFY(!again.logEnabled());
        QCOMPARE(again.expandLevels(), -1); QCOMPARE(again.sizeUnits(), int(PSARC_UNITS_DECIMAL));
    }
    void testExpandRangeEnforced() {
        PrefsDialog d;
        d.setExpandLevels(11); QCOMPARE(d.expandLevels(), 10);
        d.setExpandLevels(-2); QCOMPARE(d.expandLevels(), -1);
    }
    void testSizeUnitOrder() {
        PrefsDialog d;
        QComboBox *c = d.sizeUnitsCombo(); QCOMPARE(c->count(), 4);
        QCOMPARE(c->itemData(0).toInt(), int(PSARC_UNITS_BYTES)); QCOMPARE(c->itemData(1).toInt(), int(PSARC_UNITS_IEC));
        QCOMPARE(c->itemData(2).toInt(), int(PSARC_UNITS_SI_BINARY)); QCOMPARE(c->itemData(3).toInt(), int(PSARC_UNITS_DECIMAL));
        QVERIFY(c->itemText(1).contains("KiB"));
    }
    void testOtherKeysSurviveSave() {                       /* the dialog edits all keys, but a later write must not lose old-file keys */
        { PrefsDialog d; d.setExtractDir("/keep"); d.accept(); }
        { PrefsDialog d; d.setSizeUnits(PSARC_UNITS_IEC); d.accept(); }
        psarc_settings s; psarc_settings_load(&s);
        QCOMPARE(QString(s.extract_dir), QString("/keep")); QCOMPARE(int(s.size_units), int(PSARC_UNITS_IEC));
    }
};
QTEST_MAIN(TestPrefs)
#include "test_prefs.moc"
