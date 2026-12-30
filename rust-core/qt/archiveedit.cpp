#include "archiveedit.h"
#include <QDialog>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryFile>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <archive.h>
#include <archive_entry.h>
#include <fcntl.h>
#include <stdio.h>

using Reader = std::unique_ptr<archive, decltype(&archive_read_free)>;

static Reader openArchive(const QString &path)
{
    Reader input(archive_read_new(), archive_read_free);
    archive_read_support_format_zip(input.get());
    archive_read_support_format_7zip(input.get());
    archive_read_support_format_tar(input.get());
    archive_read_support_filter_all(input.get());
    if (archive_read_open_filename(input.get(), QFile::encodeName(path), 65536) != ARCHIVE_OK)
        return Reader(nullptr, archive_read_free);
    return input;
}

static QString entryName(archive_entry *entry)
{
    const auto type = archive_entry_filetype(entry);
    if ((type != AE_IFREG && type != AE_IFDIR) || archive_entry_hardlink(entry) ||
        archive_entry_symlink(entry) || archive_entry_is_encrypted(entry))
        return {};
    auto name = QString::fromUtf8(archive_entry_pathname_utf8(entry));
    while (name.startsWith("./") && name.size() > 2)
        name.remove(0, 2);
    if (type == AE_IFDIR && !name.isEmpty() && !name.endsWith('/'))
        name += '/';
    return name;
}

ArchiveContents readArchive(const QString &source)
{
    auto input = openArchive(source);
    if (!input)
        return {{}, "無法讀取壓縮檔。"};
    archive_entry *entry;
    ArchiveContents result;
    int code;
    while ((code = archive_read_next_header(input.get(), &entry)) == ARCHIVE_OK) {
        auto name = entryName(entry);
        if (name.isEmpty())
            return {{}, "無法編輯加密項目、連結、特殊檔案或無法解碼的名稱。"};
        result.paths << name;
    }
    if (code != ARCHIVE_EOF)
        result.error = "壓縮檔不完整或格式不支援。";
    return result;
}

static bool safeName(QString path)
{
    if (path.endsWith('/'))
        path.chop(1);
    if (path.isEmpty() || path.startsWith('/') || path.contains('\\') || path.contains(':') ||
        path.contains(QChar::Null))
        return false;
    for (const auto &part : path.split('/'))
        if (part.isEmpty() || part == "." || part == "..")
            return false;
    return true;
}

QString saveArchive(const QString &source, const QString &output, const QStringList &original,
                    const QStringList &renamed, const QList<QPair<QString, QString>> &added)
{
    if (QFileInfo::exists(output) || QFileInfo(output).isSymLink())
        return "目標已存在，請另選檔名。";
    QStringList paths = renamed;
    for (const auto &file : added)
        paths.append(file.second);
    QSet<QString> names, files;
    for (int i = 0; i < paths.size(); ++i) {
        auto name = paths[i];
        const bool dir = i < original.size() && original[i].endsWith('/');
        if (name == "./" && i < original.size() && original[i] == name)
            continue;
        if (dir != name.endsWith('/') || !safeName(name))
            return "不合法的壓縮檔路徑：" + name;
        if (dir)
            name.chop(1);
        else
            files.insert(name);
        if (names.contains(name))
            return "檔名重複：" + name;
        names.insert(name);
    }
    for (auto name : std::as_const(names)) {
        while (name.contains('/')) {
            name.truncate(name.lastIndexOf('/'));
            if (files.contains(name))
                return "檔案與目錄重名：" + name;
        }
    }

    auto input = openArchive(source);
    QTemporaryFile temp(QFileInfo(output).dir().filePath(".rf-archive-XXXXXX"));
    if (!input || !temp.open())
        return "無法開啟來源或建立暫存檔。";
    std::unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
    auto *out = writer.get();
    const auto name = output.toLower();
    int format;
    if (name.endsWith(".tar.zst") || name.endsWith(".tar.lzma")) {
        format = archive_write_set_format_pax_restricted(out);
        if (format == ARCHIVE_OK)
            format = name.endsWith(".zst") ? archive_write_add_filter_zstd(out) : archive_write_add_filter_lzma(out);
    } else {
        format = archive_write_set_format_filter_by_ext(out, QFile::encodeName(name));
    }
    if (format != ARCHIVE_OK || archive_write_open_fd(out, temp.handle()) != ARCHIVE_OK)
        return "請使用 .zip、.7z 或支援的 .tar 副檔名。";

    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    auto transfer = [&](archive_entry *entry, const QString &name, QFile *file) {
        archive_entry_set_pathname_utf8(entry, name.toUtf8());
        if (archive_write_header(out, entry) != ARCHIVE_OK)
            return false;
        qint64 count = 0;
        for (;;) {
            const qint64 n = file ? file->read(buffer.data(), buffer.size())
                                  : archive_read_data(input.get(), buffer.data(), buffer.size());
            if (n == 0)
                break;
            if (n < 0 || archive_write_data(out, buffer.constData(), n) != n)
                return false;
            count += n;
        }
        return (!archive_entry_size_is_set(entry) || count == archive_entry_size(entry))
               && archive_write_finish_entry(out) == ARCHIVE_OK;
    };
    archive_entry *entry;
    int code;
    int i = 0;
    while ((code = archive_read_next_header(input.get(), &entry)) == ARCHIVE_OK) {
        if (i >= original.size() || entryName(entry) != original[i])
            return "來源已變更，請重新開啟。";
        if (!transfer(entry, renamed.at(i), nullptr))
            return "無法複製壓縮項目：" + original[i];
        ++i;
    }
    if (code != ARCHIVE_EOF || i != original.size())
        return "壓縮檔讀取失敗或已變更。";
    for (const auto &[path, name] : added) {
        QFile file(path);
        const QFileInfo info(path);
        if (!info.isFile() || info.isSymLink() || !file.open(QFile::ReadOnly))
            return "無法加入：" + path;
        std::unique_ptr<archive_entry, decltype(&archive_entry_free)> next(archive_entry_new(), archive_entry_free);
        archive_entry_set_filetype(next.get(), AE_IFREG);
        archive_entry_set_perm(next.get(), 0644);
        archive_entry_set_size(next.get(), file.size());
        archive_entry_set_mtime(next.get(), info.lastModified().toSecsSinceEpoch(), 0);
        if (!transfer(next.get(), name, &file))
            return "寫入失敗：" + path;
    }
    if (archive_write_close(out) != ARCHIVE_OK || !temp.flush())
        return "壓縮檔寫入失敗。";
    temp.close();
    if (::renameat2(AT_FDCWD, QFile::encodeName(temp.fileName()), AT_FDCWD, QFile::encodeName(output), RENAME_NOREPLACE))
        return QString::fromLocal8Bit(strerror(errno));
    temp.setAutoRemove(false);
    return {};
}

void editArchive(QWidget *window, const QString &source)
{
    auto *dialog = new QDialog(window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("編輯壓縮檔 — " + QFileInfo(source).fileName());
    dialog->resize(770, 500);
    auto *layout = new QVBoxLayout(dialog);
    auto *status = new QLabel("正在讀取壓縮檔…");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *table = new QTableWidget(0, 2);
    table->setHorizontalHeaderLabels({"來源", "另存路徑（雙擊重新命名）"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    layout->addWidget(table);
    auto *buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto *add = new QPushButton("加入檔案…");
    auto *save = new QPushButton("另存壓縮檔…");
    buttons->addWidget(add);
    buttons->addStretch();
    buttons->addWidget(save);
    auto busy = [=](bool on) {
        table->setEnabled(!on);
        add->setEnabled(!on);
        save->setEnabled(!on);
    };
    busy(true);
    auto append = [=](const QString &path, const QString &name) {
        int row = table->rowCount();
        table->insertRow(row);
        auto *src = new QTableWidgetItem(path);
        src->setFlags(src->flags() & ~Qt::ItemIsEditable);
        table->setItem(row, 0, src);
        auto *dest = new QTableWidgetItem(name);
        dest->setData(Qt::UserRole, name);
        table->setItem(row, 1, dest);
    };
    QObject::connect(table, &QTableWidget::itemChanged, [=](QTableWidgetItem *item) {
        if (item->column() != 1)
            return;
        const auto before = item->data(Qt::UserRole).toString();
        const QSignalBlocker block(table);
        auto after = item->text();
        if (before.endsWith('/') && before != after) {
            if (!after.endsWith('/'))
                after += '/';
            item->setText(after);
            for (int i = 0; i < table->rowCount(); ++i) {
                auto *child = table->item(i, 1);
                if (child != item && child->text().startsWith(before)) {
                    child->setText(after + child->text().mid(before.size()));
                    child->setData(Qt::UserRole, child->text());
                }
            }
        }
        item->setData(Qt::UserRole, after);
    });
    auto *scan = new QFutureWatcher<ArchiveContents>(dialog);
    QObject::connect(scan, &QFutureWatcherBase::finished, dialog, [=] {
        const auto result = scan->result();
        if (!result.error.isEmpty()) {
            status->setText(result.error);
            return;
        }
        for (const auto &path : result.paths)
            append(path, path);
        busy(false);
        status->setText("在右欄編輯檔名或子目錄路徑，另存時保留原檔。");
    });
    QObject::connect(add, &QPushButton::clicked, [=] {
        for (const auto &path : QFileDialog::getOpenFileNames(dialog, "加入檔案"))
            append(path, QFileInfo(path).fileName());
        table->scrollToBottom();
    });
    QObject::connect(save, &QPushButton::clicked, [=] {
        const auto output = QFileDialog::getSaveFileName(dialog, "另存新檔", QFileInfo(source).dir().filePath(
            "新副本-" + QFileInfo(source).fileName()), "壓縮檔 (*.zip *.7z *.tar *.tar.gz *.tar.xz *.tar.zst *.tar.bz2)");
        if (output.isEmpty())
            return;
        const auto original = scan->result().paths;
        QStringList renamed;
        QList<QPair<QString, QString>> added;
        for (int i = 0; i < table->rowCount(); ++i) {
            const auto name = table->item(i, 1)->text();
            if (i < original.size())
                renamed << name;
            else
                added.append({table->item(i, 0)->text(), name});
        }
        busy(true);
        status->setText("正在另存壓縮檔，關閉視窗後仍會繼續。");
        auto *job = new QFutureWatcher<QString>(dialog);
        QObject::connect(job, &QFutureWatcherBase::finished, dialog, [=] {
            busy(false);
            status->setText(job->result().isEmpty() ? "已另存：" + output : job->result());
        });
        job->setFuture(QtConcurrent::run(saveArchive, source, output, original, renamed, added));
    });
    scan->setFuture(QtConcurrent::run(readArchive, source));
    dialog->show();
}
