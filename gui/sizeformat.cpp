/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sizeformat.h"
#include <QTreeView>

QString formatSize(quint64 bytes, psarc_size_units units) {
    if (units == PSARC_UNITS_BYTES) return QString::number(bytes) + " B";
    const bool dec = units == PSARC_UNITS_DECIMAL;
    const double base = dec ? 1000.0 : 1024.0;
    static const char *const si[] = {"KB", "MB", "GB", "TB", "PB", "EB"};
    static const char *const iec[] = {"KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    const char *const *names = units == PSARC_UNITS_IEC ? iec : si;
    if (bytes < (dec ? 1000u : 1024u)) return QString::number(bytes) + " B";
    double v = double(bytes);
    int u = -1;
    while (v >= base && u < 5) { v /= base; u++; }
    /* 1023.96 KB would print as "1024.0 KB": move up a unit instead */
    if (QString::number(v, 'f', 1) == QString::number(base, 'f', 1) && u < 5) { v /= base; u++; }
    return QString::number(v, 'f', 1) + " " + names[u];
}

void applyExpandLevels(QTreeView *view, int levels) {
    if (levels < 0) view->collapseAll();
    else if (levels == 0) view->expandAll();
    else { view->collapseAll(); view->expandToDepth(levels - 1); }
}
