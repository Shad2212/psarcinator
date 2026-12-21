/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QMainWindow>
#include <functional>
extern "C" {
#include "psarc/psarc.h"
}
class ArchiveModel;
class Prompter;
class QTreeView;
class QLineEdit;
class QToolButton;
class SearchProxy;
class QLabel;
class QAction;
class QMenu;
#include <QModelIndexList>
#include <QSet>
#include <QString>

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    bool openArchive(const QString &path);
    bool newArchive(const psarc_create_options &);
    /* Rebuilds the archive into dest (the opened path when empty) through the worker; true on success. */
    bool saveTo(const QString &dest);
    /* Runs a library call on a worker thread behind the progress dialog. */
    int runTask(const QString &title, std::function<psarc_err(psarc_progress_fn, void *)> task, QString *message);
    ArchiveModel *model() const { return model_; }
    QTreeView *view() const { return view_; }
    QLineEdit *searchEdit() const { return search_; }
    QToolButton *regexToggle() const { return regex_; }
    QString archivePath() const { return path_; }
    QString statusText() const;
    /* New archive filled from a folder's contents (paths relative to it); unsaved until the user picks a file. */
    bool newFromFolder(const QString &dir, const psarc_create_options &);
    /* Dialogs the window opens itself, replaceable so tests can answer them. Empty function = real dialog. */
    struct ChooserHooks {
        std::function<QString(const QString &title, const QString &startPath)> saveFile;   /* empty result = cancelled */
        std::function<bool(const QString &title, const QString &text)> question;           /* yes/no */
        std::function<QString(const QString &title)> openDirectory;
    };
    ChooserHooks &hooks() { return hooks_; }
    int saveMode() const { return saveMode_; }                      /* psarc_save_mode */
    void setSaveMode(int mode);                                      /* remembers the choice in the shared config */
    QAction *saveToBuildAction() const { return actSaveBuild_; }
    void applySettings();                                            /* re-reads settings that affect the window */
public slots:
    bool save();                                                     /* runs the remembered save mode */
    bool saveInPlace();
    bool saveToBuildFolder();
    bool saveAs();
protected:
    void closeEvent(QCloseEvent *) override;
private slots:
    void openDialog();
    void newDialog();
    void newFromFolderDialog();
    void addFiles();
    void addFolder();
    void removeSelected();
    void replaceSelected();
    void extractSelected();
    void extractAll();
    void editPreferences();
    void showContextMenu(const QPoint &);
private:
    void closeArchive();
    bool maybeSave();                  /* false if the user cancelled */
    void updateTitle();
    void updateStatus();
    void updateActions();
    void applySearch();                /* pushes the search box into the proxy and fixes expansion */
    void captureExpansion();           /* remembers which folders are open before a rebuild */
    void reapplyExpansion();           /* reopens them after an edit (everything while searching) */
    void restoreExpansion();           /* expand-all while searching, else the configured depth */
    QModelIndexList selectedSource() const;   /* selected rows mapped back to the archive model */
    void extractIndices(const QList<qulonglong> &idx, const QString &what);
    QString dropTarget() const;
    psarc_t *p_ = nullptr;
    QString path_;
    ArchiveModel *model_;
    QTreeView *view_;
    SearchProxy *proxy_;
    QLineEdit *search_;
    QToolButton *regex_;
    QLabel *status_;
    Prompter *prompter_;
    ChooserHooks hooks_;
    int saveMode_ = 0;
    QSet<QString> expanded_;           /* archive paths of the open folders, kept across edit rebuilds */
    QAction *actSaveInPlace_, *actSaveBuild_, *actNewFromFolder_;
    QAction *actSave_, *actSaveAs_, *actAddFiles_, *actAddFolder_, *actRemove_, *actReplace_, *actExtractSel_, *actExtractAll_;
};
