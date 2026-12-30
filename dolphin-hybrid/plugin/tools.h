#pragma once
#include <QDir>
#include <QFileInfo>
#include <QMimeData>
#include <QRegularExpression>
#include <QUrl>
#include <QWidget>

// Non-virtual calls exported by the installed Dolphin 26.08.1 private library.
// Dolphin owns every view. Never construct or destroy one here.
class DolphinView {
public:
    QUrl url() const;
    bool isActive() const;
    bool selectionMode() const;
    int selectedItemsCount() const;
    QMimeData *selectionMimeData() const;
    void clearSelection();
    void selectItems(const QRegularExpression &, bool);
};

inline DolphinView *view(QWidget *widget)
{
    return reinterpret_cast<DolphinView *>(widget);
}

inline QStringList selected(QWidget *pane)
{
    std::unique_ptr<QMimeData> data(view(pane)->selectionMimeData());
    QStringList paths;
    if (data)
        for (const auto &url : data->urls())
            if (url.isLocalFile())
                paths << url.toLocalFile();
    return paths;
}

void preview(QWidget *parent, QStringList paths);
class QMenu;
class QMainWindow;
void addBrowsing(QMenu *menu, QMainWindow *window, const QString &root, const QStringList &files);
void batchRename(QWidget *window, const QStringList &paths);
void addConversions(QMenu *menu, QWidget *window, const QStringList &paths);
void addFileActions(QMenu *menu, QMainWindow *window, const QStringList &files);
