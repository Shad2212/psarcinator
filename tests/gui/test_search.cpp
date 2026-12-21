/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QtTest>
#include <QAction>
#include <QLineEdit>
#include <QToolButton>
#include <QTreeView>
#include "archivemodel.h"
#include "mainwindow.h"
#include "searchproxy.h"

#ifndef PSARC_TEST_DIR
#error PSARC_TEST_DIR
#endif

class TestSearch : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
    psarc_t *p = nullptr;
    QString work;
    static QStringList visibleFiles(const QAbstractItemModel &m, const QModelIndex &par = {}) {
        QStringList out;
        for (int r = 0; r < m.rowCount(par); r++) {
            QModelIndex i = m.index(r, 0, par);
            if (m.hasChildren(i)) out += visibleFiles(m, i); else out << i.data(ArchiveModel::PathRole).toString();
        }
        return out;
    }
    static QStringList visibleDirs(const QAbstractItemModel &m, const QModelIndex &par = {}) {
        QStringList out;
        for (int r = 0; r < m.rowCount(par); r++) {
            QModelIndex i = m.index(r, 0, par);
            if (m.hasChildren(i)) { out << i.data(ArchiveModel::PathRole).toString(); out += visibleDirs(m, i); }
        }
        return out;
    }
private slots:
    void initTestCase() { QVERIFY(tmp.isValid()); }
    void init() {
        qputenv("PSARC_CONFIG", (tmp.path() + "/cfg/config.ini").toUtf8()); QFile::remove(tmp.path() + "/cfg/config.ini");
        work = tmp.path() + "/work.psarc"; QFile::remove(work);
        QVERIFY(QFile::copy(QString(PSARC_TEST_DIR) + "/fixtures/basic_zlib_f3.psarc", work));
        QCOMPARE(psarc_open(work.toUtf8().constData(), &p), PSARC_OK);
    }
    void cleanup() { psarc_close(p); p = nullptr; }

    void testDeepMatchShowsAncestorsOnly() {
        QTemporaryDir src; QVERIFY(src.isValid());
        QFile f(src.path() + "/x.txt"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); f.close();
        psarc_t *q = nullptr; psarc_create_options o; psarc_create_defaults(&o); QCOMPARE(psarc_new(&o, &q), PSARC_OK);
        QCOMPARE(psarc_add_file(q, "/a/b/c/needle.txt", (src.path() + "/x.txt").toUtf8().constData()), PSARC_OK);
        QCOMPARE(psarc_add_file(q, "/a/other.txt", (src.path() + "/x.txt").toUtf8().constData()), PSARC_OK);
        QCOMPARE(psarc_add_file(q, "/z.txt", (src.path() + "/x.txt").toUtf8().constData()), PSARC_OK);
        ArchiveModel m; m.load(q); SearchProxy px; px.setSourceModel(&m);
        px.setPattern("needle", false);
        QCOMPARE(visibleFiles(px), QStringList{"/a/b/c/needle.txt"});
        QCOMPARE(visibleDirs(px), (QStringList{"/a", "/a/b", "/a/b/c"}));
        QCOMPARE(px.matchCount(), 1);
        m.load(nullptr); px.setSourceModel(nullptr); psarc_close(q);
    }
    void testCaseInsensitiveAndEmpty() {
        ArchiveModel m; m.load(p); SearchProxy px; px.setSourceModel(&m);
        px.setPattern("BIG.BIN", false); QCOMPARE(visibleFiles(px), QStringList{"/dir/big.bin"});
        px.setPattern("", false); QCOMPARE(visibleFiles(px).size(), 6); QCOMPARE(px.matchCount(), 6);
    }
    void testRegexVersusLiteral() {
        ArchiveModel m; m.load(p); SearchProxy px; px.setSourceModel(&m);
        px.setPattern("\\.bin$", true);
        QVERIFY(px.patternValid()); QCOMPARE(px.matchCount(), 4);              // big, rand, dup (in dir) and exact.bin
        px.setPattern("\\.bin$", false); QCOMPARE(px.matchCount(), 0);        // plain mode: literal characters
        QVERIFY(visibleFiles(px).isEmpty());
        px.setPattern("A.TXT", true); QCOMPARE(visibleFiles(px), QStringList{"/a.txt"});   // case-insensitive regex
    }
    void testInvalidRegexShowsEverything() {
        ArchiveModel m; m.load(p); SearchProxy px; px.setSourceModel(&m);
        px.setPattern("(", true);
        QVERIFY(!px.patternValid()); QVERIFY(!px.active()); QCOMPARE(visibleFiles(px).size(), 6);
        px.setPattern("big", true); QVERIFY(px.patternValid()); QVERIFY(px.active());
    }
    void testWindowSearchAndExtractMapsToSource() {
        MainWindow w; QVERIFY(w.openArchive(work)); w.show();
        w.searchEdit()->setText("rand");
        QModelIndex dir = w.view()->model()->index(0, 0);
        QCOMPARE(w.view()->model()->rowCount(), 1);                              // only "dir" survives
        QVERIFY(w.view()->isExpanded(dir));                                      // matches are expanded
        QModelIndex hit = w.view()->model()->index(0, 0, dir);
        QCOMPARE(hit.data(ArchiveModel::PathRole).toString(), QString("/dir/rand.bin"));
        w.view()->selectionModel()->select(hit, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        QString out = tmp.path() + "/out"; QDir().mkpath(out);
        w.hooks().openDirectory = [&](const QString &) { return out; };
        QMetaObject::invokeMethod(&w, "extractSelected");
        QVERIFY(QFileInfo(out + "/dir/rand.bin").exists());
        QVERIFY(!QFileInfo(out + "/dir/big.bin").exists());                      // not the neighbouring entry
    }
    void testRegexToggleAndInvalidFlag() {
        MainWindow w; QVERIFY(w.openArchive(work));
        w.regexToggle()->setChecked(true); w.searchEdit()->setText("(");
        QVERIFY(w.searchEdit()->styleSheet().contains("red"));
        QCOMPARE(w.view()->model()->rowCount(), 4);                              // everything still shown (dir + 3 files)
        w.searchEdit()->setText("\\.txt$"); QVERIFY(!w.searchEdit()->styleSheet().contains("red"));
    }
    void testClearingRestoresExpandDepth() {
        psarc_settings s; psarc_settings_load(&s); s.expand_levels = -1; psarc_settings_save(&s);     // collapse all
        MainWindow w; QVERIFY(w.openArchive(work));
        QModelIndex dir = w.view()->model()->index(0, 0); QVERIFY(!w.view()->isExpanded(dir));
        w.searchEdit()->setText("big"); QVERIFY(w.view()->isExpanded(w.view()->model()->index(0, 0)));
        w.searchEdit()->clear(); QVERIFY(!w.view()->isExpanded(w.view()->model()->index(0, 0)));
    }
};
QTEST_MAIN(TestSearch)
#include "test_search.moc"
