/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "searchproxy.h"
#include "archivemodel.h"

SearchProxy::SearchProxy(QObject *parent) : QSortFilterProxyModel(parent) {
    setRecursiveFilteringEnabled(true);                  /* keep a folder when one of its descendants is accepted */
}

void SearchProxy::setPattern(const QString &text, bool regex) {
    text_ = text; regex_ = regex; valid_ = true;
    if (regex && !text.isEmpty()) {
        re_ = QRegularExpression(text, QRegularExpression::CaseInsensitiveOption);
        valid_ = re_.isValid();
    }
    invalidateFilter();
    matches_ = 0;
    if (sourceModel()) matches_ = countMatches(QModelIndex());
}

bool SearchProxy::pathMatches(const QString &path) const {
    if (text_.isEmpty() || !valid_) return true;
    return regex_ ? re_.match(path).hasMatch() : path.contains(text_, Qt::CaseInsensitive);
}

bool SearchProxy::filterAcceptsRow(int row, const QModelIndex &parent) const {
    QModelIndex i = sourceModel()->index(row, 0, parent);
    return pathMatches(i.data(ArchiveModel::PathRole).toString());   /* descendants are handled by recursive filtering */
}

int SearchProxy::countMatches(const QModelIndex &parent) const {
    int n = 0;
    for (int r = 0; r < sourceModel()->rowCount(parent); r++) {
        QModelIndex i = sourceModel()->index(r, 0, parent);
        if (i.data(ArchiveModel::IsDirRole).toBool()) n += countMatches(i);
        else if (pathMatches(i.data(ArchiveModel::PathRole).toString())) n++;
    }
    return n;
}
