/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QDialog>
#include <QLabel>
class QLineEdit;
class QComboBox;
class QCheckBox;
class QSpinBox;
class QLabel;

/* Edit > Preferences: every GUI setting, stored in the same config.ini the CLI reads. */
class PrefsDialog : public QDialog {
    Q_OBJECT
public:
    QString logFolderText() const { return logDir_->text(); }
    explicit PrefsDialog(QWidget *parent = nullptr);
    QString extractDir() const;
    QString buildDir() const;
    void setExtractDir(const QString &);
    void setBuildDir(const QString &);
    int saveMode() const;                 /* psarc_save_mode */
    void setSaveMode(int);
    bool logEnabled() const;
    void setLogEnabled(bool);
    int expandLevels() const;             /* -1 collapse all, 0 expand all, 1..10 levels */
    void setExpandLevels(int);            /* clamped to -1..10 */
    int sizeUnits() const;                /* psarc_size_units */
    void setSizeUnits(int);
    QComboBox *sizeUnitsCombo() const { return units_; }
    void accept() override;       /* saves; on failure shows a message and stays open */
private slots:
    void browseExtract();
    void browseBuild();
    void openLogFolder();
private:
    QLineEdit *extract_, *build_;
    QComboBox *saveMode_, *units_;
    QCheckBox *log_;
    QSpinBox *depth_;
    QLabel *logDir_;
};
