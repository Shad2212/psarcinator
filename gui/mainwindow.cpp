/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "mainwindow.h"
#include "archivemodel.h"
#include "searchproxy.h"
#include <functional>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include "createdialog.h"
#include "guiutil.h"
#include "logger.h"
#include "sizeformat.h"
#include "prefsdialog.h"
#include "progressdialog.h"
#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>

namespace {
struct MessageBoxPrompter : Prompter {
    QWidget *parent;
    explicit MessageBoxPrompter(QWidget *p) : parent(p) {}
    bool confirmReplace(const QString &path) override {
        return QMessageBox::question(parent, QObject::tr("Replace?"), QObject::tr("%1 already exists in the archive. Replace it?").arg(path)) == QMessageBox::Yes;
    }
    bool confirmLargeDragOut(quint64 bytes) override {
        return QMessageBox::question(parent, QObject::tr("Large selection"),
            QObject::tr("Dragging this selection out extracts %1 first, which can take a while and needs that much free disk space. Continue?")
                .arg(QLocale().formattedDataSize(qint64(bytes)))) == QMessageBox::Yes;
    }
};
}

/* Builds the whole window: model + search proxy + tree view, actions, menus, toolbar, status bar and the
   signal wiring between them. */
MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    resize(860, 580);
    model_ = new ArchiveModel(this);
    prompter_ = new MessageBoxPrompter(this);
    model_->setPrompter(prompter_);
    model_->setDialogParent(this);
    { psarc_settings s; psarc_settings_load(&s); model_->setSizeUnits(s.size_units); }
    view_ = new QTreeView(this);
    proxy_ = new SearchProxy(this);
    proxy_->setSourceModel(model_);
    view_->setModel(proxy_);
    view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view_->setUniformRowHeights(true);
    view_->setDragEnabled(true);
    view_->setAcceptDrops(true);
    view_->setDropIndicatorShown(true);
    view_->setDragDropMode(QAbstractItemView::DragDrop);
    view_->setDefaultDropAction(Qt::MoveAction);                 /* inside the tree a drop moves; outside targets choose */
    view_->setEditTriggers(QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);   /* F2 / slow click renames */
    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    view_->header()->setStretchLastSection(false);
    view_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(tr("Search paths (matches in any folder)…"));
    search_->setClearButtonEnabled(true);
    regex_ = new QToolButton(this);
    regex_->setText(tr("Regex"));
    regex_->setCheckable(true);
    regex_->setToolTip(tr("Treat the search text as a regular expression"));
    auto *central = new QWidget(this);
    auto *col = new QVBoxLayout(central);
    col->setContentsMargins(0, 0, 0, 0);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(4, 4, 4, 0);
    row->addWidget(search_, 1); row->addWidget(regex_);
    col->addLayout(row); col->addWidget(view_, 1);
    setCentralWidget(central);
    connect(search_, &QLineEdit::textChanged, this, [this] { applySearch(); });
    connect(regex_, &QToolButton::toggled, this, [this] { applySearch(); });
    status_ = new QLabel(this);
    statusBar()->addWidget(status_, 1);

    auto make = [this](const QString &text, void (MainWindow::*slot)(), QKeySequence ks = QKeySequence()) {
        QAction *a = new QAction(text, this); if (!ks.isEmpty()) a->setShortcut(ks);
        connect(a, &QAction::triggered, this, slot); return a;
    };
    QAction *actNew = make(tr("&New…"), &MainWindow::newDialog, QKeySequence::New);
    QAction *actOpen = make(tr("&Open…"), &MainWindow::openDialog, QKeySequence::Open);
    actSave_ = new QAction(tr("&Save"), this); actSave_->setShortcut(QKeySequence::Save);
    connect(actSave_, &QAction::triggered, this, [this] { save(); });
    actSaveAs_ = new QAction(tr("Save &As…"), this); actSaveAs_->setShortcut(QKeySequence::SaveAs);
    connect(actSaveAs_, &QAction::triggered, this, [this] { saveAs(); });
    actSaveInPlace_ = new QAction(tr("Save in place"), this);
    connect(actSaveInPlace_, &QAction::triggered, this, [this] { setSaveMode(PSARC_SAVE_IN_PLACE); saveInPlace(); });
    actSaveBuild_ = new QAction(tr("Save to default build folder"), this);
    connect(actSaveBuild_, &QAction::triggered, this, [this] { setSaveMode(PSARC_SAVE_BUILD_DIR); saveToBuildFolder(); });
    actNewFromFolder_ = make(tr("New from &folder…"), &MainWindow::newFromFolderDialog);
    actAddFiles_ = make(tr("Add &files…"), &MainWindow::addFiles);
    actAddFolder_ = make(tr("Add f&older…"), &MainWindow::addFolder);
    actRemove_ = make(tr("&Remove"), &MainWindow::removeSelected, QKeySequence::Delete);
    actReplace_ = make(tr("Re&place with file…"), &MainWindow::replaceSelected);
    actExtractSel_ = make(tr("Extract &selected…"), &MainWindow::extractSelected);
    actExtractAll_ = make(tr("Extract &all…"), &MainWindow::extractAll);
    QAction *actQuit = new QAction(tr("&Quit"), this); actQuit->setShortcut(QKeySequence::Quit); connect(actQuit, &QAction::triggered, this, &QWidget::close);
    Q_UNUSED(actQuit);
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addActions({actNew, actNewFromFolder_, actOpen, actSave_, actSaveInPlace_, actSaveBuild_, actSaveAs_});
    file->addSeparator(); file->addActions({actExtractSel_, actExtractAll_});
    file->addSeparator(); file->addAction(actQuit);
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    edit->addActions({actAddFiles_, actAddFolder_, actReplace_, actRemove_});
    edit->addSeparator(); edit->addAction(make(tr("&Preferences…"), &MainWindow::editPreferences));
    QToolBar *tb = addToolBar(tr("Archive")); tb->setMovable(false);
    tb->addActions({actNew, actOpen});
    {   /* split button: the main part runs the remembered save mode, the arrow offers both */
        auto *btn = new QToolButton(this);
        btn->setDefaultAction(actSave_);
        btn->setPopupMode(QToolButton::MenuButtonPopup);
        auto *menu = new QMenu(btn); menu->addActions({actSaveInPlace_, actSaveBuild_});
        btn->setMenu(menu);
        tb->addWidget(btn);
    }
    tb->addSeparator(); tb->addActions({actAddFiles_, actAddFolder_, actReplace_, actRemove_});

    { psarc_settings s; psarc_settings_load(&s); saveMode_ = s.save_mode; }
    connect(view_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { updateActions(); });
    connect(view_, &QWidget::customContextMenuRequested, this, &MainWindow::showContextMenu);
    connect(model_, &ArchiveModel::aboutToRebuild, this, [this] { captureExpansion(); });
    connect(model_, &ArchiveModel::pathRenamed, this, [this](const QString &from, const QString &to) {
        QSet<QString> moved;                                          /* an open folder stays open under its new name */
        for (const QString &e : std::as_const(expanded_)) {
            if (e == from) moved.insert(to);
            else if (e.startsWith(from + "/")) moved.insert(to + e.mid(from.size()));
            else moved.insert(e);
        }
        expanded_ = moved;
    });
    connect(model_, &ArchiveModel::edited, this, [this] { reapplyExpansion(); updateTitle(); updateStatus(); updateActions(); });
    connect(model_, &ArchiveModel::editFailed, this, [this](const QString &m) { Logger::instance().error("edit failed: " + m); QMessageBox::warning(this, tr("Edit failed"), m); });
    updateTitle(); updateStatus(); updateActions();
}

MainWindow::~MainWindow() { model_->load(nullptr); if (p_) psarc_close(p_); }

void MainWindow::closeArchive() {
    model_->load(nullptr);
    if (p_) { psarc_close(p_); p_ = nullptr; }
    path_.clear();
}

bool MainWindow::maybeSave() {
    if (!model_->isModified()) return true;
    auto r = QMessageBox::question(this, tr("Unsaved changes"), tr("Save your changes to the archive first?"),
                                   QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Cancel) return false;
    if (r == QMessageBox::Discard) return true;
    save();
    return !model_->isModified();
}

int MainWindow::runTask(const QString &title, std::function<psarc_err(psarc_progress_fn, void *)> task, QString *message) {
    return ProgressDialog::run(this, title, std::move(task), message);
}

void MainWindow::closeEvent(QCloseEvent *e) {
    if (ProgressDialog::busy() || !maybeSave()) e->ignore(); else e->accept();   /* never free the archive under a running worker */
}

bool MainWindow::openArchive(const QString &path) {
    if (!maybeSave()) return false;
    psarc_t *np = nullptr;
    psarc_err e = psarc_open(QDir::toNativeSeparators(path).toUtf8().constData(), &np);
    if (e != PSARC_OK) {
        Logger::instance().error(QString("open failed: %1: %2").arg(path, libraryMessage(e)));
        QMessageBox::warning(this, tr("Open"), tr("Cannot open %1:\n%2").arg(path, libraryMessage(e))); return false;
    }
    closeArchive();
    p_ = np; path_ = path;
    model_->load(p_);
    { psarc_settings s; psarc_settings_load(&s); restoreExpansion(); }
    Logger::instance().info(QString("opened %1 (%2 entries)").arg(path).arg(psarc_entry_count(p_)));
    updateTitle(); updateStatus(); updateActions();
    return true;
}

bool MainWindow::newArchive(const psarc_create_options &o) {
    if (!maybeSave()) return false;
    psarc_t *np = nullptr;
    psarc_err e = psarc_new(&o, &np);
    if (e != PSARC_OK) { QMessageBox::warning(this, tr("New archive"), libraryMessage(e)); return false; }
    closeArchive();
    p_ = np;
    model_->load(p_);
    updateTitle(); updateStatus(); updateActions();
    return true;
}

void MainWindow::updateTitle() {
    QString name = p_ ? (path_.isEmpty() ? tr("untitled") : QFileInfo(path_).fileName()) : QString();
    if (model_->isModified()) name += "*";
    setWindowTitle(name.isEmpty() ? QString("PSARCinator") : name + " - PSARCinator");
}

void MainWindow::updateStatus() {
    if (!p_) { status_->setText(tr("No archive open")); return; }
    psarc_info i; psarc_get_info(p_, &i);
    QString t = tr("v%1.%2, %3, flags %4, block %5, %6 entries")
        .arg(i.version_major).arg(i.version_minor).arg(i.comp == PSARC_COMP_ZLIB ? "zlib" : "lzma")
        .arg(i.flags).arg(i.block_size).arg(psarc_entry_count(p_));
    if (i.unverified) t += tr("  - warning: unverified settings");
    status_->setText(t);
}

void MainWindow::updateActions() {
    bool open = p_ != nullptr, sel = open && view_->selectionModel()->hasSelection();
    actSave_->setEnabled(open && (model_->isModified() || path_.isEmpty()));
    actSaveInPlace_->setEnabled(open);
    psarc_settings st; psarc_settings_load(&st);
    actSaveBuild_->setEnabled(open && st.build_dir[0]);          // needs a default build folder
    actSave_->setToolTip(saveMode_ == PSARC_SAVE_BUILD_DIR ? tr("Save to the default build folder") : tr("Save in place"));
    actSaveAs_->setEnabled(open);
    actAddFiles_->setEnabled(open); actAddFolder_->setEnabled(open);
    actRemove_->setEnabled(sel); actExtractSel_->setEnabled(sel);
    actExtractAll_->setEnabled(open);
    actReplace_->setEnabled(sel && model_->entriesFor(selectedSource()).size() == 1);
}

void MainWindow::showContextMenu(const QPoint &pos) {
    QMenu m(this);
    m.addActions({actAddFiles_, actAddFolder_, actReplace_, actRemove_});
    m.addSeparator(); m.addAction(actExtractSel_);
    m.exec(view_->viewport()->mapToGlobal(pos));
}

void MainWindow::openDialog() {
    QString f = QFileDialog::getOpenFileName(this, tr("Open archive"), QString(), tr("PSARC archives (*.psarc);;All files (*)"));
    if (!f.isEmpty()) openArchive(f);
}

void MainWindow::newDialog() {
    CreateDialog d(this);
    if (d.exec() == QDialog::Accepted) newArchive(d.options());
}

bool MainWindow::saveTo(const QString &dest) {
    if (!p_) return false;
    bool inPlace = dest.isEmpty() || (!path_.isEmpty() && QFileInfo(dest).absoluteFilePath() == QFileInfo(path_).absoluteFilePath());
    QByteArray d = QDir::toNativeSeparators(dest).toUtf8();
    QString msg;
    Logger::instance().info(QString("saving %1").arg(inPlace ? path_ : dest));
    int e = runTask(tr("Saving"), [&](psarc_progress_fn cb, void *ud) {
        return psarc_save(p_, inPlace ? nullptr : d.constData(), cb, ud);
    }, &msg);
    if (e == PSARC_E_CANCELLED) { statusBar()->showMessage(tr("Save cancelled; the original is unchanged"), 6000); return false; }
    if (e != PSARC_OK) Logger::instance().error(QString("save failed: %1").arg(msg));
    else Logger::instance().info("save finished");
    if (e == PSARC_E_REOPEN) {                     /* the file was written correctly; only our handle was lost, so load it again */
        const QString target = inPlace ? path_ : dest;
        Logger::instance().warn("save written but handle lost; reopening " + target);
        closeArchive();
        bool ok = openArchive(target);
        updateTitle(); updateStatus(); updateActions();
        if (ok) statusBar()->showMessage(tr("Saved %1 (reloaded)").arg(QFileInfo(target).fileName()), 6000);
        return ok;
    }
    if (e != PSARC_OK) { QMessageBox::warning(this, tr("Save failed"), tr("%1\nThe original archive is unchanged.").arg(msg)); return false; }
    if (!inPlace) path_ = dest;
    model_->rebuild();
    reapplyExpansion();
    updateTitle(); updateStatus(); updateActions();
    statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(path_).fileName()), 6000);
    return true;
}

bool MainWindow::save() {
    if (!p_) return false;
    return saveMode_ == PSARC_SAVE_BUILD_DIR ? saveToBuildFolder() : saveInPlace();
}

bool MainWindow::saveInPlace() {
    if (!p_) return false;
    return path_.isEmpty() ? saveAs() : saveTo(path_);       // a new archive has no file yet: always ask where
}

/* Writes <default build folder>/<archive file name>. A new archive without a name goes through Save As instead. */
bool MainWindow::saveToBuildFolder() {
    if (!p_) return false;
    psarc_settings s; psarc_settings_load(&s);
    if (!s.build_dir[0]) { QMessageBox::information(this, tr("Save"), tr("Set a default build folder in Edit > Preferences first.")); return false; }
    if (path_.isEmpty()) return saveAs();
    const QString dir = QString::fromUtf8(s.build_dir);
    if (!QDir().mkpath(dir)) { QMessageBox::warning(this, tr("Save failed"), tr("Cannot create the build folder %1").arg(dir)); return false; }
    const QString dest = QDir(dir).filePath(QFileInfo(path_).fileName());
    if (QFileInfo::exists(dest) && QFileInfo(dest).absoluteFilePath() != QFileInfo(path_).absoluteFilePath()) {
        const QString q = tr("%1 already exists. Overwrite it?").arg(dest);
        bool yes = hooks_.question ? hooks_.question(tr("Overwrite?"), q)
                                   : QMessageBox::question(this, tr("Overwrite?"), q) == QMessageBox::Yes;
        if (!yes) return false;
    }
    return saveTo(dest);
}

bool MainWindow::saveAs() {
    if (!p_) return false;
    QString start = defaultBuildDir() + "/" + (path_.isEmpty() ? QString("new.psarc") : QFileInfo(path_).fileName());
    QString f = hooks_.saveFile ? hooks_.saveFile(tr("Save archive as"), start)
                                : QFileDialog::getSaveFileName(this, tr("Save archive as"), start, tr("PSARC archives (*.psarc);;All files (*)"));
    return !f.isEmpty() && saveTo(f);
}

QString MainWindow::dropTarget() const {
    QModelIndexList sel = selectedSource();
    return sel.isEmpty() ? QString("/") : model_->dirPathFor(sel.first());
}

QString MainWindow::statusText() const { return status_->text(); }

bool MainWindow::newFromFolder(const QString &dir, const psarc_create_options &o) {
    if (!maybeSave()) return false;
    psarc_t *np = nullptr;
    psarc_err e = psarc_new(&o, &np);
    if (e == PSARC_OK) e = psarc_add_tree(np, "/", QDir::toNativeSeparators(dir).toUtf8().constData(), nullptr);
    if (e != PSARC_OK) {
        QString msg = libraryMessage(e); if (np) psarc_close(np);
        Logger::instance().error("new from folder failed: " + msg);
        QMessageBox::warning(this, tr("New from folder"), msg); return false;
    }
    closeArchive();
    p_ = np;
    model_->load(p_);
    { psarc_settings s; psarc_settings_load(&s); restoreExpansion(); }
    Logger::instance().info(QString("new archive from folder %1 (%2 entries)").arg(dir).arg(psarc_entry_count(p_)));
    updateTitle(); updateStatus(); updateActions();
    return true;
}

void MainWindow::newFromFolderDialog() {
    QString d = hooks_.openDirectory ? hooks_.openDirectory(tr("Folder to pack")) : QFileDialog::getExistingDirectory(this, tr("Folder to pack"));
    if (d.isEmpty()) return;
    CreateDialog cd(this);
    if (cd.exec() == QDialog::Accepted) newFromFolder(d, cd.options());
}

void MainWindow::addFiles() {
    QStringList f = QFileDialog::getOpenFileNames(this, tr("Add files"));
    if (!f.isEmpty()) model_->addPaths(f, dropTarget());
}

void MainWindow::addFolder() {
    QString d = QFileDialog::getExistingDirectory(this, tr("Add folder"));
    if (!d.isEmpty()) model_->addPaths({d}, dropTarget());
}

void MainWindow::removeSelected() {
    QModelIndexList sel = selectedSource();
    int n = model_->entriesFor(sel).size();
    if (!n) return;
    if (QMessageBox::question(this, tr("Remove"), tr("Remove %n file(s) from the archive?", "", n)) != QMessageBox::Yes) return;
    model_->removeSelection(sel);
}

void MainWindow::replaceSelected() {
    QStringList paths = model_->pathsFor(selectedSource());
    if (paths.size() != 1) return;
    QString f = QFileDialog::getOpenFileName(this, tr("Replace %1 with…").arg(paths[0]));
    if (!f.isEmpty()) model_->replaceEntry(paths[0], f);
}

void MainWindow::extractIndices(const QList<qulonglong> &idx, const QString &what) {
    QString start = path_.isEmpty() ? QDir::currentPath() : defaultExtractDir(path_);
    QString title = tr("Extract %1 to…").arg(what);
    QString dir = hooks_.openDirectory ? hooks_.openDirectory(title)
        : QFileDialog::getExistingDirectory(this, title, QFileInfo(start).exists() ? start : QFileInfo(start).absolutePath());
    if (dir.isEmpty()) return;
    QDir().mkpath(dir);
    std::vector<size_t> v; v.reserve(size_t(idx.size()));
    for (auto k : idx) v.push_back(size_t(k));
    QString msg;
    QByteArray d = QDir::toNativeSeparators(dir).toUtf8();
    Logger::instance().info(QString("extracting %1 file(s) to %2").arg(v.size()).arg(dir));
    int e = runTask(tr("Extracting"), [&](psarc_progress_fn cb, void *ud) {
        return psarc_extract_entries(p_, v.data(), v.size(), d.constData(), cb, ud);
    }, &msg);
    if (e == PSARC_E_CANCELLED) { Logger::instance().warn("extraction cancelled"); statusBar()->showMessage(tr("Extraction cancelled"), 5000); }
    else if (e != PSARC_OK) { Logger::instance().error(QString("extract failed: %1").arg(msg)); QMessageBox::warning(this, tr("Extract"), msg); }
    else statusBar()->showMessage(tr("Extracted %1 file(s) to %2").arg(v.size()).arg(dir), 8000);
}

void MainWindow::extractSelected() {
    if (!p_) return;
    QList<qulonglong> idx = model_->entriesFor(selectedSource());
    if (!idx.isEmpty()) extractIndices(idx, tr("selection"));
}

void MainWindow::extractAll() {
    if (!p_) return;
    QList<qulonglong> idx;
    for (size_t i = 0; i < psarc_entry_count(p_); i++) idx << qulonglong(i);
    extractIndices(idx, tr("all files"));
}

QModelIndexList MainWindow::selectedSource() const {
    QModelIndexList out;
    for (const QModelIndex &i : view_->selectionModel()->selectedRows(0)) out << proxy_->mapToSource(i);
    return out;
}

void MainWindow::captureExpansion() {
    expanded_.clear();
    std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &par) {
        QAbstractItemModel *vm = view_->model();
        for (int r = 0; r < vm->rowCount(par); r++) {
            QModelIndex i = vm->index(r, 0, par);
            if (!vm->hasChildren(i)) continue;
            if (view_->isExpanded(i)) expanded_.insert(i.data(ArchiveModel::PathRole).toString());
            walk(i);
        }
    };
    walk({});
}

void MainWindow::reapplyExpansion() {
    if (proxy_->active()) { view_->expandAll(); return; }
    std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &par) {
        QAbstractItemModel *vm = view_->model();
        for (int r = 0; r < vm->rowCount(par); r++) {
            QModelIndex i = vm->index(r, 0, par);
            if (!vm->hasChildren(i)) continue;
            if (expanded_.contains(i.data(ArchiveModel::PathRole).toString())) { view_->expand(i); walk(i); }
        }
    };
    walk({});
}

void MainWindow::restoreExpansion() {
    if (proxy_->active()) { view_->expandAll(); return; }          /* every match must be visible */
    psarc_settings s; psarc_settings_load(&s);
    applyExpandLevels(view_, s.expand_levels);
}

void MainWindow::applySearch() {
    proxy_->setPattern(search_->text(), regex_->isChecked());
    /* red border flags a regex that does not compile (everything stays visible meanwhile) */
    search_->setStyleSheet(proxy_->patternValid() ? QString() : QStringLiteral("QLineEdit { border: 1px solid red; }"));
    restoreExpansion();
    updateActions();
}

void MainWindow::applySettings() {
    psarc_settings s; psarc_settings_load(&s);
    model_->setSizeUnits(s.size_units);
    saveMode_ = s.save_mode;
    updateActions();
}

void MainWindow::setSaveMode(int mode) {
    saveMode_ = mode == PSARC_SAVE_BUILD_DIR ? PSARC_SAVE_BUILD_DIR : PSARC_SAVE_IN_PLACE;
    psarc_settings s; psarc_settings_load(&s);            // load first: only save_mode changes
    s.save_mode = psarc_save_mode(saveMode_);
    if (psarc_settings_save(&s) != PSARC_OK) Logger::instance().warn("could not remember the save mode");
    updateActions();
}

void MainWindow::editPreferences() {
    if (PrefsDialog(this).exec() == QDialog::Accepted) applySettings();
}
