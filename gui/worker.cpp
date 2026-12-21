/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "worker.h"
#include "guiutil.h"
#include <QElapsedTimer>

static QElapsedTimer &clockTimer() { static QElapsedTimer t; if (!t.isValid()) t.start(); return t; }

Worker::Worker(Task task, QObject *parent) : QObject(parent), task_(std::move(task)) {}

void Worker::cancel() { cancelled_.store(true); }

int Worker::callback(uint64_t done, uint64_t total, const char *current, void *ud) {
    Worker *w = static_cast<Worker *>(ud);
    qint64 now = clockTimer().elapsed();
    /* always report the start and the end; otherwise at most ~20 updates a second */
    if (done == 0 || done >= total || now - w->lastEmitMs_ >= 50) {
        w->lastEmitMs_ = now;
        emit w->progress(done, total, QString::fromUtf8(current ? current : ""));
    }
    return w->cancelled_.load() ? 1 : 0;
}

void Worker::run() {
    psarc_err e = task_(&Worker::callback, this);
    emit finished(static_cast<int>(e), e == PSARC_OK ? QString() : libraryMessage(e));
}
