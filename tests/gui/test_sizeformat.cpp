/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <QtTest>
#include <QStandardItemModel>
#include <QTreeView>
#include "sizeformat.h"

class TestSizeFormat : public QObject {
    Q_OBJECT
private slots:
    void testBytes() {
        QCOMPARE(formatSize(0, PSARC_UNITS_BYTES), QString("0 B"));
        QCOMPARE(formatSize(1234, PSARC_UNITS_BYTES), QString("1234 B"));
        QCOMPARE(formatSize(150000, PSARC_UNITS_BYTES), QString("150000 B"));
    }
    void testIec() {
        QCOMPARE(formatSize(0, PSARC_UNITS_IEC), QString("0 B"));
        QCOMPARE(formatSize(1023, PSARC_UNITS_IEC), QString("1023 B"));
        QCOMPARE(formatSize(1024, PSARC_UNITS_IEC), QString("1.0 KiB"));
        QCOMPARE(formatSize(1536, PSARC_UNITS_IEC), QString("1.5 KiB"));
        QCOMPARE(formatSize(1000, PSARC_UNITS_IEC), QString("1000 B"));
        QCOMPARE(formatSize(5ull << 30, PSARC_UNITS_IEC), QString("5.0 GiB"));
    }
    void testSiBinary() {
        QCOMPARE(formatSize(0, PSARC_UNITS_SI_BINARY), QString("0 B"));
        QCOMPARE(formatSize(1023, PSARC_UNITS_SI_BINARY), QString("1023 B"));
        QCOMPARE(formatSize(1024, PSARC_UNITS_SI_BINARY), QString("1.0 KB"));
        QCOMPARE(formatSize(1536, PSARC_UNITS_SI_BINARY), QString("1.5 KB"));
        QCOMPARE(formatSize(1000, PSARC_UNITS_SI_BINARY), QString("1000 B"));
        QCOMPARE(formatSize(5ull << 30, PSARC_UNITS_SI_BINARY), QString("5.0 GB"));
    }
    void testDecimal() {
        QCOMPARE(formatSize(0, PSARC_UNITS_DECIMAL), QString("0 B"));
        QCOMPARE(formatSize(1023, PSARC_UNITS_DECIMAL), QString("1.0 KB"));
        QCOMPARE(formatSize(999, PSARC_UNITS_DECIMAL), QString("999 B"));
        QCOMPARE(formatSize(1000, PSARC_UNITS_DECIMAL), QString("1.0 KB"));
        QCOMPARE(formatSize(1536, PSARC_UNITS_DECIMAL), QString("1.5 KB"));
        QCOMPARE(formatSize(5ull << 30, PSARC_UNITS_DECIMAL), QString("5.4 GB"));
    }
    void testRoundingNeverShowsBase() {
        QCOMPARE(formatSize(1048575, PSARC_UNITS_SI_BINARY), QString("1.0 MB"));      /* not "1024.0 KB" */
    }
    void testExpandLevels() {
        QStandardItemModel m;                                    /* a/b/c/d.txt, plus a top-level file */
        auto *a = new QStandardItem("a"), *b = new QStandardItem("b"), *c = new QStandardItem("c"), *d = new QStandardItem("d.txt");
        c->appendRow(d); b->appendRow(c); a->appendRow(b); m.appendRow(a); m.appendRow(new QStandardItem("top.txt"));
        QTreeView v; v.setModel(&m);
        applyExpandLevels(&v, 2);
        QVERIFY(v.isExpanded(a->index())); QVERIFY(v.isExpanded(b->index())); QVERIFY(!v.isExpanded(c->index()));
        applyExpandLevels(&v, 1);
        QVERIFY(v.isExpanded(a->index())); QVERIFY(!v.isExpanded(b->index()));
        applyExpandLevels(&v, -1);
        QVERIFY(!v.isExpanded(a->index()));
        applyExpandLevels(&v, 0);
        QVERIFY(v.isExpanded(a->index()) && v.isExpanded(b->index()) && v.isExpanded(c->index()));
    }
};
QTEST_MAIN(TestSizeFormat)
#include "test_sizeformat.moc"
