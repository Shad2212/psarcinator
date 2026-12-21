/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "progressdialog.h"
#include <QEventLoop>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>

ProgressDialog::ProgressDialog(const QString &title, QWidget *parent) : QDialog(parent) {
    setWindowTitle(title);
    setModal(true);
    setMinimumWidth(420);
    bar_ = new QProgressBar(this); bar_->setRange(0, 100); bar_->setValue(0); bar_->setTextVisible(false);
    percent_ = new QLabel("0%", this);
    current_ = new QLabel(this); current_->setTextInteractionFlags(Qt::NoTextInteraction);
    current_->setMinimumWidth(380); current_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    cancel_ = new QPushButton(tr("Cancel"), this);
    auto *row = new QHBoxLayout; row->addWidget(bar_, 1); row->addWidget(percent_);
    auto *lay = new QVBoxLayout(this); lay->addLayout(row); lay->addWidget(current_);
    lay->addWidget(cancel_, 0, Qt::AlignRight);
    connect(cancel_, &QPushButton::clicked, this, &ProgressDialog::reject);
}

void ProgressDialog::reject() {
    cancel_->setEnabled(false);
    current_->setText(tr("Cancelling…"));
    emit cancelRequested();       /* the dialog closes when the task reports it has stopped */
}

void ProgressDialog::setProgress(quint64 done, quint64 total, const QString &current) {
    int pct = total == 0 ? (done == 0 ? 0 : 100) : int(qMin<quint64>(100, done * 100 / total));
    bar_->setValue(pct);
    percent_->setText(QString::number(pct) + "%");
    if (!current.isEmpty()) current_->setText(current);
}

int ProgressDialog::value() const { return bar_->value(); }
QString ProgressDialog::currentText() const { return current_->text(); }
QString ProgressDialog::percentText() const { return percent_->text(); }

static int g_running = 0;
bool ProgressDialog::busy() { return g_running > 0; }

int ProgressDialog::run(QWidget *parent, const QString &title, Worker::Task task, QString *message) {
    ProgressDialog dlg(title, parent);
    QThread thread;
    Worker worker(std::move(task));
    worker.moveToThread(&thread);
    int result = PSARC_E_IO; QString msg;
    QEventLoop loop;
    connect(&thread, &QThread::started, &worker, &Worker::run);
    connect(&worker, &Worker::progress, &dlg, &ProgressDialog::setProgress, Qt::QueuedConnection);
    connect(&dlg, &ProgressDialog::cancelRequested, &worker, &Worker::cancel, Qt::DirectConnection);
    connect(&worker, &Worker::finished, &loop, [&](int e, QString m) { result = e; msg = m; loop.quit(); }, Qt::QueuedConnection);
    thread.start();
    dlg.show();
    g_running++;
    loop.exec();
    g_running--;
    thread.quit(); thread.wait();
    dlg.hide();
    if (message) *message = msg;
    return result;
}
