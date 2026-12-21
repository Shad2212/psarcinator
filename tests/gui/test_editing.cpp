/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QtTest>
#include "archivemodel.h"
#include "createdialog.h"
#include "mainwindow.h"
#include "guiutil.h"
#include "prefsdialog.h"
#include <QAction>
#include <QApplication>
#include <QMessageBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QTreeView>

#ifndef PSARC_TEST_DIR
#error PSARC_TEST_DIR
#endif

extern "C" int psarc__test_fail_reopen;      /* library test hook: make the reopen after a save fail */

struct StubPrompter : Prompter {
    bool replace = false, large = false; int asked = 0;
    bool confirmReplace(const QString &) override { asked++; return replace; }
    bool confirmLargeDragOut(quint64) override { return large; }
};

class TestEditing : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
    QString work;                // a writable copy of the fixture
    psarc_t *p = nullptr;
    StubPrompter prompt;
    QString fx(const char *n) const { return QString(PSARC_TEST_DIR) + "/fixtures/" + n; }
    static QModelIndex child(const ArchiveModel &m, const QModelIndex &par, const QString &name) {
        for (int r = 0; r < m.rowCount(par); r++) if (m.index(r, 0, par).data().toString() == name) return m.index(r, 0, par);
        return {};
    }
    QString writeFile(const QString &name, const QByteArray &data) {
        QString f = tmp.path() + "/" + name; QDir().mkpath(QFileInfo(f).absolutePath());
        QFile o(f); o.open(QIODevice::WriteOnly); o.write(data); return f;
    }
    QMimeData *urls(const QStringList &paths) {
        auto *m = new QMimeData; QList<QUrl> u; for (auto &s : paths) u << QUrl::fromLocalFile(s); m->setUrls(u); return m;
    }
private slots:
    void initTestCase() { QVERIFY(tmp.isValid()); }
    void init() {
        work = tmp.path() + "/work.psarc"; QFile::remove(work);
        QVERIFY(QFile::copy(fx("basic_zlib_f3.psarc"), work));
        QCOMPARE(psarc_open(work.toUtf8().constData(), &p), PSARC_OK);
        qputenv("PSARC_CONFIG", (tmp.path() + "/cfg/config.ini").toUtf8()); QFile::remove(tmp.path() + "/cfg/config.ini");
        prompt = StubPrompter();
    }
    void cleanup() { psarc_close(p); p = nullptr; }

    void testDropFilesAdds() {
        ArchiveModel m; m.setPrompter(&prompt); m.load(p);
        QString f1 = writeFile("drop/one.txt", "1"), f2 = writeFile("drop/two.txt", "22");
        QString folder = tmp.path() + "/dropdir"; writeFile("dropdir/sub/deep.txt", "deep"); writeFile("dropdir/top.txt", "top");
        QScopedPointer<QMimeData> md(urls({f1, f2, folder}));
        QVERIFY(m.dropMimeData(md.data(), Qt::CopyAction, -1, -1, child(m, QModelIndex(), "dir")));
        QVERIFY(psarc_is_modified(p)); QVERIFY(m.isModified());
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QVERIFY(child(m, dir, "one.txt").isValid()); QVERIFY(child(m, dir, "two.txt").isValid());
        QModelIndex dd = child(m, dir, "dropdir"); QVERIFY(dd.isValid());
        QVERIFY(child(m, child(m, dd, "sub"), "deep.txt").isValid()); QVERIFY(child(m, dd, "top.txt").isValid());
        QCOMPARE(prompt.asked, 0);
    }
    void testDropOnEmptyAreaGoesToRoot() {
        ArchiveModel m; m.load(p);
        QScopedPointer<QMimeData> md(urls({writeFile("r.txt", "r")}));
        QVERIFY(m.dropMimeData(md.data(), Qt::CopyAction, -1, -1, QModelIndex()));
        QVERIFY(child(m, QModelIndex(), "r.txt").isValid());
    }
    void testDropExistingReplaces() {
        QString big = writeFile("drop2/big.bin", "tiny");
        { /* answer yes */
            ArchiveModel m; m.setPrompter(&prompt); m.load(p); prompt.replace = true;
            QScopedPointer<QMimeData> md(urls({big}));
            QVERIFY(m.dropMimeData(md.data(), Qt::CopyAction, -1, -1, child(m, QModelIndex(), "dir")));
            QCOMPARE(prompt.asked, 1);
            QModelIndex dir = child(m, QModelIndex(), "dir"), b = child(m, dir, "big.bin");
            QCOMPARE(m.index(b.row(), 1, dir).data().toString(), QString("4 B"));
        }
        psarc_close(p); QCOMPARE(psarc_open(work.toUtf8().constData(), &p), PSARC_OK);
        { /* answer no */
            ArchiveModel m; m.setSizeUnits(PSARC_UNITS_BYTES); m.setPrompter(&prompt); m.load(p); prompt.replace = false; prompt.asked = 0;
            QScopedPointer<QMimeData> md(urls({big}));
            m.dropMimeData(md.data(), Qt::CopyAction, -1, -1, child(m, QModelIndex(), "dir"));
            QCOMPARE(prompt.asked, 1);
            QModelIndex dir = child(m, QModelIndex(), "dir"), b = child(m, dir, "big.bin");
            QCOMPARE(m.index(b.row(), 1, dir).data().toString(), QString("150000 B"));
            QVERIFY(!m.isModified());
        }
    }
    void testRemoveSelection() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QCOMPARE(m.removeSelection({child(m, dir, "big.bin")}), 1);
        dir = child(m, QModelIndex(), "dir");
        QVERIFY(!child(m, dir, "big.bin").isValid()); QVERIFY(child(m, dir, "dup.bin").isValid());   /* the shared copy stays */
        QCOMPARE(m.removeSelection({dir}), 2);
        QVERIFY(!child(m, QModelIndex(), "dir").isValid());
        QVERIFY(m.isModified());
    }
    void testDragOutExtracts() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> md(m.mimeData({child(m, dir, "big.bin")}));
        QVERIFY(!md.isNull()); QCOMPARE(md->urls().size(), 1);          /* urls() is what triggers the extraction */
        QFile a(md->urls()[0].toLocalFile()), b(fx("basic_zlib_f3.expected") + "/dir/big.bin");
        QVERIFY(a.open(QIODevice::ReadOnly)); QVERIFY(b.open(QIODevice::ReadOnly));
        QCOMPARE(a.readAll(), b.readAll());
        /* a folder is dragged as one folder URL even if its files are selected too */
        QScopedPointer<QMimeData> md2(m.mimeData({dir, child(m, dir, "big.bin")}));
        QCOMPARE(md2->urls().size(), 1); QVERIFY(QFileInfo(md2->urls()[0].toLocalFile()).isDir());
    }
    void testDragOutFailureIsReported() {
        ArchiveModel m; m.load(p);
        QSignalSpy spy(&m, &ArchiveModel::editFailed);
        QVERIFY(QFile(work).resize(100));                 /* the archive's data vanishes under the open handle */
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> md(m.mimeData({child(m, dir, "rand.bin")}));
        QVERIFY(!md.isNull()); QCOMPARE(spy.count(), 0);                 /* nothing is read until a target asks */
        QVERIFY(md->urls().isEmpty());
        QCOMPARE(spy.count(), 1); QVERIFY(!spy[0][0].toString().isEmpty());
    }
    void testDropOfOwnDragOutIsIgnored() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> md(m.mimeData({child(m, dir, "big.bin")}));
        QVERIFY(!md.isNull()); QVERIFY(!md->urls().isEmpty());          /* extracted into our temp folder */
        QScopedPointer<QMimeData> ext(urls(md->urls().isEmpty() ? QStringList{} : QStringList{md->urls()[0].toLocalFile()}));
        QVERIFY(!m.canDropMimeData(ext.data(), Qt::CopyAction, -1, -1, dir));
        QVERIFY(!m.dropMimeData(ext.data(), Qt::CopyAction, -1, -1, dir));
        QVERIFY(!m.isModified());
        QVERIFY(!m.canDropMimeData(md.data(), Qt::CopyAction, -1, -1, dir));
        QVERIFY(!m.dropMimeData(md.data(), Qt::CopyAction, -1, -1, dir));
        QVERIFY(!m.isModified());                          /* no entry now points at the temporary drag folder */
    }
    void testWindowDoesNotCloseWhileTaskRuns() {
        MainWindow w; QVERIFY(w.openArchive(work)); w.show();
        QString msg;
        int e = w.runTask("t", [&](psarc_progress_fn cb, void *ud) {
            QMetaObject::invokeMethod(&w, "close", Qt::QueuedConnection);
            QThread::msleep(300); cb(0, 1, "x", ud); return PSARC_OK; }, &msg);
        QCOMPARE(e, int(PSARC_OK));
        QVERIFY(w.isVisible());                            /* closing would have freed the archive under the worker */
    }
    /* ---- Task 12: rename, move, lazy drag-out ---- */
    QMimeData *internalOf(ArchiveModel &m, const QModelIndexList &sel) { return m.mimeData(sel); }
    static bool hasPath(psarc_t *q, const char *path) { return psarc_find(q, path, nullptr, 0) > 0; }

    void testRenameViaSetData() {
        ArchiveModel m; m.load(p);
        QSignalSpy fail(&m, &ArchiveModel::editFailed);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QVERIFY(m.setData(child(m, dir, "big.bin"), "huge.bin"));
        dir = child(m, QModelIndex(), "dir");
        QVERIFY(child(m, dir, "huge.bin").isValid()); QVERIFY(!child(m, dir, "big.bin").isValid());
        QVERIFY(hasPath(p, "/dir/huge.bin")); QVERIFY(m.isModified());
        QVERIFY(m.setData(dir, "d2"));                                  /* a folder carries its children along */
        QVERIFY(!child(m, QModelIndex(), "dir").isValid());
        QModelIndex d2 = child(m, QModelIndex(), "d2");
        QVERIFY(child(m, d2, "huge.bin").isValid()); QVERIFY(child(m, d2, "dup.bin").isValid());
        QCOMPARE(fail.count(), 0);
        QCOMPARE(m.data(child(m, d2, "huge.bin"), Qt::EditRole).toString(), QString("huge.bin"));
        /* collision: refused by the library, the tree stays as it was */
        QVERIFY(!m.setData(child(m, d2, "dup.bin"), "huge.bin"));
        QCOMPARE(fail.count(), 1);
        QVERIFY(child(m, d2, "dup.bin").isValid()); QVERIFY(child(m, d2, "huge.bin").isValid());
    }
    void testRenameRejectsBadNames() {
        ArchiveModel m; m.load(p);
        QSignalSpy fail(&m, &ArchiveModel::editFailed);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        const QStringList bad{"", "a/b", "a\\b", ".", "..", "x\ny", "x\rz"};
        for (const QString &b : bad) QVERIFY2(!m.setData(child(m, dir, "big.bin"), b), qPrintable(b));
        QCOMPARE(fail.count(), int(bad.size()));
        QVERIFY(!m.isModified()); QVERIFY(child(m, dir, "big.bin").isValid());
    }
    void testMoveFilesIntoFolder() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> md(internalOf(m, {child(m, QModelIndex(), "a.txt"), child(m, QModelIndex(), "exact.bin")}));
        QVERIFY(md->hasFormat(ArchiveModel::kInternalMime));
        QVERIFY(m.canDropMimeData(md.data(), Qt::MoveAction, -1, -1, dir));
        QVERIFY(m.dropMimeData(md.data(), Qt::MoveAction, -1, -1, dir));
        dir = child(m, QModelIndex(), "dir");
        QVERIFY(child(m, dir, "a.txt").isValid()); QVERIFY(child(m, dir, "exact.bin").isValid());
        QVERIFY(!child(m, QModelIndex(), "a.txt").isValid());
        QString out = tmp.path() + "/moved.psarc";
        QCOMPARE(psarc_save(p, out.toUtf8().constData(), nullptr, nullptr), PSARC_OK);
        psarc_t *q = nullptr; QCOMPARE(psarc_open(out.toUtf8().constData(), &q), PSARC_OK);
        QVERIFY(hasPath(q, "/dir/a.txt")); QVERIFY(!hasPath(q, "/a.txt"));
        QString dest = tmp.path() + "/movedx";
        QCOMPARE(psarc_extract_all(q, dest.toUtf8().constData(), nullptr, nullptr), PSARC_OK);
        for (const char *n : {"a.txt", "exact.bin"}) {
            QFile a(dest + "/dir/" + n), b(fx("basic_zlib_f3.expected") + "/" + n);
            QVERIFY(a.open(QIODevice::ReadOnly)); QVERIFY(b.open(QIODevice::ReadOnly)); QCOMPARE(a.readAll(), b.readAll());
        }
        psarc_close(q);
    }
    void testMoveCollisionLeavesArchiveUnchanged() {
        ArchiveModel m; m.load(p);
        QSignalSpy fail(&m, &ArchiveModel::editFailed);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        /* a.txt would move fine, dir/dup.bin onto the root collides with nothing, but exact.bin -> dir twice is
           arranged so the second item collides: put a same-named file in dir first */
        QVERIFY(m.addPaths({writeFile("c/exact.bin", "other")}, "/dir"));
        dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> md(internalOf(m, {child(m, QModelIndex(), "a.txt"), child(m, QModelIndex(), "exact.bin")}));
        QVERIFY(!m.dropMimeData(md.data(), Qt::MoveAction, -1, -1, dir));
        QCOMPARE(fail.count(), 1);
        QVERIFY(hasPath(p, "/a.txt")); QVERIFY(hasPath(p, "/exact.bin")); QVERIFY(!hasPath(p, "/dir/a.txt"));   /* a.txt moved back */
    }
    void testMoveFolderIntoItselfRejected() {
        ArchiveModel m; m.load(p);
        writeFile("s/inner/x.txt", "x");
        QVERIFY(m.addPaths({tmp.path() + "/s"}, "/dir"));
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QModelIndex inner = child(m, child(m, dir, "s"), "inner");
        QVERIFY(inner.isValid());
        QScopedPointer<QMimeData> md(internalOf(m, {dir}));
        QVERIFY(!m.canDropMimeData(md.data(), Qt::MoveAction, -1, -1, dir));      /* onto itself */
        QVERIFY(!m.canDropMimeData(md.data(), Qt::MoveAction, -1, -1, inner));    /* onto a descendant */
        QVERIFY(!m.dropMimeData(md.data(), Qt::MoveAction, -1, -1, inner));
        QVERIFY(!m.moveEntries({"/dir"}, "/dir/s"));
        QVERIFY(hasPath(p, "/dir/big.bin"));
    }
    void testInternalDragExtractsNothing() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> md(m.mimeData({child(m, dir, "big.bin"), child(m, dir, "rand.bin")}));
        QVERIFY(!md.isNull());
        QVERIFY(m.dragDirPath().isEmpty());                              /* no temp folder yet */
        for (QWidget *w : QApplication::topLevelWidgets()) QVERIFY(!w->inherits("QProgressDialog") && !w->inherits("ProgressDialog"));
        QCOMPARE(QString::fromUtf8(md->data(ArchiveModel::kInternalMime)), QString("/dir/big.bin\n/dir/rand.bin"));
        QVERIFY(md->hasFormat("text/uri-list"));                         /* offered, but not produced yet */
        QVERIFY(m.dragDirPath().isEmpty());
        /* dragging over our own tree asks only the internal type: a no-op target is refused without extracting */
        QVERIFY(!m.canDropMimeData(md.data(), Qt::MoveAction, -1, -1, dir));
        QVERIFY(m.canDropMimeData(md.data(), Qt::MoveAction, -1, -1, QModelIndex()));    /* /dir/* -> root is a real move */
        QVERIFY(m.dragDirPath().isEmpty());
    }
    void testExternalRequestExtractsOnDemand() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> md(m.mimeData({child(m, dir, "rand.bin")}));
        QVERIFY(m.dragDirPath().isEmpty());
        QList<QUrl> u = md->urls();
        QVERIFY(!m.dragDirPath().isEmpty()); QCOMPARE(u.size(), 1);
        QFile a(u[0].toLocalFile()), b(fx("basic_zlib_f3.expected") + "/dir/rand.bin");
        QVERIFY(a.open(QIODevice::ReadOnly)); QVERIFY(b.open(QIODevice::ReadOnly)); QCOMPARE(a.readAll(), b.readAll());
        QCOMPARE(md->urls(), u);                                         /* asked twice, extracted once */
    }
    void testTempFolderSurvivesNextDragUntilCompleted() {
        ArchiveModel m; m.load(p);
        QModelIndex dir = child(m, QModelIndex(), "dir");
        QScopedPointer<QMimeData> m1(m.mimeData({child(m, dir, "big.bin")}));
        QString f1 = m1->urls()[0].toLocalFile(), d1 = m.dragDirPath();
        QVERIFY(QFileInfo(f1).exists());
        QScopedPointer<QMimeData> m2(m.mimeData({child(m, dir, "rand.bin")}));      /* a new drag starts: the old files stay */
        QVERIFY(QFileInfo(f1).exists()); QCOMPARE(m.dragDirPath(), d1);
        QVERIFY(!m2->urls().isEmpty());                                              /* the second drag completes */
        QVERIFY(m.dragDirPath() != d1); QVERIFY(!QFileInfo(f1).exists());
        QString d2 = m.dragDirPath();
        /* a drag that never completes (cancelled) leaves the previous folder alone */
        prompt.large = false;
        QScopedPointer<QMimeData> m3(m.mimeData({child(m, dir, "big.bin")}));
        QVERIFY(QFileInfo(d2).exists()); QCOMPARE(m.dragDirPath(), d2);
    }
    void testExternalDropStillAdds() {
        ArchiveModel m; m.setPrompter(&prompt); m.load(p);
        QString f = writeFile("ext/new.txt", "new");
        QScopedPointer<QMimeData> md(urls({f}));
        QVERIFY(m.canDropMimeData(md.data(), Qt::MoveAction, -1, -1, QModelIndex()));   /* Move proposed by a file manager */
        QVERIFY(m.dropMimeData(md.data(), Qt::MoveAction, -1, -1, QModelIndex()));
        QVERIFY(hasPath(p, "/new.txt"));
    }
    void testForeignInternalMimeRejected() {
        ArchiveModel a, b; a.load(p); b.load(p);
        QScopedPointer<QMimeData> md(a.mimeData({child(a, QModelIndex(), "a.txt")}));
        QVERIFY(!b.canDropMimeData(md.data(), Qt::MoveAction, -1, -1, child(b, QModelIndex(), "dir")));
        QVERIFY(!b.dropMimeData(md.data(), Qt::MoveAction, -1, -1, child(b, QModelIndex(), "dir")));
        QVERIFY(a.dragDirPath().isEmpty());                              /* and asking did not extract */
    }
    void testDragOutUrlsMatchWrittenFiles() {
        ArchiveModel m; m.load(p);
        QVERIFY(m.addPaths({writeFile("we\\ird.txt", "backslash name")}, "/"));      /* stored as /we/ird.txt */
        QString out = tmp.path() + "/bs.psarc";
        QCOMPARE(psarc_save(p, out.toUtf8().constData(), nullptr, nullptr), PSARC_OK);
        psarc_t *q = nullptr; QCOMPARE(psarc_open(out.toUtf8().constData(), &q), PSARC_OK);
        ArchiveModel m2; m2.load(q);
        QModelIndex we = child(m2, QModelIndex(), "we");
        QScopedPointer<QMimeData> md(m2.mimeData({child(m2, we, "ird.txt"), we}));
        QList<QUrl> u = md->urls();
        QCOMPARE(u.size(), 1);                                                        /* the folder covers its file */
        QVERIFY(QFileInfo(u[0].toLocalFile()).isDir());
        QFile f(u[0].toLocalFile() + "/ird.txt"); QVERIFY(f.open(QIODevice::ReadOnly)); QCOMPARE(f.readAll(), QByteArray("backslash name"));
        QScopedPointer<QMimeData> md2(m2.mimeData({child(m2, we, "ird.txt")}));
        QVERIFY(QFileInfo(md2->urls()[0].toLocalFile()).isFile());
        psarc_close(q);
    }
    void testWindowRenameKeepsExpansion() {
        MainWindow w; QVERIFY(w.openArchive(work)); w.show();
        QAbstractItemModel *vm = w.view()->model();
        QModelIndex dir = vm->index(0, 0); QCOMPARE(vm->data(dir).toString(), QString("dir"));
        w.view()->expand(dir);
        QModelIndex big = vm->index(0, 0, dir);
        QVERIFY(vm->setData(big, "zz.bin"));                              /* through the proxy, like the delegate does */
        dir = vm->index(0, 0);
        QVERIFY(w.view()->isExpanded(dir));                               /* the rebuild did not collapse it */
        QVERIFY(w.windowTitle().contains('*'));
        QVERIFY(w.view()->editTriggers() & QAbstractItemView::EditKeyPressed);
        QVERIFY(w.view()->editTriggers() & QAbstractItemView::SelectedClicked);
        /* renaming the expanded folder keeps it expanded under its new name */
        QVERIFY(vm->setData(dir, "renamed"));
        bool found = false;
        for (int r = 0; r < vm->rowCount(); r++)
            if (vm->data(vm->index(r, 0)).toString() == "renamed") { found = true; QVERIFY(w.view()->isExpanded(vm->index(r, 0))); }
        QVERIFY(found);
    }
    void testWindowEditorCommitRenames() {
        MainWindow w; QVERIFY(w.openArchive(work)); w.show();
        QAbstractItemModel *vm = w.view()->model();
        QModelIndex dir = vm->index(0, 0); w.view()->expand(dir);
        QModelIndex big = vm->index(0, 0, dir);
        w.view()->setCurrentIndex(big);
        w.view()->edit(big);                                              /* what F2 does */
        auto *ed = w.view()->findChild<QLineEdit *>();
        QVERIFY(ed); QCOMPARE(ed->text(), QString("big.bin"));
        ed->setText("typed.bin");
        QTest::keyClick(ed, Qt::Key_Return);                              /* commit: the rebuild happens under the editor */
        QTest::qWait(50);                                                 /* the delegate commits through a queued call */
        QModelIndex d2 = vm->index(0, 0);
        QStringList names; for (int r = 0; r < vm->rowCount(d2); r++) names << vm->index(r, 0, d2).data().toString();
        QVERIFY(names.contains("typed.bin")); QVERIFY(!names.contains("big.bin"));
        QVERIFY(w.view()->isExpanded(d2));
    }
    void testSaveWithLostHandleReloadsTheFile() {
        MainWindow w; QVERIFY(w.openArchive(work));
        QVERIFY(w.model()->addPaths({writeFile("late.txt", "late")}, "/"));
        psarc__test_fail_reopen = 2;                                       /* the library cannot reopen what it just wrote */
        bool ok = w.save();
        psarc__test_fail_reopen = 0;
        QVERIFY(ok);                                                        /* a successful write is never reported as a failure */
        QVERIFY(!w.windowTitle().contains('*'));
        QCOMPARE(w.archivePath(), work);
        QVERIFY(w.model()->rowCount() > 0);                                 /* the tree shows the reloaded archive */
        QVERIFY(w.saveToBuildAction() != nullptr);
        QVERIFY(w.save());                                                  /* and saving again does not crash */
    }
    void testCreateDialogDefaults() {
        CreateDialog d; psarc_create_options o = d.options();
        QCOMPARE(int(o.comp), int(PSARC_COMP_ZLIB)); QCOMPARE(o.level, 9); QCOMPARE(o.block_size, 65536u); QCOMPARE(o.flags, 3u);
        QCOMPARE(QString(o.store_exts), QString("bik,mp3")); QVERIFY(d.warningHidden());
        d.setFlags(1); QVERIFY(!d.warningHidden()); QCOMPARE(d.options().flags, 1u);
        d.setFlags(3); QVERIFY(d.warningHidden());
        d.setComp(PSARC_COMP_LZMA); QVERIFY(!d.warningHidden());
    }
    void testSaveAsStartsInBuildDir() {
        QCOMPARE(defaultBuildDir(), QDir::currentPath());
        PrefsDialog p2; p2.setBuildDir("/tmp/builds"); p2.accept();
        QCOMPARE(defaultBuildDir(), QString("/tmp/builds"));
    }
    void testSaveRebuilds() {
        MainWindow w; QVERIFY(w.openArchive(work));
        QVERIFY(!w.windowTitle().contains('*'));
        QString f = writeFile("added.txt", "added content");
        QVERIFY(w.model()->addPaths({f}, "/"));
        QVERIFY(w.windowTitle().contains('*'));
        QString out = tmp.path() + "/saved.psarc";
        QVERIFY(w.saveTo(out));
        QVERIFY(!w.windowTitle().contains('*')); QCOMPARE(w.archivePath(), out);
        psarc_t *q = nullptr; QCOMPARE(psarc_open(out.toUtf8().constData(), &q), PSARC_OK);
        QCOMPARE(psarc_entry_count(q), size_t(7));
        QVERIFY(psarc_find(q, "/added.txt", nullptr, 0) == 1);
        psarc_close(q);
#ifdef PSARC_PYTHON
        QProcess py; py.start(PSARC_PYTHON, {"-I", QString(PSARC_TEST_DIR) + "/tools/psarc_ref.py", "validate", out});
        QVERIFY(py.waitForFinished(60000)); QCOMPARE(py.exitCode(), 0);
#endif
        QCOMPARE(QFileInfo(work).size(), QFileInfo(fx("basic_zlib_f3.psarc")).size());   /* the original is untouched by Save As */
    }
    void testNewArchiveSavesAndReopens() {
        MainWindow w; psarc_create_options o; psarc_create_defaults(&o);
        QVERIFY(w.newArchive(o));
        QVERIFY(w.model()->addPaths({writeFile("n/x.txt", "x")}, "/"));
        QString out = tmp.path() + "/fresh.psarc"; QVERIFY(w.saveTo(out));
        psarc_t *q = nullptr; QCOMPARE(psarc_open(out.toUtf8().constData(), &q), PSARC_OK);
        QCOMPARE(psarc_entry_count(q), size_t(1)); psarc_close(q);
    }
    /* ---- Task 10: save modes, new from folder, archive version ---- */
private:
    void setBuildDir(const QString &d, int mode) {                      // writes the shared config like Preferences does
        psarc_settings s; psarc_settings_load(&s);
        strcpy(s.build_dir, d.toUtf8().constData()); s.save_mode = psarc_save_mode(mode); psarc_settings_save(&s);
    }
    // Closes any message box that opens and reports whether one did (a modal box would hang the test).
    struct BoxWatcher {
        QTimer t; bool seen = false; QString text;
        BoxWatcher() { QObject::connect(&t, &QTimer::timeout, [this] {
            if (auto *b = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) { seen = true; text = b->text(); b->close(); } });
            t.start(10); }
    };
private slots:
    void testSaveInPlaceNoErrorAndHandleUsable() {                      // regression: "cannot open '<garbage>'" after a successful save
        MainWindow w; QVERIFY(w.openArchive(work));
        QVERIFY(w.model()->addPaths({writeFile("inplace.txt", "in place")}, "/"));
        QVERIFY(w.windowTitle().contains('*'));
        BoxWatcher box;
        QVERIFY(w.saveTo(QString()));
        QVERIFY2(!box.seen, qPrintable(box.text));
        QVERIFY(!w.windowTitle().contains('*'));
        QCOMPARE(w.archivePath(), work);
        QCOMPARE(w.model()->rowCount(), 5);                           // dir, a.txt, empty.txt, exact.bin, inplace.txt: still listed
        QVERIFY(child(*w.model(), QModelIndex(), "inplace.txt").isValid());
    }
    void testSaveToBuildFolderWritesCopy() {
        QString bd = tmp.path() + "/builds/sub"; setBuildDir(bd, PSARC_SAVE_BUILD_DIR);
        qint64 before = QFileInfo(work).size();
        MainWindow w; QVERIFY(w.openArchive(work));
        QVERIFY(w.model()->addPaths({writeFile("b.txt", "build")}, "/"));
        QVERIFY(w.saveToBuildFolder());
        QVERIFY(QFileInfo(bd + "/work.psarc").exists());                // created the folder, same file name
        QCOMPARE(QFileInfo(work).size(), before);                       // original untouched
        psarc_t *q = nullptr; QCOMPARE(psarc_open((bd + "/work.psarc").toUtf8().constData(), &q), PSARC_OK);
        QVERIFY(psarc_find(q, "/b.txt", nullptr, 0) == 1); psarc_close(q);
    }
    void testSaveToBuildFolderCollisionAsks() {
        QString bd = tmp.path() + "/builds2"; setBuildDir(bd, PSARC_SAVE_BUILD_DIR);
        QDir().mkpath(bd); QFile ex(bd + "/work.psarc"); QVERIFY(ex.open(QIODevice::WriteOnly)); ex.write("old"); ex.close();
        MainWindow w; QVERIFY(w.openArchive(work));
        QVERIFY(w.model()->addPaths({writeFile("c.txt", "c")}, "/"));
        int asked = 0; bool answer = false;
        w.hooks().question = [&](const QString &, const QString &) { asked++; return answer; };
        QVERIFY(!w.saveToBuildFolder());
        QCOMPARE(asked, 1); QCOMPARE(QFileInfo(bd + "/work.psarc").size(), qint64(3));       // declined: nothing written
        answer = true;
        QVERIFY(w.saveToBuildFolder());
        QCOMPARE(asked, 2); QVERIFY(QFileInfo(bd + "/work.psarc").size() > 3);
    }
    void testBuildFolderUnsetDisablesAction() {
        MainWindow w; QVERIFY(w.openArchive(work));
        QVERIFY(!w.saveToBuildAction()->isEnabled());
        setBuildDir(tmp.path() + "/bd3", PSARC_SAVE_IN_PLACE);
        w.applySettings();
        QVERIFY(w.saveToBuildAction()->isEnabled());
    }
    void testSaveModeIsRemembered() {
        { MainWindow w; QCOMPARE(w.saveMode(), int(PSARC_SAVE_IN_PLACE)); w.setSaveMode(PSARC_SAVE_BUILD_DIR); }
        psarc_settings s; psarc_settings_load(&s); QCOMPARE(int(s.save_mode), int(PSARC_SAVE_BUILD_DIR));
        MainWindow again; QCOMPARE(again.saveMode(), int(PSARC_SAVE_BUILD_DIR));
    }
    void testPathlessNewArchiveAlwaysAsksWhere() {
        setBuildDir(tmp.path() + "/bd4", PSARC_SAVE_BUILD_DIR);
        MainWindow w; psarc_create_options o; psarc_create_defaults(&o);
        QVERIFY(w.newArchive(o)); QVERIFY(w.model()->addPaths({writeFile("p.txt", "p")}, "/"));
        int asked = 0; QString target = tmp.path() + "/chosen.psarc";
        w.hooks().saveFile = [&](const QString &, const QString &start) { asked++; Q_UNUSED(start); return target; };
        w.saveToBuildFolder();                                           // no file name yet: the chooser decides
        QCOMPARE(asked, 1); QVERIFY(QFileInfo(target).exists()); QCOMPARE(w.archivePath(), target);
    }
    void testNewFromFolderBuildsTree() {
        writeFile("nf/top.txt", "top"); writeFile("nf/sub/deep.txt", "deep");
        MainWindow w; psarc_create_options o; psarc_create_defaults(&o);
        QVERIFY(w.newFromFolder(tmp.path() + "/nf", o));
        QVERIFY(w.model()->isModified()); QVERIFY(w.archivePath().isEmpty());
        QVERIFY(child(*w.model(), QModelIndex(), "top.txt").isValid());
        QVERIFY(child(*w.model(), child(*w.model(), QModelIndex(), "sub"), "deep.txt").isValid());
        QVERIFY(w.statusText().contains("v1.4"));
    }
    void testCreateDialogVersion() {
        CreateDialog d; psarc_create_options o = d.options();
        QCOMPARE(int(o.version_major), 1); QCOMPARE(int(o.version_minor), 4); QVERIFY(d.warningHidden());
        d.setVersion(1, 3);
        QVERIFY(!d.warningHidden());
        o = d.options(); QCOMPARE(int(o.version_major), 1); QCOMPARE(int(o.version_minor), 3);
        d.setVersion(1, 4); QVERIFY(d.warningHidden());
    }
};
QTEST_MAIN(TestEditing)
#include "test_editing.moc"
