#include "tools.h"
#include <QDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>

static QPair<quint64, quint64> identity(const QString &path)
{
    struct stat st;
    if (::lstat(QFile::encodeName(path), &st) < 0)
        return {};
    return {st.st_dev, st.st_ino};
}

void batchRename(QWidget *window, const QStringList &paths)
{
    auto *dialog = new QDialog(window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("批次重新命名");
    dialog->resize(660, 470);
    auto *layout = new QVBoxLayout(dialog);
    auto *form = new QFormLayout;
    auto *pattern = new QLineEdit;
    auto *replace = new QLineEdit;
    auto *name = new QLineEdit("{name}");
    auto *counter = new QSpinBox;
    counter->setRange(0, 999999);
    counter->setValue(1);
    form->addRow("搜尋（正規表示式）", pattern);
    form->addRow("取代為", replace);
    form->addRow("名稱（保留副檔名）", name);
    form->addRow("起始編號", counter);
    layout->addLayout(form);
    layout->addWidget(new QLabel("{name} 代表取代後的名稱，{n} 代表流水號，{nnn} 代表三位數。"));
    auto *list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setHeaderLabels({"原名稱", "新名稱", "狀態"});
    list->header()->setSectionResizeMode(QHeaderView::Stretch);
    layout->addWidget(list);
    auto *status = new QLabel;
    QList<QPair<quint64, quint64>> originals;
    for (const auto &path : paths)
        originals << identity(path);
    auto *apply = new QPushButton("套用");
    apply->setAutoDefault(false);
    auto *undo = new QPushButton("復原本次重新命名");
    undo->setEnabled(false);
    layout->addWidget(status);
    layout->addWidget(apply);
    layout->addWidget(undo);
    auto refresh = [=] {
        list->clear();
        const QRegularExpression regex(pattern->text());
        bool valid = regex.isValid();
        bool changed = false;
        QSet<QString> targets;
        int i = counter->value();
        for (const QString &path : paths) {
            QFileInfo file(path);
            auto base = file.isDir() ? file.fileName() : file.completeBaseName();
            auto suffix = file.fileName().mid(base.size());
            if (base.isEmpty()) {
                base = suffix;
                suffix.clear();
            }
            if (!pattern->text().isEmpty() && regex.isValid())
                base.replace(regex, replace->text());
            QString next = name->text();
            for (int digits = 1; digits <= 6; ++digits)
                next.replace("{" + QString(digits, 'n') + "}", QString("%1").arg(i, digits, 10, QChar('0')));
            ++i;
            next.replace("{name}", base);
            next += suffix;
            const auto dest = file.dir().filePath(next);
            QString result;
            if (!regex.isValid() || next.isEmpty() || next == "." || next == ".." || next.contains('/'))
                result = "無效名稱或規則";
            else if (path == dest)
                result = "不變";
            else if (targets.contains(dest) || QFileInfo::exists(dest) || QFileInfo(dest).isSymLink())
                result = "重名";
            else {
                result = "可套用";
                changed = true;
            }
            valid &= result == "不變" || result == "可套用";
            targets.insert(dest);
            auto *row = new QTreeWidgetItem(list, {file.fileName(), next, result});
            row->setData(1, Qt::UserRole, dest);
        }
        apply->setEnabled(valid && changed);
    };
    for (auto *input : {pattern, replace, name})
        QObject::connect(input, &QLineEdit::textChanged, refresh);
    QObject::connect(counter, &QSpinBox::valueChanged, refresh);
    refresh();
    auto perform = [=](bool reverting) {
        int failed = 0;
        bool pending = false;
        for (int i = 0; i < paths.size(); ++i) {
            auto *row = list->topLevelItem(i);
            auto from = paths[i];
            auto to = row->data(1, Qt::UserRole).toString();
            if (from == to || (reverting && !row->data(0, Qt::UserRole).toBool()))
                continue;
            if (reverting)
                from.swap(to);
            if (!originals[i].second || originals[i] != identity(from)) {
                row->setText(2, "檔案已變更或移走");
                ++failed;
            } else if (::renameat2(AT_FDCWD, QFile::encodeName(from), AT_FDCWD, QFile::encodeName(to), RENAME_NOREPLACE) != 0) {
                row->setText(2, QString::fromLocal8Bit(strerror(errno)));
                ++failed;
            } else {
                row->setText(2, reverting ? "已復原" : "已完成");
                row->setData(0, Qt::UserRole, !reverting);
            }
            pending |= row->data(0, Qt::UserRole).toBool();
        }
        status->setText(failed ? QString("%1 個項目失敗，請查看狀態。").arg(failed) : "完成");
        apply->setEnabled(false);
        undo->setEnabled(pending);
        for (int i = 0; i < form->rowCount(); ++i)
            form->itemAt(i, QFormLayout::FieldRole)->widget()->setEnabled(false);
    };
    QObject::connect(apply, &QPushButton::clicked, [=] { perform(false); });
    QObject::connect(undo, &QPushButton::clicked, [=] { perform(true); });
    dialog->show();
}
