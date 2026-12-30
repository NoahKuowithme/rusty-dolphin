#include "tools.h"
#include "analysis.h"
#include "copyqueue.h"
#include <QShortcut>
#include <QApplication>
#include <QGenericPlugin>
#include <QKeyEvent>
#include <QMainWindow>
#include <QMenu>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QLineEdit>
#include <QToolBar>
#include <QToolButton>
#include <QTimer>

static QList<QWidget *> panes(QWidget *window)
{
    QList<QWidget *> result;
    for (auto *w : window->findChildren<QWidget *>()) {
        if (w->inherits("DolphinView") && w->isVisible()) {
            if (view(w)->isActive())
                result.prepend(w);
            else
                result.append(w);
        }
    }
    return result;
}

static void populate(QMenu *menu, QMainWindow *window)
{
    menu->clear();
    const auto pair = panes(window);
    if (pair.isEmpty())
        return;
    auto *pane = pair.first();
    const auto files = selected(pane);
    auto *look = menu->addAction(QIcon::fromTheme("document-preview"), "快速預覽\tSpace",
                                 [=] { preview(window, files); });
    look->setEnabled(!files.isEmpty());
    const auto root = view(pane)->url().toLocalFile();
    const auto second = pair.size() == 2 ? view(pair.last())->url().toLocalFile() : QString();
    auto *cmp = menu->addAction(QIcon::fromTheme("view-split-left-right"), "比較雙欄資料夾\tShift+F2", [=] {
        showReport(pane, Task::Compare, {root, second}, pair.last());
    });
    cmp->setEnabled(!root.isEmpty() && !second.isEmpty());
    menu->addAction(QIcon::fromTheme("edit-find"), "即時搜尋檔名…", [=] {
        showReport(pane, Task::Search, {root});
    })->setEnabled(!root.isEmpty());
    auto dirs = files;
    dirs.removeIf([](const QString &f) { return !QFileInfo(f).isDir(); });
    const QString target = dirs.isEmpty() ? root : dirs.first();
    menu->addAction(QIcon::fromTheme("edit-copy"), "尋找重複檔案", [=] {
        showReport(pane, Task::Duplicates, files.size() > 1 ? files : QStringList{target});
    })->setEnabled(!target.isEmpty());
    menu->addAction(QIcon::fromTheme("drive-harddisk"), "空間分析", [=] {
        showReport(pane, Task::Usage, {target});
    })->setEnabled(!target.isEmpty());
    menu->addAction(QIcon::fromTheme("document-encrypt"), "SHA-256 校驗碼", [=] {
        showReport(pane, Task::Checksums, files);
    })->setEnabled(files.size() > dirs.size());
    addBrowsing(menu, window, root, files);
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme("edit-rename"), "批次重新命名…", [=] {
        batchRename(window, files);
    })->setEnabled(!files.isEmpty());
    addConversions(menu, window, files);
    addFileActions(menu, window, files);
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme("edit-copy"), "加入複製佇列…", [=] {
        showCopyQueue(window, files, second.isEmpty() ? root : second);
    })->setEnabled(!files.isEmpty());
    menu->addAction(QIcon::fromTheme("view-list-details"), "檢視複製佇列", [=] {
        showCopyQueue(window, {}, {});
    });
}

static void attach(QMainWindow *window)
{
    if (window->findChild<QToolButton *>("rfTools"))
        return;
    auto *bar = window->findChild<QToolBar *>("mainToolBar");
    if (!bar)
        bar = window->findChild<QToolBar *>();
    if (!bar)
        return;
    auto *button = new QToolButton(bar);
    button->setObjectName("rfTools");
    button->setText("RustyFiles");
    button->setIcon(QIcon::fromTheme("folder-tools"));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(button);
    QObject::connect(menu, &QMenu::aboutToShow, menu, [=] { populate(menu, window); });
    button->setMenu(menu);
    bar->addWidget(button);
    new QShortcut(QKeySequence("Shift+F2"), window, [window] {
        const auto pair = panes(window);
        if (pair.size() == 2)
            showReport(pair.first(), Task::Compare,
                       {view(pair.first())->url().toLocalFile(), view(pair.last())->url().toLocalFile()},
                       pair.last());
    });
}

class Integration : public QObject {
public:
    Integration() { qApp->installEventFilter(this); }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Show && object->inherits("DolphinMainWindow")) {
            auto *window = qobject_cast<QMainWindow *>(object);
            QTimer::singleShot(0, window, [window] { attach(window); });
        }
        if (event->type() == QEvent::Show && object->inherits("DolphinContextMenu")) {
            auto *menu = qobject_cast<QMenu *>(object);
            auto *window = qobject_cast<QMainWindow *>(QApplication::activeWindow());
            if (menu && window && window->inherits("DolphinMainWindow")) {
                auto *sub = menu->addMenu(QIcon::fromTheme("folder-tools"), "RustyFiles");
                QObject::connect(sub, &QMenu::aboutToShow, sub, [=] { populate(sub, window); });
            }
        }
        if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress)
            return false;
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() != Qt::Key_Space || key->modifiers() != Qt::NoModifier)
            return false;
        QWidget *widget = QApplication::focusWidget();
        if (!widget || object != widget || QApplication::activePopupWidget())
            return false;
        for (; widget && !widget->isWindow(); widget = widget->parentWidget()) {
            if (qobject_cast<QLineEdit *>(widget) || qobject_cast<QTextEdit *>(widget)
                || qobject_cast<QPlainTextEdit *>(widget))
                return false;
            if (!widget->inherits("DolphinView"))
                continue;
            if (view(widget)->selectionMode() || !view(widget)->selectedItemsCount())
                return false;
            auto paths = selected(widget);
            if (paths.isEmpty())
                return false;
            key->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat())
                preview(widget->window(), paths);
            return true;
        }
        return false;
    }
};

class Plugin : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "plugin.json")
public:
    QObject *create(const QString &, const QString &) override
    {
        if (QCoreApplication::applicationFilePath() != "/hybrid/bin/dolphin")
            return nullptr;
        const auto original = qgetenv("QT_PLUGIN_PATH");
        const auto colon = original.indexOf(':');
        if (colon < 0)
            qunsetenv("QT_PLUGIN_PATH");
        else
            qputenv("QT_PLUGIN_PATH", original.mid(colon + 1));
        return new Integration;
    }
};
#include "plugin.moc"
