/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QString>
extern "C" {
#include "psarc/psarc.h"
}

/* The folder an extract dialog should start in for this archive (settings extract_dir/<stem>, else ./<stem>). */
QString defaultExtractDir(const QString &archivePath);
/* Error text for a library call: the last library message, else the generic error string. */
QString libraryMessage(int err);
/* The folder Save As / New dialogs start in: settings build_dir when set, else the current folder. */
QString defaultBuildDir();
