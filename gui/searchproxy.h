/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <QRegularExpression>
#include <QSortFilterProxyModel>

/* Filters the archive tree by full path, case-insensitively. A folder stays visible when any descendant matches
   (so matches are always reachable); an empty pattern shows everything. An invalid regular expression also shows
   everything and patternValid() reports false so the UI can flag it. */
class SearchProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit SearchProxy(QObject *parent = nullptr);
    void setPattern(const QString &text, bool regex);
    bool patternValid() const { return valid_; }
    bool active() const { return !text_.isEmpty() && valid_; }
    int matchCount() const { return matches_; }         /* files (not folders) whose path matches */
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
private:
    bool pathMatches(const QString &path) const;
    int countMatches(const QModelIndex &parent) const;
    QString text_;
    bool regex_ = false, valid_ = true;
    QRegularExpression re_;
    int matches_ = 0;
};
