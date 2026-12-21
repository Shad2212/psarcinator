/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "createdialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QVBoxLayout>

/* Builds the New-archive form: compression, level, block size, flags, store-only extensions, version. */
CreateDialog::CreateDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(tr("New archive"));
    psarc_create_options d; psarc_create_defaults(&d);
    comp_ = new QComboBox(this); comp_->addItem("zlib", int(PSARC_COMP_ZLIB)); comp_->addItem("lzma", int(PSARC_COMP_LZMA));
    comp_->setCurrentIndex(d.comp == PSARC_COMP_ZLIB ? 0 : 1);
    level_ = new QSpinBox(this); level_->setRange(0, 9); level_->setValue(d.level);
    verMinor_ = new QSpinBox(this); verMinor_->setRange(0, 99); verMinor_->setValue(d.version_minor); verMinor_->setPrefix("1.");
    verMinor_->setToolTip(tr("Archive format version. 1.4 is what MotorStorm Apocalypse uses; other versions are untested."));
    block_ = new QComboBox(this);
    for (uint32_t b : {16384u, 32768u, 65536u, 131072u, 262144u, 1048576u}) block_->addItem(QString::number(b), b);
    setBlockSize(d.block_size);
    ignorecase_ = new QCheckBox(tr("Ignore case (flag 1)"), this); ignorecase_->setChecked(d.flags & PSARC_FLAG_IGNORECASE);
    absolute_ = new QCheckBox(tr("Absolute paths (flag 2)"), this); absolute_->setChecked(d.flags & PSARC_FLAG_ABSOLUTE);
    exts_ = new QLineEdit(QString::fromUtf8(d.store_exts), this);
    exts_->setToolTip(tr("Comma-separated extensions stored without compression"));
    warning_ = new QLabel(tr("Warning: these settings have not been verified against real archives."), this);
    warning_->setStyleSheet("color: #b36b00"); warning_->setWordWrap(true);
    auto *form = new QFormLayout;
    form->addRow(tr("Compression:"), comp_); form->addRow(tr("Level (0-9):"), level_); form->addRow(tr("Block size:"), block_);
    form->addRow(tr("Version:"), verMinor_);
    form->addRow(ignorecase_); form->addRow(absolute_); form->addRow(tr("Store uncompressed:"), exts_);
    auto *bx = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(bx, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bx, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *lay = new QVBoxLayout(this); lay->addLayout(form); lay->addWidget(warning_); lay->addWidget(bx);
    for (QComboBox *c : {comp_, block_}) connect(c, &QComboBox::currentIndexChanged, this, &CreateDialog::refreshWarning);
    connect(verMinor_, qOverload<int>(&QSpinBox::valueChanged), this, &CreateDialog::refreshWarning);
    connect(ignorecase_, &QCheckBox::toggled, this, &CreateDialog::refreshWarning);
    connect(absolute_, &QCheckBox::toggled, this, &CreateDialog::refreshWarning);
    refreshWarning();
}

psarc_create_options CreateDialog::options() const {
    psarc_create_options o; psarc_create_defaults(&o);
    o.comp = comp_->currentData().toInt() == int(PSARC_COMP_LZMA) ? PSARC_COMP_LZMA : PSARC_COMP_ZLIB;
    o.level = level_->value();
    o.block_size = block_->currentData().toUInt();
    o.flags = (ignorecase_->isChecked() ? PSARC_FLAG_IGNORECASE : 0) | (absolute_->isChecked() ? PSARC_FLAG_ABSOLUTE : 0);
    o.version_major = 1; o.version_minor = uint16_t(verMinor_->value());
    extsBytes_ = exts_->text().trimmed().toUtf8();
    o.store_exts = extsBytes_.constData();
    return o;
}

void CreateDialog::setComp(psarc_comp c) { comp_->setCurrentIndex(c == PSARC_COMP_ZLIB ? 0 : 1); }
void CreateDialog::setBlockSize(uint32_t b) { int i = block_->findData(b); if (i >= 0) block_->setCurrentIndex(i); }
void CreateDialog::setFlags(uint32_t f) { ignorecase_->setChecked(f & PSARC_FLAG_IGNORECASE); absolute_->setChecked(f & PSARC_FLAG_ABSOLUTE); }
void CreateDialog::setVersion(uint16_t, uint16_t minor) { verMinor_->setValue(minor); }
bool CreateDialog::warningHidden() const { return warning_->isHidden(); }

void CreateDialog::refreshWarning() {
    psarc_create_options o = options();
    psarc_t *p = nullptr; bool unverified = false;
    if (psarc_new(&o, &p) == PSARC_OK) { psarc_info i; psarc_get_info(p, &i); unverified = i.unverified; psarc_close(p); }
    warning_->setVisible(unverified);
}
