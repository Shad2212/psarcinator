/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QObject>
#include <atomic>
#include <functional>
extern "C" {
#include "psarc/psarc.h"
}

/* Runs one long library call. Move to a QThread and call run() from its started() signal.
   cancel() is thread-safe and takes effect at the library's next progress callback. */
class Worker : public QObject {
    Q_OBJECT
public:
    using Task = std::function<psarc_err(psarc_progress_fn, void *)>;
    explicit Worker(Task task, QObject *parent = nullptr);
public slots:
    void run();
    void cancel();
signals:
    void progress(quint64 done, quint64 total, QString current);
    void finished(int err, QString message);
private:
    static int callback(uint64_t done, uint64_t total, const char *current, void *ud);
    Task task_;
    std::atomic<bool> cancelled_{false};
    qint64 lastEmitMs_ = -1000;
};
