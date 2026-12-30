#include "tools.h"
#include "archiveedit.h"
#include <QApplication>
#include <QClipboard>
#include <QColumnView>
#include <QDockWidget>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileSystemModel>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QDateTime>
#include <QSortFilterProxyModel>
#include <QTreeView>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonArray>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <KFileMetaData/UserMetaData>

static void openTab(QTabWidget *tabs, QUrl first, QUrl second = {})
{
    QMetaObject::invokeMethod(tabs, "openNewActivatedTab", Q_ARG(QUrl, first), Q_ARG(QUrl, second));
}

class FileOrder : public QSortFilterProxyModel {
    QList<int> columns{0};
    QSet<int> descending;
    QFileSystemModel *files;

    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        const auto a = files->fileInfo(left);
        const auto b = files->fileInfo(right);
        if (a.isDir() != b.isDir())
            return a.isDir();
        for (int col : columns) {
            int diff;
            if (col == 1)
                diff = (a.size() > b.size()) - (a.size() < b.size());
            else if (col == 2)
                diff = a.suffix().compare(b.suffix(), Qt::CaseInsensitive);
            else if (col == 3)
                diff = (a.lastModified() > b.lastModified()) - (a.lastModified() < b.lastModified());
            else
                diff = QString::localeAwareCompare(a.fileName(), b.fileName());
            if (diff)
                return descending.contains(col) ? diff > 0 : diff < 0;
        }
        return a.fileName() < b.fileName();
    }

public:
    FileOrder(QFileSystemModel *model, QTreeView *tree) : QSortFilterProxyModel(tree), files(model)
    {
        setSourceModel(files);
        sort(0);
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        auto label = QSortFilterProxyModel::headerData(section, orientation, role);
        if (role == Qt::DisplayRole && orientation == Qt::Horizontal && columns.contains(section))
            return label.toString() + (descending.contains(section) ? " ↓" : " ↑") + QString::number(columns.indexOf(section) + 1);
        return label;
    }

    void orderBy(int column)
    {
        bool flip = columns.contains(column) && !descending.contains(column);
        if (!(QApplication::keyboardModifiers() & Qt::ShiftModifier)) {
            columns.clear();
            descending.clear();
        }
        if (!columns.contains(column))
            columns << column;
        if (flip)
            descending.insert(column);
        else
            descending.remove(column);
        invalidate();
        Q_EMIT headerDataChanged(Qt::Horizontal, 0, 3);
    }
};

static void sortedView(QMainWindow *window, QTabWidget *tabs, const QString &root)
{
    if (auto *old = window->findChild<QDockWidget *>("rfOrder"))
        old->close();
    auto *dock = new QDockWidget("多欄排序　按住 Shift 點欄名加入次要排序，再點一次切換方向", window);
    dock->setObjectName("rfOrder");
    dock->setAttribute(Qt::WA_DeleteOnClose);
    auto *tree = new QTreeView;
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setItemsExpandable(false);
    tree->setDragEnabled(true);
    tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    auto *model = new QFileSystemModel(tree);
    auto *proxy = new FileOrder(model, tree);
    tree->setModel(proxy);
    tree->setRootIndex(proxy->mapFromSource(model->setRootPath(root)));
    tree->setColumnWidth(0, 345);
    tree->header()->setSectionsClickable(true);
    QObject::connect(tree->header(), &QHeaderView::sectionClicked, proxy, &FileOrder::orderBy);
    QObject::connect(tree, &QTreeView::doubleClicked, tree, [=](const QModelIndex &item) {
        auto path = model->filePath(proxy->mapToSource(item));
        if (QFileInfo(path).isDir())
            openTab(tabs, QUrl::fromLocalFile(path));
        else
            preview(window, {path});
    });
    new QShortcut(Qt::Key_Space, tree, [=] {
        QStringList files;
        for (const auto &item : tree->selectionModel()->selectedRows())
            files << model->filePath(proxy->mapToSource(item));
        preview(window, files);
    }, Qt::WidgetShortcut);
    dock->setWidget(tree);
    window->addDockWidget(Qt::BottomDockWidgetArea, dock);
    window->resizeDocks({dock}, {260}, Qt::Vertical);
    dock->show();
}

static void saveTabs(QTabWidget *tabs)
{
    QJsonArray groups;
    for (int i = 0; i < tabs->count(); ++i) {
        QJsonArray group;
        auto *split = tabs->widget(i)->findChild<QSplitter *>();
        if (!split)
            return;
        for (int j = 0; j < split->count(); ++j) {
            auto children = split->widget(j)->findChildren<QWidget *>();
            auto pos = std::find_if(children.begin(), children.end(), [](auto *w) {
                return w->inherits("DolphinView");
            });
            if (pos == children.end())
                continue;
            const QUrl url = view(*pos)->url();
            if (!url.isLocalFile()) {
                QMessageBox::information(tabs, "儲存分頁群組", "只支援本機資料夾。");
                return;
            }
            group.append(url.toLocalFile());
        }
        groups.append(group);
    }
    const auto path = QFileDialog::getSaveFileName(tabs, "另存分頁群組", "tabs.json", "JSON (*.json)");
    if (path.isEmpty())
        return;
    QFile file(path);
    const auto data = QJsonDocument(groups).toJson();
    if (!file.open(QFile::WriteOnly | QFile::NewOnly) || file.write(data) != data.size() || !file.flush())
        QMessageBox::warning(tabs, "儲存失敗", "請使用新的檔名。\n" + file.errorString());
}

static void loadTabs(QTabWidget *tabs)
{
    const auto path = QFileDialog::getOpenFileName(tabs, "載入分頁群組", {}, "JSON (*.json)");
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QFile::ReadOnly)) {
        QMessageBox::warning(tabs, "讀取失敗", file.errorString());
        return;
    }
    const auto groups = QJsonDocument::fromJson(file.read(1024 * 1024)).array();
    bool valid = !groups.isEmpty();
    for (const auto &entry : groups) {
        const auto group = entry.toArray();
        valid &= group.size() == 1 || group.size() == 2;
        for (const auto &item : group)
            valid &= item.toString().startsWith('/') && QFileInfo(item.toString()).isDir();
    }
    if (!valid) {
        QMessageBox::warning(tabs, "無法載入", "分頁格式不符或有資料夾不存在。");
        return;
    }
    if (QMessageBox::question(tabs, "載入群組", QString("在目前視窗新增 %1 個分頁？").arg(groups.size())) != QMessageBox::Yes)
        return;
    for (const auto &entry : groups) {
        auto group = entry.toArray();
        openTab(tabs, QUrl::fromLocalFile(group[0].toString()),
                group.size() == 2 ? QUrl::fromLocalFile(group[1].toString()) : QUrl());
    }
}

class Shelf : public QListWidget {
public:
    void addPaths(const QStringList &files)
    {
        QFileIconProvider provider;
        for (const auto &path : files) {
            if (!findItems(path, Qt::MatchExactly).isEmpty())
                continue;
            auto *item = new QListWidgetItem(provider.icon(QFileInfo(path)), path, this);
            item->setToolTip(path);
        }
    }
    QMimeData *selection() const
    {
        auto *data = new QMimeData;
        QList<QUrl> urls;
        for (auto *item : selectedItems())
            urls << QUrl::fromLocalFile(item->text());
        data->setUrls(urls);
        return data;
    }
    void dragEnterEvent(QDragEnterEvent *e) override
    {
        if (e->source() != this && e->mimeData()->hasUrls()) {
            e->setDropAction(Qt::CopyAction);
            e->accept();
        }
    }
    void dragMoveEvent(QDragMoveEvent *e) override
    {
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
    void dropEvent(QDropEvent *e) override
    {
        QStringList paths;
        for (const auto &url : e->mimeData()->urls())
            if (url.isLocalFile())
                paths << url.toLocalFile();
        addPaths(paths);
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
    void startDrag(Qt::DropActions) override
    {
        auto *drag = new QDrag(this);
        drag->setMimeData(selection());
        drag->exec(Qt::CopyAction, Qt::CopyAction);
        drag->deleteLater();
    }
};

static void shelf(QMainWindow *window, const QStringList &files)
{
    auto *dock = window->findChild<QDockWidget *>("rfShelf");
    if (!dock) {
        dock = new QDockWidget("暫存架", window);
        dock->setObjectName("rfShelf");
        auto *box = new QWidget;
        auto *layout = new QVBoxLayout(box);
        auto *list = new Shelf;
        list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        list->setDragDropMode(QAbstractItemView::DragDrop);
        list->setTextElideMode(Qt::ElideMiddle);
        layout->addWidget(list);
        auto copy = [list] {
            if (!list->selectedItems().isEmpty())
                QApplication::clipboard()->setMimeData(list->selection());
        };
        auto *copyButton = new QPushButton("複製選取項目");
        QObject::connect(copyButton, &QPushButton::clicked, copy);
        layout->addWidget(copyButton);
        auto *remove = new QPushButton("從暫存架移除");
        QObject::connect(remove, &QPushButton::clicked, [list] { qDeleteAll(list->selectedItems()); });
        layout->addWidget(remove);
        new QShortcut(QKeySequence::Copy, list, copy, Qt::WidgetShortcut);
        QObject::connect(list, &QListWidget::itemDoubleClicked, [=](QListWidgetItem *item) {
            preview(window, {item->text()});
        });
        dock->setWidget(box);
        window->addDockWidget(Qt::RightDockWidgetArea, dock);
    }
    static_cast<Shelf *>(dock->findChild<QListWidget *>())->addPaths(files);
    dock->show();
    dock->raise();
}

static void browse(QMainWindow *window, QTabWidget *tabs, const QString &root, bool photos)
{
    if (auto *old = window->findChild<QDockWidget *>(photos ? "rfPhotos" : "rfColumns"))
        old->close();
    auto *dock = new QDockWidget(photos ? "照片" : "多欄瀏覽", window);
    dock->setAttribute(Qt::WA_DeleteOnClose);
    dock->setObjectName(photos ? "rfPhotos" : "rfColumns");
    if (photos) {
        auto *list = new QListWidget;
        list->setViewMode(QListView::IconMode);
        list->setMovement(QListView::Static);
        list->setResizeMode(QListView::Adjust);
        list->setIconSize({144, 110});
        list->setGridSize({162, 140});
        list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        dock->setWidget(list);
        auto look = [list, window] {
            QStringList paths;
            for (auto *item : list->selectedItems())
                paths << item->data(Qt::UserRole).toString();
            preview(window, paths);
        };
        QObject::connect(list, &QListWidget::itemDoubleClicked, look);
        new QShortcut(Qt::Key_Space, list, look, Qt::WidgetShortcut);
        auto *job = new QFutureWatcher<QPair<QString,QImage>>(list);
        QObject::connect(job, &QFutureWatcherBase::resultReadyAt, list, [=](int i) {
            auto [path, image] = job->resultAt(i);
            auto *item = new QListWidgetItem(QIcon(QPixmap::fromImage(image)), QFileInfo(path).fileName(), list);
            item->setData(Qt::UserRole, path);
        });
        QObject::connect(dock, &QObject::destroyed, job, &QFutureWatcherBase::cancel);
        job->setFuture(QtConcurrent::run([root](QPromise<QPair<QString,QImage>> &results) {
            QStringList filters;
            for (const auto &fmt : QImageReader::supportedImageFormats())
                filters << "*." + QString::fromLatin1(fmt);
            const auto files = QDir(root).entryInfoList(filters, QDir::Files | QDir::Readable);
            for (const auto &f : files) {
                if (results.isCanceled())
                    return;
                QImageReader reader(f.absoluteFilePath());
                reader.setAutoTransform(true);
                reader.setScaledSize(reader.size().scaled(144, 110, Qt::KeepAspectRatio));
                auto image = reader.read();
                if (!image.isNull())
                    results.addResult(qMakePair(f.absoluteFilePath(), image));
            }
        }));
    } else {
        auto *columns = new QColumnView;
        auto *model = new QFileSystemModel(columns);
        model->setReadOnly(true);
        columns->setModel(model);
        columns->setRootIndex(model->setRootPath(root));
        QObject::connect(columns, &QColumnView::doubleClicked, columns, [=](const QModelIndex &index) {
            const QString path = model->filePath(index);
            if (model->isDir(index))
                openTab(tabs, QUrl::fromLocalFile(path));
            else
                preview(window, {path});
        });
        dock->setWidget(columns);
    }
    window->addDockWidget(Qt::BottomDockWidgetArea, dock);
    window->resizeDocks({dock}, {300}, Qt::Vertical);
    dock->show();
}

void addBrowsing(QMenu *menu, QMainWindow *window, const QString &root, const QStringList &files)
{
    auto *tabs = window->findChild<QTabWidget *>();
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme("folder-favorites"), files.isEmpty() ? "開啟暫存架" : "加入暫存架",
                    [=] { shelf(window, files); });
    if (!tabs || !tabs->inherits("DolphinTabWidget"))
        return;
    menu->addAction(QIcon::fromTheme("view-preview"), "照片檢視", [=] {
        browse(window, tabs, root, true);
    })->setEnabled(!root.isEmpty());
    menu->addAction(QIcon::fromTheme("view-list-tree"), "多欄瀏覽", [=] {
        browse(window, tabs, root, false);
    })->setEnabled(!root.isEmpty());
    auto *sessions = menu->addMenu(QIcon::fromTheme("tab-duplicate"), "分頁群組");
    sessions->addAction("儲存目前分頁與雙欄…", [=] { saveTabs(tabs); });
    sessions->addAction("載入分頁群組…", [=] { loadTabs(tabs); });
    menu->addAction(QIcon::fromTheme("view-sort-ascending"), "多欄排序", [=] {
        sortedView(window, tabs, root);
    })->setEnabled(!root.isEmpty());
}

static QUrl archiveUrl(const QString &path)
{
    if (!QFileInfo(path).isFile())
        return {};
    auto url = QUrl::fromLocalFile(path + "/");
    const auto name = path.toLower();
    if (name.endsWith(".zip"))
        url.setScheme("zip");
    else if (name.endsWith(".7z"))
        url.setScheme("sevenz");
    else if (name.contains(QRegularExpression(R"(\.(tar(\.(gz|bz2|xz|zst|lzma))?|tgz|tbz2|txz)$)")))
        url.setScheme("tar");
    else
        return {};
    return url;
}

void addFileActions(QMenu *menu, QMainWindow *window, const QStringList &files)
{
    auto *tabs = window->findChild<QTabWidget *>();
    QList<QUrl> archives;
    for (const auto &file : files) {
        auto url = archiveUrl(file);
        if (!url.isEmpty())
            archives << url;
    }
    if (tabs && !archives.isEmpty())
        menu->addAction(QIcon::fromTheme("package-x-generic"), "在分頁瀏覽壓縮檔", [=] {
            for (const auto &archive : archives)
                openTab(tabs, archive);
        });
    if (files.size() == 1 && archives.size() == 1)
        menu->addAction(QIcon::fromTheme("document-edit"), "編輯壓縮檔並另存…", [=] {
            editArchive(window, files.first());
        });
    auto *tags = menu->addMenu(QIcon::fromTheme("tag"), "色彩標籤");
    tags->setEnabled(!files.isEmpty());
    const QStringList names = {"紅色", "橙色", "黃色", "綠色", "藍色", "紫色"};
    const QStringList colors = {"#dc4444", "#ed8528", "#e1b328", "#329e60", "#387edb", "#9059c5"};
    for (int i = 0; i < names.size(); ++i) {
        QPixmap dot(16, 16);
        dot.fill(QColor(colors.at(i)));
        const auto name = "● " + names.at(i);
        auto *action = tags->addAction(QIcon(dot), names.at(i));
        action->setCheckable(true);
        QObject::connect(tags, &QMenu::aboutToShow, action, [=] {
            action->setChecked(!files.isEmpty() && std::all_of(files.begin(), files.end(), [&](const auto &file) {
                return KFileMetaData::UserMetaData(file).tags().contains(name);
            }));
        });
        QObject::connect(action, &QAction::triggered, [=](bool checked) {
            int errors = 0;
            for (const auto &file : files) {
                if (QFileInfo(file).isSymLink()) {
                    ++errors;
                    continue;
                }
                KFileMetaData::UserMetaData metadata(file);
                auto current = metadata.tags();
                if (current.contains(name) == checked)
                    continue;
                if (checked)
                    current << name;
                else
                    current.removeAll(name);
                if (metadata.setTags(current) != KFileMetaData::UserMetaData::NoError)
                    ++errors;
            }
            if (errors)
                QMessageBox::warning(window, "色彩標籤", QString("%1 個項目無法寫入標籤。").arg(errors));
        });
    }
}
