#pragma once
#include <QStringList>
#include <QMap>
class QWidget;

struct ArchiveContents {
    QStringList paths;
    QString error;
};

ArchiveContents readArchive(const QString &source);
QString saveArchive(const QString &source, const QString &output, const QStringList &original,
                    const QStringList &renamed, const QList<QPair<QString, QString>> &added);
void editArchive(QWidget *window, const QString &source);
