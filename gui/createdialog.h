/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QDialog>
#include <QByteArray>
extern "C" {
#include "psarc/psarc.h"
}
class QComboBox; class QSpinBox; class QCheckBox; class QLineEdit; class QLabel;

/* Settings for a new archive. Defaults come from psarc_create_defaults. */
class CreateDialog : public QDialog {
    Q_OBJECT
public:
    explicit CreateDialog(QWidget *parent = nullptr);
    psarc_create_options options() const;      /* store_exts points into this dialog */
    void setComp(psarc_comp);
    void setBlockSize(uint32_t);
    void setFlags(uint32_t);
    void setVersion(uint16_t major, uint16_t minor);   /* major is always 1 */
    bool warningHidden() const;
private slots:
    void refreshWarning();
private:
    QComboBox *comp_, *block_;
    QSpinBox *level_, *verMinor_;
    QCheckBox *ignorecase_, *absolute_;
    QLineEdit *exts_;
    QLabel *warning_;
    mutable QByteArray extsBytes_;
};
