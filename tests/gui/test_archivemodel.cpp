/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QtTest>
#include "archivemodel.h"
#include "worker.h"
#include "progressdialog.h"

#ifndef PSARC_TEST_DIR
#error PSARC_TEST_DIR
#endif

class TestArchiveModel : public QObject {
    Q_OBJECT
    psarc_t *p = nullptr;
    QString fixture() const { return QString(PSARC_TEST_DIR) + "/fixtures/basic_zlib_f3.psarc"; }
    static QStringList childNames(const ArchiveModel &m, const QModelIndex &parent) {
        QStringList l; for (int r = 0; r < m.rowCount(parent); r++) l << m.index(r, 0, parent).data().toString(); return l;
    }
private slots:
    void init() { QCOMPARE(psarc_open(fixture().toUtf8().constData(), &p), PSARC_OK); }
    void cleanup() { psarc_close(p); p = nullptr; }

    void testTreeStructure() {
        ArchiveModel m; m.load(p);
        QStringList root = childNames(m, QModelIndex());
        QStringList want{"dir", "a.txt", "empty.txt", "exact.bin"};
        QCOMPARE(QSet<QString>(root.begin(), root.end()), QSet<QString>(want.begin(), want.end()));
        QModelIndex dir; for (int r = 0; r < m.rowCount(); r++) if (m.index(r, 0).data().toString() == "dir") dir = m.index(r, 0);
        QVERIFY(dir.isValid());
        QStringList kids = childNames(m, dir);
        QCOMPARE(QSet<QString>(kids.begin(), kids.end()), QSet<QString>({"big.bin", "rand.bin", "dup.bin"}));
        QCOMPARE(m.columnCount(), 3);
    }
    void testSizesAndStore() {
        ArchiveModel m; m.setSizeUnits(PSARC_UNITS_BYTES); m.load(p);
        QModelIndex dir = m.index(0, 0); QCOMPARE(dir.data().toString(), QString("dir"));
        for (int r = 0; r < m.rowCount(dir); r++)
            if (m.index(r, 0, dir).data().toString() == "big.bin") {
                QCOMPARE(m.index(r, 1, dir).data().toString(), QString("150000 B"));
                QCOMPARE(m.index(r, 2, dir).data().toString(), QString("compressed"));
                return;
            }
        QFAIL("big.bin not found");
    }
    void testSizeColumnFollowsUnitSetting() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = m.index(0, 0);
        auto sizeOf = [&](const char *name) {
            for (int r = 0; r < m.rowCount(dir); r++) if (m.index(r, 0, dir).data().toString() == name) return m.index(r, 1, dir);
            return QModelIndex(); };
        QCOMPARE(sizeOf("big.bin").data().toString(), QString("146.5 KB"));                 /* default: binary with SI symbols */
        m.setSizeUnits(PSARC_UNITS_IEC); QCOMPARE(sizeOf("big.bin").data().toString(), QString("146.5 KiB"));
        m.setSizeUnits(PSARC_UNITS_DECIMAL); QCOMPARE(sizeOf("big.bin").data().toString(), QString("150.0 KB"));
        m.setSizeUnits(PSARC_UNITS_BYTES); QCOMPARE(sizeOf("big.bin").data().toString(), QString("150000 B"));
    }
    void testPathsForDirectory() {
        ArchiveModel m; m.load(p);
        QStringList got = m.pathsFor({m.index(0, 0)});
        QCOMPARE(got.size(), 3);
        QSet<QString> want{"/dir/big.bin", "/dir/rand.bin", "/dir/dup.bin"};
        QCOMPARE(QSet<QString>(got.begin(), got.end()), want);
        /* selecting a directory and a file inside it does not list the file twice */
        QModelIndex d = m.index(0, 0);
        QCOMPARE(m.pathsFor({d, m.index(0, 0, d), m.index(0, 1, d)}).size(), 3);
    }
    void testWorkerExtractCancel() {
        QTemporaryDir out; QVERIFY(out.isValid());
        Worker w([&](psarc_progress_fn cb, void *ud) { return psarc_extract_all(p, out.path().toUtf8().constData(), cb, ud); });
        QThread t; w.moveToThread(&t);
        connect(&t, &QThread::started, &w, &Worker::run);
        int err = -1; QEventLoop loop;
        /* cancel from inside the worker thread as soon as real progress is reported */
        connect(&w, &Worker::progress, &w, [&](quint64 done, quint64, QString) { if (done > 0) w.cancel(); }, Qt::DirectConnection);
        connect(&w, &Worker::finished, &loop, [&](int e, QString) { err = e; loop.quit(); }, Qt::QueuedConnection);
        t.start(); loop.exec(); t.quit(); t.wait();
        QCOMPARE(err, int(PSARC_E_CANCELLED));
    }
    void testWorkerSuccess() {
        QTemporaryDir out;
        Worker w([&](psarc_progress_fn cb, void *ud) { return psarc_extract_all(p, out.path().toUtf8().constData(), cb, ud); });
        QThread t; w.moveToThread(&t); connect(&t, &QThread::started, &w, &Worker::run);
        int err = -1; QEventLoop loop; quint64 last = 0, total = 0;
        connect(&w, &Worker::progress, &w, [&](quint64 d, quint64 tot, QString) { last = d; total = tot; }, Qt::DirectConnection);
        connect(&w, &Worker::finished, &loop, [&](int e, QString) { err = e; loop.quit(); }, Qt::QueuedConnection);
        t.start(); loop.exec(); t.quit(); t.wait();
        QCOMPARE(err, int(PSARC_OK)); QVERIFY(total > 0); QCOMPARE(last, total);   /* the end is always reported */
        QVERIFY(QFileInfo(out.path() + "/dir/big.bin").size() == 150000);
    }
    void testProgressDialogScaling() {
        ProgressDialog d("t");
        d.setProgress(0, 200, "a.bin"); QCOMPARE(d.value(), 0);
        d.setProgress(100, 200, "b.bin"); QCOMPARE(d.value(), 50); QCOMPARE(d.currentText(), QString("b.bin")); QCOMPARE(d.percentText(), QString("50%"));
        d.setProgress(200, 200, "c.bin"); QCOMPARE(d.value(), 100);
        d.setProgress(0, 0, ""); QCOMPARE(d.value(), 0);          /* total 0 does not divide by zero */
        d.setProgress(5, 0, ""); QCOMPARE(d.value(), 100);
        d.setProgress(10, 1000, "x"); QCOMPARE(d.value(), 1);
    }
    void testProgressDialogRunReturnsError() {
        QString msg;
        int e = ProgressDialog::run(nullptr, "t", [&](psarc_progress_fn cb, void *ud) {
            cb(0, 10, "x", ud); return PSARC_E_NOTFOUND; }, &msg);
        QCOMPARE(e, int(PSARC_E_NOTFOUND)); QVERIFY(!msg.isEmpty());
    }
};
QTEST_MAIN(TestArchiveModel)
#include "test_archivemodel.moc"
