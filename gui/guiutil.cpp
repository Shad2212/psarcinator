/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "guiutil.h"
#include <QDir>

QString defaultExtractDir(const QString &archivePath) {
    psarc_settings s;
    psarc_settings_load(&s);
    char buf[2048];
    if (psarc_resolve_extract_dir(&s, archivePath.toUtf8().constData(), nullptr, buf, sizeof buf) != PSARC_OK)
        return QDir::currentPath();
    return QString::fromUtf8(buf);
}

QString libraryMessage(int err) {
    const char *m = psarc_last_message();
    return QString::fromUtf8(m && *m ? m : psarc_strerror(static_cast<psarc_err>(err)));
}

QString defaultBuildDir() {
    psarc_settings s;
    psarc_settings_load(&s);
    return s.build_dir[0] ? QString::fromUtf8(s.build_dir) : QDir::currentPath();
}
