/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QAbstractItemModel>
#include <QTemporaryDir>
#include <memory>
#include <vector>
extern "C" {
#include "psarc/psarc.h"
}

/* Questions the model must ask the user while editing; injectable so tests can answer without dialogs. */
class Prompter {
public:
    virtual ~Prompter() = default;
    virtual bool confirmReplace(const QString &archivePath) = 0;     /* path already exists in the archive */
    virtual bool confirmLargeDragOut(quint64 bytes) = 0;             /* selection exceeds the drag-out warning size */
};

/* Directory tree built from the archive's entry paths. Columns: Name, Size, Store. */
class ArchiveModel : public QAbstractItemModel {
    Q_OBJECT
public:
    enum Role { PathRole = Qt::UserRole + 1, IsDirRole, EntryIndexRole };
    explicit ArchiveModel(QObject *parent = nullptr);
    ~ArchiveModel() override;
    void load(psarc_t *p);          /* a null handle clears the tree */
    void setSizeUnits(psarc_size_units u);      /* how the Size column is written; default binary with SI symbols */
    psarc_size_units sizeUnits() const { return units_; }
    void rebuild();                 /* re-read the handle after edits or a save */
    /* Archive paths (as stored, e.g. "/dir/a.txt") of the selection, directories expanded to all descendant files, no duplicates. */
    QStringList pathsFor(const QModelIndexList &) const;
    /* Entry indices of the same set. */
    QList<qulonglong> entriesFor(const QModelIndexList &) const;
    /* Archive path of a directory node's prefix, e.g. "/dir" ("/" for the root). */
    QString dirPathFor(const QModelIndex &) const;

    /* ---- editing (in memory until the archive is saved) ---- */
    void setPrompter(Prompter *p) { prompter_ = p; }       /* not owned; null answers "no" to every question */
    void setDialogParent(QWidget *w) { dialogParent_ = w; }
    bool isModified() const;
    int removeSelection(const QModelIndexList &);          /* returns the number of entries removed */
    bool addPaths(const QStringList &diskPaths, const QString &archiveDir);   /* files and folders; asks before replacing */
    bool replaceEntry(const QString &archivePath, const QString &diskFile);
    QString lastError() const { return lastError_; }
    static constexpr quint64 kLargeDragOut = 1024ull * 1024 * 1024;

    /* Renames or moves entries inside the archive: each path (file or folder) goes under targetDir keeping its last
       name. All or nothing: on a failure the moves already made are undone and editFailed is emitted. */
    bool moveEntries(const QStringList &archivePaths, const QString &targetDir);
    /* Internal drags carry the dragged archive paths (newline separated) in this type plus an owner tag; files are
       only extracted when a drop target asks for text/uri-list. */
    static constexpr const char *kInternalMime = "application/x-psarcinator-paths";
    QString dragDirPath() const { return dragDir_ && dragDir_->isValid() ? dragDir_->path() : QString(); }   /* empty until a drag-out extracted */

    Qt::DropActions supportedDropActions() const override { return Qt::CopyAction | Qt::MoveAction; }
    Qt::DropActions supportedDragActions() const override { return Qt::CopyAction | Qt::MoveAction; }
    QStringList mimeTypes() const override { return {"text/uri-list", kInternalMime}; }
    bool setData(const QModelIndex &, const QVariant &, int role = Qt::EditRole) override;   /* column 0 rename */
    QMimeData *mimeData(const QModelIndexList &) const override;
    bool dropMimeData(const QMimeData *, Qt::DropAction, int row, int column, const QModelIndex &parent) override;
    bool canDropMimeData(const QMimeData *, Qt::DropAction, int, int, const QModelIndex &) const override;

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &) const override;
signals:
    void edited();                      /* the archive was changed in memory */
    void aboutToRebuild();              /* just before the tree is rebuilt: views can note their expansion */
    void pathRenamed(QString from, QString to);   /* before edited(): lets views carry expansion to the new name */
    void editFailed(QString message);
private:
    struct Node;
    Node *node(const QModelIndex &) const;
    void collect(const Node *, QList<qulonglong> &, QStringList &) const;
    psarc_t *p_ = nullptr;
    std::unique_ptr<Node> root_;
    Prompter *prompter_ = nullptr;
    QWidget *dialogParent_ = nullptr;
    QString lastError_;
    psarc_size_units units_ = PSARC_UNITS_SI_BINARY;
    mutable std::unique_ptr<QTemporaryDir> dragDir_;   /* the last completed drag-out; replaced only by the next completed one */
    QByteArray ownerTag() const;
};
