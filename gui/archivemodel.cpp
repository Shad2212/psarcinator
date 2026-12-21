/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "archivemodel.h"
#include "sizeformat.h"
#include "logger.h"
#include <QCollator>
#include <algorithm>
#include <map>
#include <QCoreApplication>
#include <QDirIterator>
#include <QPointer>
#include <functional>
#include <QFileInfo>
#include <QMimeData>
#include <QUrl>
#include <QWidget>
#include "guiutil.h"
#include "progressdialog.h"

struct ArchiveModel::Node {
    QString name, path;               /* path: archive path, "/dir" for directories */
    bool isDir = false;
    quint64 size = 0;
    int store = 0, shared = 0, modified = 0;
    qulonglong entry = 0;
    Node *parent = nullptr;
    std::vector<std::unique_ptr<Node>> kids;
    std::map<QString, Node *> dirs;
    int row() const {
        if (!parent) return 0;
        for (size_t i = 0; i < parent->kids.size(); i++) if (parent->kids[i].get() == this) return int(i);
        return 0;
    }
};

ArchiveModel::ArchiveModel(QObject *parent) : QAbstractItemModel(parent), root_(new Node) { root_->isDir = true; root_->path = "/"; }
ArchiveModel::~ArchiveModel() = default;

void ArchiveModel::load(psarc_t *p) { p_ = p; rebuild(); }


/* Rebuilds the folder tree from the handle's entries (folders first, natural order). Views are reset, so the
   window saves and restores its expansion around this call (see aboutToRebuild). */
void ArchiveModel::rebuild() {
    emit aboutToRebuild();
    beginResetModel();
    root_.reset(new Node); root_->isDir = true; root_->path = "/";
    if (p_) {
        size_t n = psarc_entry_count(p_);
        for (size_t i = 0; i < n; i++) {
            psarc_entry_info en;
            if (psarc_entry_get(p_, i, &en) != PSARC_OK) continue;
            QString full = QString::fromUtf8(en.path);
            QStringList parts = full.split('/', Qt::SkipEmptyParts);
            if (parts.isEmpty()) continue;
            Node *cur = root_.get(); QString acc;
            for (int k = 0; k + 1 < parts.size(); k++) {
                acc += "/" + parts[k];
                auto it = cur->dirs.find(parts[k]);
                if (it == cur->dirs.end()) {
                    auto d = std::make_unique<Node>(); d->name = parts[k]; d->path = acc; d->isDir = true; d->parent = cur;
                    it = cur->dirs.emplace(parts[k], d.get()).first;
                    cur->kids.push_back(std::move(d));
                }
                cur = it->second;
            }
            auto f = std::make_unique<Node>();
            f->name = parts.last(); f->path = full; f->size = en.size; f->store = en.store; f->shared = en.shared;
            f->modified = en.modified; f->entry = i; f->parent = cur;
            cur->kids.push_back(std::move(f));
        }
        QCollator col; col.setCaseSensitivity(Qt::CaseInsensitive); col.setNumericMode(true);
        std::vector<Node *> stack{root_.get()};
        while (!stack.empty()) {
            Node *x = stack.back(); stack.pop_back();
            std::stable_sort(x->kids.begin(), x->kids.end(), [&](const std::unique_ptr<Node> &a, const std::unique_ptr<Node> &b) {
                if (a->isDir != b->isDir) return a->isDir;
                return col.compare(a->name, b->name) < 0;
            });
            for (auto &k : x->kids) if (k->isDir) stack.push_back(k.get());
        }
    }
    endResetModel();
}

ArchiveModel::Node *ArchiveModel::node(const QModelIndex &i) const {
    return i.isValid() ? static_cast<Node *>(i.internalPointer()) : root_.get();
}

QModelIndex ArchiveModel::index(int row, int column, const QModelIndex &parent) const {
    Node *pn = node(parent);
    if (row < 0 || column < 0 || column >= 3 || row >= int(pn->kids.size())) return {};
    return createIndex(row, column, pn->kids[size_t(row)].get());
}

QModelIndex ArchiveModel::parent(const QModelIndex &i) const {
    if (!i.isValid()) return {};
    Node *par = node(i)->parent;
    if (!par || par == root_.get()) return {};
    return createIndex(par->row(), 0, par);
}

int ArchiveModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid() && parent.column() != 0) return 0;
    return int(node(parent)->kids.size());
}
int ArchiveModel::columnCount(const QModelIndex &) const { return 3; }

void ArchiveModel::setSizeUnits(psarc_size_units u) {
    if (u == units_) return;
    units_ = u;
    if (rowCount() > 0) emit layoutChanged();            /* every Size cell changes text */
}

QVariant ArchiveModel::data(const QModelIndex &i, int role) const {
    if (!i.isValid()) return {};
    const Node *n = node(i);
    switch (role) {
    case PathRole: return n->path;
    case IsDirRole: return n->isDir;
    case EntryIndexRole: return n->entry;
    case Qt::EditRole:
        return i.column() == 0 ? QVariant(n->name) : QVariant();
    case Qt::DisplayRole:
        if (i.column() == 0) return n->name;
        if (n->isDir) return {};
        if (i.column() == 1) return formatSize(n->size, units_);
        {
            static const char *st[] = {"empty", "raw", "compressed", "mixed"};
            QString s = n->modified ? QObject::tr("new (on disk)") : QString(st[n->store]);
            return s;
        }
    case Qt::TextAlignmentRole:
        if (i.column() == 1) return int(Qt::AlignRight | Qt::AlignVCenter);
        break;
    case Qt::ToolTipRole:
        if (i.column() == 0) return n->path + (n->shared ? QObject::tr("\nData shared with another entry") : QString());
        break;
    }
    return {};
}

QVariant ArchiveModel::headerData(int s, Qt::Orientation o, int role) const {
    if (o != Qt::Horizontal || role != Qt::DisplayRole) return {};
    static const char *h[] = {"Name", "Size", "Store"};
    return s >= 0 && s < 3 ? QObject::tr(h[s]) : QVariant();
}

Qt::ItemFlags ArchiveModel::flags(const QModelIndex &i) const {
    if (!i.isValid()) return p_ ? Qt::ItemIsDropEnabled : Qt::NoItemFlags;
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
    if (i.column() == 0) f |= Qt::ItemIsDropEnabled | Qt::ItemIsEditable;      /* dropping on a file adds beside it; F2 renames */
    return f;
}

bool ArchiveModel::isModified() const { return p_ && psarc_is_modified(p_); }

int ArchiveModel::removeSelection(const QModelIndexList &sel) {
    if (!p_) return 0;
    int removed = 0; lastError_.clear();
    for (const QString &path : pathsFor(sel)) {
        size_t n = 0;
        psarc_err e = psarc_remove(p_, path.toUtf8().constData(), &n);
        if (e == PSARC_OK) { removed += int(n); Logger::instance().trace("removed " + path); }
        else if (e != PSARC_E_NOTFOUND) { lastError_ = libraryMessage(e); emit editFailed(lastError_); break; }   /* NOTFOUND: a duplicate path already removed */
    }
    if (removed) { Logger::instance().info(QString("removed %1 entr%2").arg(removed).arg(removed == 1 ? "y" : "ies")); rebuild(); emit edited(); }
    return removed;
}

bool ArchiveModel::replaceEntry(const QString &archivePath, const QString &diskFile) {
    if (!p_) return false;
    size_t n = 0; lastError_.clear();
    psarc_err e = psarc_replace(p_, archivePath.toUtf8().constData(), diskFile.toUtf8().constData(), &n);
    if (e != PSARC_OK) { lastError_ = libraryMessage(e); emit editFailed(lastError_); return false; }
    Logger::instance().info("replaced " + archivePath + " with " + diskFile);
    rebuild(); emit edited();
    return true;
}

/* Adds files and folders under archiveDir; an existing path is replaced only if the prompter agrees. */
bool ArchiveModel::addPaths(const QStringList &diskPaths, const QString &archiveDir) {
    if (!p_) return false;
    lastError_.clear();
    QString base = archiveDir.isEmpty() ? QString("/") : archiveDir;
    if (!base.endsWith('/')) base += '/';
    QList<QPair<QString, QString>> items;               /* archive path, disk path */
    for (const QString &d : diskPaths) {
        QFileInfo fi(d);
        if (fi.isDir()) {
            QDir root(d); QString top = fi.fileName();
            QDirIterator it(d, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext()) { it.next(); items << qMakePair(base + top + "/" + root.relativeFilePath(it.filePath()), it.filePath()); }
        } else if (fi.isFile()) items << qMakePair(base + fi.fileName(), d);
    }
    bool changed = false, ok = true; int added = 0;
    for (const auto &it : items) {
        QByteArray arc = it.first.toUtf8(), disk = it.second.toUtf8();
        psarc_err e;
        if (psarc_find(p_, arc.constData(), nullptr, 0) > 0) {
            if (!prompter_ || !prompter_->confirmReplace(it.first)) continue;
            size_t n = 0; e = psarc_replace(p_, arc.constData(), disk.constData(), &n);
        } else e = psarc_add_file(p_, arc.constData(), disk.constData());
        if (e != PSARC_OK) { lastError_ = libraryMessage(e); ok = false; break; }
        changed = true; added++;
        Logger::instance().trace("added " + it.first + " <- " + it.second);
    }
    if (changed) { Logger::instance().info(QString("added/replaced %1 file(s)").arg(added)); rebuild(); emit edited(); }
    if (!ok) emit editFailed(lastError_);
    return ok;
}

/* True if any URL points into the temporary folder of our own drag-out (dropping those back would make an entry
   depend on a file that is deleted at the next completed drag). */
static bool fromOwnDragDir(const QMimeData *d, const QString &dragDir) {
    if (dragDir.isEmpty()) return false;
    const QString root = QDir::cleanPath(dragDir) + "/";
    for (const QUrl &u : d->urls())
        if (u.isLocalFile() && (QDir::cleanPath(u.toLocalFile()) + "/").startsWith(root)) return true;
    return false;
}

/* Identifies this model instance in a drag (process id + address) so a drop can tell "my own tree" from another
   window or process that also speaks the internal type. */
QByteArray ArchiveModel::ownerTag() const {
    return QByteArray::number(QCoreApplication::applicationPid()) + ":" + QByteArray::number(quintptr(this));
}

static const char kOwnerMime[] = "application/x-psarcinator-owner";

/* "\" -> "/" and "." / empty segments dropped: exactly what extraction writes under the destination folder. */
static QString writtenRelativePath(const QString &archivePath) {
    QString p = archivePath; p.replace('\\', '/');
    QStringList keep;
    for (const QString &s : p.split('/', Qt::SkipEmptyParts)) if (s != ".") keep << s;
    return keep.join('/');
}

/* QMimeData whose file URLs are produced on first request, so a drag that stays inside the tree (or is dropped on
   something that never asks) extracts nothing. */
class LazyUrlMimeData : public QMimeData {
public:
    using Extractor = std::function<QList<QUrl>()>;           /* empty = failed or cancelled */
    explicit LazyUrlMimeData(Extractor f) : extract_(std::move(f)) {}
    QStringList formats() const override {
        QStringList l = QMimeData::formats();
        if (!l.contains(kUri)) l << kUri;
        return l;
    }
    bool hasFormat(const QString &m) const override { return m == kUri || QMimeData::hasFormat(m); }
protected:
    QVariant retrieveData(const QString &mime, QMetaType type) const override {
        if (mime == kUri && !tried_) {
            tried_ = true;
            QList<QUrl> u = extract_();
            if (!u.isEmpty()) const_cast<LazyUrlMimeData *>(this)->setUrls(u);
        }
        return QMimeData::retrieveData(mime, type);
    }
private:
    static inline const QString kUri = QStringLiteral("text/uri-list");
    Extractor extract_;
    mutable bool tried_ = false;
};

/* An internal drag is ours when the owner tag matches; the dragged paths come from the internal type. */
static QStringList internalPaths(const QMimeData *d, const QByteArray &tag, bool *foreign) {
    *foreign = false;
    if (!d->hasFormat(ArchiveModel::kInternalMime)) return {};
    if (d->data(kOwnerMime) != tag) { *foreign = true; return {}; }
    return QString::fromUtf8(d->data(ArchiveModel::kInternalMime)).split('\n', Qt::SkipEmptyParts);
}

/* True when target is the folder itself or lies inside it (component boundary), so it cannot receive it. */
static bool insideOrSame(const QString &target, const QString &path) {
    return target == path || target.startsWith(path + "/");
}

static QString parentOf(const QString &path) {
    int k = path.lastIndexOf('/');
    return k <= 0 ? QString("/") : path.left(k);
}

bool ArchiveModel::canDropMimeData(const QMimeData *d, Qt::DropAction, int, int, const QModelIndex &parent) const {
    if (!p_ || !d) return false;
    bool foreign = false;
    QStringList own = internalPaths(d, ownerTag(), &foreign);
    if (foreign) return false;                         /* another window's drag: its files would live in its temp folder */
    if (d->hasFormat(kInternalMime)) {                 /* never touch urls() here: it would extract during drag-over */
        const QString target = dirPathFor(parent);
        bool anyMoves = false;
        for (const QString &s : own) {
            if (insideOrSame(target, s)) return false;
            if (parentOf(s) != target) anyMoves = true;
        }
        return anyMoves;
    }
    return d->hasUrls() && !fromOwnDragDir(d, dragDirPath());
}

bool ArchiveModel::dropMimeData(const QMimeData *d, Qt::DropAction action, int, int, const QModelIndex &parent) {
    if (!canDropMimeData(d, action, -1, -1, parent)) return false;
    if (d->hasFormat(kInternalMime)) {
        bool foreign;
        if (action != Qt::MoveAction) return false;    /* copying inside one archive is not offered */
        return moveEntries(internalPaths(d, ownerTag(), &foreign), dirPathFor(parent));
    }
    QStringList paths;
    for (const QUrl &u : d->urls()) if (u.isLocalFile()) paths << u.toLocalFile();
    if (paths.isEmpty()) return false;
    return addPaths(paths, dirPathFor(parent));
}

/* Starts a drag. Nothing is extracted here: the returned mime data carries the internal path list and extracts
   to a temp folder only when a target asks for text/uri-list. */
QMimeData *ArchiveModel::mimeData(const QModelIndexList &sel) const {
    QModelIndexList col0;
    for (const QModelIndex &i : sel) if (i.column() == 0) col0 << i;
    QList<qulonglong> idx = entriesFor(col0);
    if (!p_ || idx.isEmpty()) return nullptr;
    quint64 bytes = 0;
    for (auto k : idx) { psarc_entry_info en; if (psarc_entry_get(p_, size_t(k), &en) == PSARC_OK) bytes += en.size; }
    /* one item per top-level selected node: a folder is dragged as the folder, not as its files */
    QSet<QString> selectedPaths;
    for (const QModelIndex &i : col0) selectedPaths.insert(node(i)->path);
    QStringList top;
    for (const QModelIndex &i : col0) {
        bool covered = false;
        for (QModelIndex a = i.parent(); a.isValid(); a = a.parent()) if (selectedPaths.contains(node(a)->path)) covered = true;
        if (!covered) top << node(i)->path;
    }
    QPointer<ArchiveModel> self(const_cast<ArchiveModel *>(this));
    std::vector<size_t> v; for (auto k : idx) v.push_back(size_t(k));
    auto extractor = [self, v, top, bytes]() -> QList<QUrl> {
        if (!self || !self->p_) return {};
        if (bytes > kLargeDragOut && (!self->prompter_ || !self->prompter_->confirmLargeDragOut(bytes))) return {};
        auto fresh = std::make_unique<QTemporaryDir>();           /* the previous drag's folder stays until this one completes */
        if (!fresh->isValid()) return {};
        QByteArray dest = fresh->path().toUtf8();
        QString msg;
        int e = ProgressDialog::run(self->dialogParent_, tr("Preparing files to drag"), [&](psarc_progress_fn cb, void *ud) {
            return psarc_extract_entries(self->p_, v.data(), v.size(), dest.constData(), cb, ud);
        }, &msg);
        if (e == PSARC_E_CANCELLED) return {};
        if (e != PSARC_OK) { Logger::instance().error("drag-out extract failed: " + msg); emit self->editFailed(tr("Cannot extract the selection for dragging:\n%1").arg(msg)); return {}; }
        QList<QUrl> urls;
        for (const QString &p : top) urls << QUrl::fromLocalFile(fresh->path() + "/" + writtenRelativePath(p));
        self->dragDir_ = std::move(fresh);
        Logger::instance().info(QString("drag-out extracted %1 file(s)").arg(v.size()));
        return urls;
    };
    auto *m = new LazyUrlMimeData(extractor);
    m->setData(kInternalMime, top.join('\n').toUtf8());
    m->setData(kOwnerMime, ownerTag());
    return m;
}

/* A name that is safe to use as one path component: not empty, no separators or line breaks, not "." or "..". */
static bool validName(const QString &n) {
    return !n.isEmpty() && n != "." && n != ".." && !n.contains('/') && !n.contains('\\') && !n.contains('\n') && !n.contains('\r');
}

bool ArchiveModel::setData(const QModelIndex &i, const QVariant &v, int role) {
    if (role != Qt::EditRole || !i.isValid() || i.column() != 0 || !p_) return false;
    const Node *n = node(i);
    const QString name = v.toString();
    if (!validName(name)) { lastError_ = tr("'%1' is not a valid name").arg(name); emit editFailed(lastError_); return false; }
    if (name == n->name) return true;
    const QString from = n->path, to = parentOf(from) + (parentOf(from) == "/" ? "" : "/") + name;
    size_t cnt = 0; lastError_.clear();
    psarc_err e = psarc_rename(p_, from.toUtf8().constData(), to.toUtf8().constData(), &cnt);
    if (e != PSARC_OK) { lastError_ = libraryMessage(e); emit editFailed(lastError_); return false; }
    Logger::instance().info("renamed " + from + " -> " + to);
    rebuild(); emit pathRenamed(from, to); emit edited();
    return true;
}

/* Moves paths under targetDir; if any rename fails the earlier ones are undone in reverse order. */
bool ArchiveModel::moveEntries(const QStringList &paths, const QString &targetDir) {
    if (!p_) return false;
    lastError_.clear();
    QString base = targetDir.isEmpty() ? QString("/") : targetDir;
    QList<QPair<QString, QString>> done;                 /* from, to of the moves made so far */
    bool ok = true;
    for (const QString &from : paths) {
        if (insideOrSame(base, from)) { lastError_ = tr("A folder cannot be moved into itself"); ok = false; break; }
        if (parentOf(from) == base) continue;            /* already there */
        QString name = from.mid(from.lastIndexOf('/') + 1);
        QString to = base + (base.endsWith('/') ? "" : "/") + name;
        size_t cnt = 0;
        psarc_err e = psarc_rename(p_, from.toUtf8().constData(), to.toUtf8().constData(), &cnt);
        if (e != PSARC_OK) { lastError_ = libraryMessage(e); ok = false; break; }
        done << qMakePair(from, to);
    }
    if (!ok) {                                           /* undo in reverse so the archive is as it was */
        for (int k = int(done.size()) - 1; k >= 0; k--) {
            size_t cnt = 0;
            psarc_rename(p_, done[k].second.toUtf8().constData(), done[k].first.toUtf8().constData(), &cnt);
        }
        if (!done.isEmpty()) rebuild();
        emit editFailed(lastError_);
        return false;
    }
    if (done.isEmpty()) return false;
    for (const auto &m : done) { Logger::instance().trace("moved " + m.first + " -> " + m.second); emit pathRenamed(m.first, m.second); }
    Logger::instance().info(QString("moved %1 item(s) to %2").arg(done.size()).arg(base));
    rebuild(); emit edited();
    return true;
}

void ArchiveModel::collect(const Node *n, QList<qulonglong> &idx, QStringList &paths) const {
    if (!n->isDir) { idx << n->entry; paths << n->path; return; }
    for (auto &k : n->kids) collect(k.get(), idx, paths);
}

QStringList ArchiveModel::pathsFor(const QModelIndexList &sel) const {
    QList<qulonglong> idx; QStringList paths;
    for (const QModelIndex &i : sel) if (i.isValid()) collect(node(i), idx, paths);
    QStringList out; QSet<qulonglong> seen; 
    for (int k = 0; k < idx.size(); k++) if (!seen.contains(idx[k])) { seen.insert(idx[k]); out << paths[k]; }
    return out;
}

QList<qulonglong> ArchiveModel::entriesFor(const QModelIndexList &sel) const {
    QList<qulonglong> idx; QStringList paths;
    for (const QModelIndex &i : sel) if (i.isValid()) collect(node(i), idx, paths);
    QList<qulonglong> out; QSet<qulonglong> seen;
    for (auto v : idx) if (!seen.contains(v)) { seen.insert(v); out << v; }
    return out;
}

QString ArchiveModel::dirPathFor(const QModelIndex &i) const {
    const Node *n = node(i);
    if (n->isDir) return n->path;
    return n->parent ? n->parent->path : QString("/");
}
