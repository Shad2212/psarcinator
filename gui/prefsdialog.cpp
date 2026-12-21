/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "prefsdialog.h"
#include "guiutil.h"
#include "logger.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QLabel>
#include <QSpinBox>
#include <QUrl>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <cstring>

static QWidget *rowWith(QLineEdit *e, QPushButton *b) {
    auto *w = new QWidget; auto *l = new QHBoxLayout(w); l->setContentsMargins(0, 0, 0, 0); l->addWidget(e, 1); l->addWidget(b); return w;
}

/* Builds the Preferences form from the shared config.ini; accept() writes every key back. */
PrefsDialog::PrefsDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(tr("Preferences"));
    psarc_settings s; psarc_settings_load(&s);
    extract_ = new QLineEdit(QString::fromUtf8(s.extract_dir), this);
    build_ = new QLineEdit(QString::fromUtf8(s.build_dir), this);
    extract_->setPlaceholderText(tr("(not set: extract next to the current folder)"));
    build_->setPlaceholderText(tr("(not set: build in the current folder)"));
    auto *be = new QPushButton(tr("Browse…"), this), *bb = new QPushButton(tr("Browse…"), this);
    connect(be, &QPushButton::clicked, this, &PrefsDialog::browseExtract);
    connect(bb, &QPushButton::clicked, this, &PrefsDialog::browseBuild);
    saveMode_ = new QComboBox(this);
    saveMode_->addItem(tr("Save in place (overwrite the opened archive)"), int(PSARC_SAVE_IN_PLACE));
    saveMode_->addItem(tr("Save to the default build folder"), int(PSARC_SAVE_BUILD_DIR));
    saveMode_->setCurrentIndex(s.save_mode == PSARC_SAVE_BUILD_DIR ? 1 : 0);
    log_ = new QCheckBox(tr("Write a log file for each session"), this);
    log_->setChecked(s.log_enabled != 0);
    auto *openLog = new QPushButton(tr("Open log folder"), this);
    connect(openLog, &QPushButton::clicked, this, &PrefsDialog::openLogFolder);
    const QString active = Logger::instance().logDir();
    QString logText = active;
    if (active.isEmpty()) logText = Logger::instance().fileFailed() ? tr("(logging failed: no writable log folder)") : tr("(logging is off)");
    logDir_ = new QLabel(logText, this);
    logDir_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    depth_ = new QSpinBox(this);
    depth_->setRange(-1, 10);
    depth_->setSpecialValueText(tr("-1  (collapse all)"));       /* shown for the minimum */
    depth_->setValue(s.expand_levels);
    depth_->setToolTip(tr("-1 collapses every folder, 0 expands everything, 1-10 expands that many levels when an archive opens."));
    units_ = new QComboBox(this);                                 /* order is part of the settings contract */
    units_->addItem(tr("Bytes (1234 B)"), int(PSARC_UNITS_BYTES));
    units_->addItem(tr("IEC binary prefixes (KiB, MiB)"), int(PSARC_UNITS_IEC));
    units_->addItem(tr("Binary prefixes, SI symbols (KB = 1024 B)"), int(PSARC_UNITS_SI_BINARY));
    units_->addItem(tr("Decimal prefixes, SI symbols (KB = 1000 B)"), int(PSARC_UNITS_DECIMAL));
    units_->setCurrentIndex(int(s.size_units));
    auto *form = new QFormLayout;
    form->addRow(tr("Default extract folder:"), rowWith(extract_, be));
    form->addRow(tr("Default build folder:"), rowWith(build_, bb));
    form->addRow(tr("Save button writes:"), saveMode_);
    form->addRow(tr("Tree depth on open:"), depth_);
    form->addRow(tr("Size units:"), units_);
    form->addRow(log_, openLog);
    form->addRow(tr("Log folder:"), logDir_);
    auto *bx = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(bx, &QDialogButtonBox::accepted, this, &PrefsDialog::accept);
    connect(bx, &QDialogButtonBox::rejected, this, &PrefsDialog::reject);
    auto *lay = new QVBoxLayout(this); lay->addLayout(form); lay->addWidget(bx);
    setMinimumWidth(520);
}

QString PrefsDialog::extractDir() const { return extract_->text(); }
QString PrefsDialog::buildDir() const { return build_->text(); }
void PrefsDialog::setExtractDir(const QString &s) { extract_->setText(s); }
void PrefsDialog::setBuildDir(const QString &s) { build_->setText(s); }

int PrefsDialog::saveMode() const { return saveMode_->currentData().toInt(); }
void PrefsDialog::setSaveMode(int m) { saveMode_->setCurrentIndex(m == PSARC_SAVE_BUILD_DIR ? 1 : 0); }
bool PrefsDialog::logEnabled() const { return log_->isChecked(); }
void PrefsDialog::setLogEnabled(bool on) { log_->setChecked(on); }
int PrefsDialog::expandLevels() const { return depth_->value(); }
void PrefsDialog::setExpandLevels(int n) { depth_->setValue(n); }      // the spin box clamps to -1..10
int PrefsDialog::sizeUnits() const { return units_->currentData().toInt(); }
void PrefsDialog::setSizeUnits(int u) { units_->setCurrentIndex(qBound(0, u, units_->count() - 1)); }

void PrefsDialog::openLogFolder() {
    const QString d = Logger::instance().logDir();
    if (d.isEmpty()) { QMessageBox::information(this, windowTitle(), tr("No log file is open in this session.")); return; }
    QDesktopServices::openUrl(QUrl::fromLocalFile(d));
}

void PrefsDialog::browseExtract() {
    QString d = QFileDialog::getExistingDirectory(this, tr("Default extract folder"), extract_->text());
    if (!d.isEmpty()) extract_->setText(d);
}
void PrefsDialog::browseBuild() {
    QString d = QFileDialog::getExistingDirectory(this, tr("Default build folder"), build_->text());
    if (!d.isEmpty()) build_->setText(d);
}

void PrefsDialog::accept() {
    psarc_settings s; psarc_settings_load(&s);   // keep keys this dialog does not edit
    QByteArray e = extract_->text().trimmed().toUtf8(), b = build_->text().trimmed().toUtf8();
    if (e.size() >= int(sizeof s.extract_dir) || b.size() >= int(sizeof s.build_dir)) {
        QMessageBox::warning(this, windowTitle(), tr("A folder path is too long.")); return;
    }
    std::memset(s.extract_dir, 0, sizeof s.extract_dir); std::memset(s.build_dir, 0, sizeof s.build_dir);   // drop stale tails of the loaded values
    std::memcpy(s.extract_dir, e.constData(), size_t(e.size()));
    std::memcpy(s.build_dir, b.constData(), size_t(b.size()));
    s.save_mode = psarc_save_mode(saveMode());
    s.log_enabled = logEnabled() ? 1 : 0;
    s.expand_levels = expandLevels();
    s.size_units = psarc_size_units(sizeUnits());
    psarc_err err = psarc_settings_save(&s);
    if (err != PSARC_OK) { QMessageBox::warning(this, windowTitle(), libraryMessage(err)); return; }
    QDialog::accept();
}
