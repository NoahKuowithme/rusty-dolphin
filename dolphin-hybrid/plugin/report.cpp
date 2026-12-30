#include "analysis.h"
#include "tools.h"
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QLineEdit>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QTreeWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

static void drawMap(QBoxLayout *box, QTreeWidget *list, const QList<Row> &rows, int first, int end)
{
    if (first == end)
        return;
    if (end - first == 1) {
        auto *item = list->topLevelItem(first);
        auto *tile = new QPushButton(QFileInfo(rows[first].path).fileName().left(16) + "\n" + item->text(1));
        tile->setToolTip(rows[first].path + "\n" + item->text(1));
        tile->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        tile->setAutoDefault(false);
        const QColor bg = QColor::fromHsv((first * 29 + 188) % 360, 115, 147);
        tile->setStyleSheet("QPushButton{background:" + bg.name() + ";color:white;border:1px solid palette(base)}"
                            "QPushButton:hover{border:2px solid palette(highlight)}");
        QObject::connect(tile, &QPushButton::clicked, [=] {
            list->setCurrentItem(item);
            list->scrollToItem(item);
            list->itemDoubleClicked(item, 0);
        });
        box->addWidget(tile);
        return;
    }
    double total = 0;
    for (int i = first; i < end; ++i)
        total += rows[i].size;
    int mid = first + 1;
    double sum = rows[first].size;
    while (mid < end - 1 && sum + rows[mid].size * .5 < total * .5)
        sum += rows[mid++].size;
    const int weight = qBound(1, qRound(1000 * sum / total), 999);
    const auto direction = box->direction() == QBoxLayout::LeftToRight ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    auto *left = new QBoxLayout(direction);
    auto *right = new QBoxLayout(direction);
    left->setSpacing(0);
    right->setSpacing(0);
    box->addLayout(left, weight);
    box->addLayout(right, 1000 - weight);
    drawMap(left, list, rows, first, mid);
    drawMap(right, list, rows, mid, end);
}

static void selectDifferences(QWidget *pane, const QString &root, const QSet<QString> &names)
{
    if (!pane || view(pane)->url().toLocalFile() != root)
        return;
    QStringList choices;
    for (const auto &name : names)
        choices << QRegularExpression::escape(name);
    view(pane)->clearSelection();
    if (!choices.isEmpty())
        view(pane)->selectItems(QRegularExpression(QRegularExpression::anchoredPattern(choices.join('|'))), true);
}

void showReport(QWidget *pane, Task task, QStringList roots, QWidget *other)
{
    if (roots.isEmpty() || roots.contains(QString()))
        return;
    QString title;
    switch (task) {
    case Task::Compare: title = "比較雙欄資料夾"; break;
    case Task::Duplicates: title = "尋找重複檔案"; break;
    case Task::Usage: title = "空間分析"; break;
    case Task::Checksums: title = "SHA-256 校驗碼"; break;
    case Task::Search: title = "即時搜尋檔名"; break;
    }

    auto *dialog = new QDialog(pane->window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(title);
    dialog->resize(900, 520);
    auto *layout = new QVBoxLayout(dialog);
    auto *label = new QLabel("正在掃描，關閉視窗即可取消。");
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    layout->addWidget(label);
    auto *list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setUniformRowHeights(true);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setHeaderLabels({task == Task::Checksums ? "SHA-256" : "結果", "大小", "位置"});
    list->setColumnWidth(0, task == Task::Checksums ? 490 : 165);
    list->setColumnWidth(1, 110);
    layout->addWidget(list);
    auto *buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto *copy = new QPushButton(task == Task::Checksums ? "複製校驗碼" : "複製路徑");
    buttons->addWidget(copy);
    QObject::connect(copy, &QPushButton::clicked, [=] {
        QStringList data;
        for (auto *item : list->selectedItems())
            data << item->text(task == Task::Checksums ? 0 : 2);
        if (!data.isEmpty())
            QApplication::clipboard()->setText(data.join('\n'));
    });
    QObject::connect(list, &QTreeWidget::itemDoubleClicked, [=](QTreeWidgetItem *item) {
        const QString path = item->text(2);
        if (task == Task::Usage && QFileInfo(path).isDir()) {
            showReport(dialog->parentWidget(), task, {path});
            dialog->close();
        } else {
            preview(dialog, {path});
        }
    });
    new QShortcut(Qt::Key_Space, list, [=] {
        QStringList files;
        for (auto *item : list->selectedItems())
            files << item->text(2);
        preview(dialog, files);
    }, Qt::WidgetWithChildrenShortcut);
    auto *locate = new QPushButton("在 Dolphin 顯示");
    buttons->addWidget(locate);
    QPointer<QWidget> primary(pane), secondary(other);
    QObject::connect(locate, &QPushButton::clicked, [=] {
        if (!list->currentItem() || !primary)
            return;
        QFileInfo item(list->currentItem()->text(2));
        auto *tabs = primary->window()->findChild<QTabWidget *>();
        if (tabs && tabs->inherits("DolphinTabWidget"))
            QMetaObject::invokeMethod(tabs, "openFiles", Q_ARG(QList<QUrl>, QList<QUrl>{QUrl::fromLocalFile(item.filePath())}), Q_ARG(bool, false));
        dialog->close();
    });
    auto *select = new QPushButton("在雙欄選取有差異的項目");
    buttons->addWidget(select);
    select->setVisible(task == Task::Compare);
    select->setEnabled(false);
    buttons->addStretch();
    auto *close = new QPushButton("關閉");
    buttons->addWidget(close);
    QObject::connect(close, &QPushButton::clicked, dialog, &QDialog::close);

    auto stop = std::make_shared<std::atomic_bool>(false);
    QObject::connect(dialog, &QObject::destroyed, [stop] { *stop = true; });
    auto *watch = new QFutureWatcher<Report>(dialog);
    if (task == Task::Search) {
        auto *filter = new QLineEdit;
        filter->setPlaceholderText("輸入檔名片段，包含子資料夾與隱藏項目");
        filter->setClearButtonEnabled(true);
        layout->insertWidget(0, filter);
        list->setHeaderLabels({"檔名", "大小", "位置"});
        list->setColumnWidth(0, 240);
        auto *refresh = new QPushButton("重建索引 (F5)");
        buttons->insertWidget(0, refresh);
        auto *more = new QPushButton("再顯示 500 筆");
        buttons->insertWidget(1, more);
        more->hide();
        auto matches = std::make_shared<QList<int>>();
        auto display = [=] {
            const auto index = watch->result();
            const int end = qMin<int>(matches->size(), list->topLevelItemCount() + 500);
            for (int i = list->topLevelItemCount(); i < end; ++i) {
                const auto &row = index.rows[matches->at(i)];
                new QTreeWidgetItem(list, {QFileInfo(row.path).fileName(),
                    row.status == "資料夾" ? row.status : QLocale().formattedDataSize(row.size), row.path});
            }
            more->setVisible(end < matches->size());
            label->setText(QString("%1　已索引 %2 項　符合 %3 項　顯示 %4 項　無法讀取 %5 項")
                .arg(roots.first()).arg(index.rows.size()).arg(matches->size()).arg(end).arg(index.unreadable));
            if (!list->currentItem())
                list->setCurrentItem(list->topLevelItem(0));
            locate->setEnabled(end > 0);
        };
        auto update = [=] {
            if (!watch->isFinished())
                return;
            *matches = watch->result().matching(filter->text());
            list->clear();
            display();
        };
        auto build = [=] {
            if (watch->isRunning())
                return;
            refresh->setEnabled(false);
            more->hide();
            list->clear();
            label->setText("正在建立檔名索引…");
            watch->setFuture(QtConcurrent::run(analyze, task, roots, stop));
        };
        QObject::connect(watch, &QFutureWatcherBase::finished, dialog, [=] {
            refresh->setEnabled(true);
            update();
        });
        QObject::connect(filter, &QLineEdit::textChanged, dialog, update);
        QObject::connect(more, &QPushButton::clicked, dialog, display);
        QObject::connect(refresh, &QPushButton::clicked, dialog, build);
        new QShortcut(Qt::Key_F5, dialog, build);
        locate->setDefault(true);
        dialog->show();
        filter->setFocus();
        build();
        return;
    }
    QObject::connect(watch, &QFutureWatcher<Report>::finished, dialog, [=] {
        auto result = watch->result();
        qint64 total = 0;
        QSet<QString> left, right;
        for (const auto &row : result.rows) {
            total += row.size;
            const QString path = row.path.isEmpty() ? row.other : row.path;
            auto *item = new QTreeWidgetItem(list, {row.status, QLocale().formattedDataSize(row.size), path});
            if (task == Task::Compare) {
                if (!row.path.isEmpty())
                    left << QDir(roots[0]).relativeFilePath(row.path).section('/', 0, 0);
                if (!row.other.isEmpty())
                    right << QDir(roots[1]).relativeFilePath(row.other).section('/', 0, 0);
            }
            if (task == Task::Usage && result.rows.first().size > 0) {
                auto ratio = double(row.size) / result.rows.first().size;
                item->setBackground(1, QColor(36, 146, 202, int(160 * ratio)));
            }
        }
        if (task == Task::Compare) {
            select->setEnabled(!result.rows.isEmpty() && primary && secondary);
            QObject::connect(select, &QPushButton::clicked, [=] {
                selectDifferences(primary, roots[0], left);
                selectDifferences(secondary, roots[1], right);
                dialog->close();
            });
        }
        QString summary = QString("%1 筆　共 %2").arg(result.rows.size()).arg(QLocale().formattedDataSize(total));
        if (task == Task::Compare)
            summary = QString("%1 ↔ %2　%3 筆差異").arg(roots[0], roots[1]).arg(result.rows.size());
        if (task == Task::Usage)
            summary += "　" + roots.first() + "　雙擊可展開子資料夾";
        if (task == Task::Usage && total > 0) {
            int end = 0;
            while (end < result.rows.size() && end < 20 && result.rows[end].size > 0)
                ++end;
            auto *map = new QHBoxLayout;
            map->setSpacing(0);
            layout->insertLayout(1, map, 1);
            layout->setStretchFactor(list, 1);
            drawMap(map, list, result.rows, 0, end);
            if (end == 20)
                summary += "　圖示前 20 項";
        }
        if (result.unreadable)
            summary += QString("　%1 個項目無法讀取，結果不完整").arg(result.unreadable);
        label->setText(summary);
        list->setCurrentItem(list->topLevelItem(0));
        list->setFocus();
    });
    dialog->show();
    watch->setFuture(QtConcurrent::run(analyze, task, roots, stop));
}
