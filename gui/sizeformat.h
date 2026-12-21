/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QString>
class QTreeView;
extern "C" {
#include "psarc/psarc.h"
}

/* Human-readable size. bytes: "1234 B"; iec: "1.5 KiB"; si_binary: "1.5 KB" (1024-based); decimal: "1.5 KB"
   (1000-based). One decimal place from the first unit up; values below one unit are shown as whole bytes. */
QString formatSize(quint64 bytes, psarc_size_units units);

/* Tree depth setting: -1 collapses everything, 0 expands everything, N (1..10) expands N levels of folders
   (the top-level folders and the N-1 levels of folders beneath them). */
void applyExpandLevels(QTreeView *view, int levels);
