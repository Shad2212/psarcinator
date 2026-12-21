/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QDialog>
#include "worker.h"
class QProgressBar;
class QLabel;
class QPushButton;

/* Modal dialog with a real bar (0-100), percentage, current file and Cancel. */
class ProgressDialog : public QDialog {
    Q_OBJECT
public:
    explicit ProgressDialog(const QString &title, QWidget *parent = nullptr);
    int value() const;
    QString currentText() const;
    QString percentText() const;
    /* Runs task on a worker thread behind a ProgressDialog; returns the library error (PSARC_OK on success)
       and fills *message. Blocks (with an event loop) until the task is done or cancelled. */
    /* True while any run() is in progress: the windows must not close (and free the archive) under a worker. */
    static bool busy();
    static int run(QWidget *parent, const QString &title, Worker::Task task, QString *message);
public slots:
    void setProgress(quint64 done, quint64 total, const QString &current);
signals:
    void cancelRequested();
protected:
    void reject() override;
private:
    QProgressBar *bar_;
    QLabel *percent_, *current_;
    QPushButton *cancel_;
};
