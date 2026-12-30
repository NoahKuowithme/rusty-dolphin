#pragma once
#include <QList>
#include "core.h"
#include <QStringList>
#include <atomic>
#include <memory>

enum class Task { Compare, Duplicates, Usage, Checksums, Search };
struct Row {
    QString path, status, other;
    qint64 size;
};
struct Report {
    QList<Row> rows;
    int unreadable = 0;
    std::shared_ptr<Index> pairs;
    QList<int> matching(const QString &query) const;
};
using Stop = std::shared_ptr<std::atomic_bool>;
Report analyze(Task task, const QStringList &roots, const Stop &stop);
class QWidget;
void showReport(QWidget *pane, Task task, QStringList roots, QWidget *other = nullptr);
