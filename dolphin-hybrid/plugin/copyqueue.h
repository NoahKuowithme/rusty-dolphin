#pragma once
#include <QStringList>
#include <functional>
class QMainWindow;

using CopyProgress = std::function<bool(qint64, qint64, const QString &)>;
QString copyPath(const QString &source, const QString &destination, const CopyProgress &progress);
void showCopyQueue(QMainWindow *window, const QStringList &files, const QString &suggestedFolder);
