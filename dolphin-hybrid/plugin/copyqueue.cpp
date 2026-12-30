#include "copyqueue.h"
#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QLabel>
#include <QMainWindow>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <filesystem>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

static QString copyFile(const QString &from, const QString &to, qint64 &done, qint64 total,
                        const CopyProgress &progress)
{
    QFile input(from);
    if (!input.open(QFile::ReadOnly))
        return input.errorString();
    struct stat src;
    if (fstat(input.handle(), &src) != 0 || !S_ISREG(src.st_mode))
        return "來源必須為一般檔案";
    auto key = QCryptographicHash::hash(QFile::encodeName(from) + '\0' + QFile::encodeName(to),
                                        QCryptographicHash::Sha256).toHex().left(32);
    const auto partial = QFileInfo(to).dir().filePath(".rf-" + QString::fromLatin1(key) + ".part");
    const bool existing = QFileInfo::exists(to);
    if (QFileInfo(to).isSymLink() || (existing && !QFileInfo(to).isFile()))
        return "目標位置已被占用";
    const QString path = existing ? to : partial;
    const int flags = existing ? O_RDONLY : O_RDWR | O_CREAT;
    int fd = ::open(QFile::encodeName(path), flags | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0)
        return QString::fromLocal8Bit(strerror(errno));
    QFile output;
    if (!output.open(fd, existing ? QFile::ReadOnly : QFile::ReadWrite, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return output.errorString();
    }
    struct stat dst;
    if (fstat(fd, &dst) != 0 || !S_ISREG(dst.st_mode) ||
        (!existing && (dst.st_nlink != 1 || dst.st_uid != geteuid() || flock(fd, LOCK_EX | LOCK_NB) != 0)))
        return "暫存檔已被使用或無法驗證";
    if ((existing && dst.st_size != src.st_size) || dst.st_size > src.st_size)
        return "目標或續傳檔大小不同，已保留原檔";
    const QString name = QFileInfo(from).fileName();
    constexpr int chunk = 1024 * 1024;
    qint64 offset = 0;
    while (offset < dst.st_size) {
        if (!progress(done, total, "核對已複製內容　" + name))
            return "已中斷";
        const auto n = qMin<qint64>(chunk, dst.st_size - offset);
        const auto data = input.read(n);
        if (data.size() != n || output.read(n) != data)
            return "目標或續傳檔內容不同，已保留原檔";
        done += n;
        offset += n;
    }
    if (existing)
        return {};
    if (!output.seek(offset))
        return output.errorString();
    while (offset < src.st_size) {
        if (!progress(done, total, (dst.st_size ? "續傳　" : "複製中　") + name))
            return "已中斷";
        const auto n = qMin<qint64>(chunk, src.st_size - offset);
        auto data = input.read(n);
        if (data.size() != n)
            return "來源讀取失敗或已變更";
        if (output.write(data) != n)
            return output.errorString();
        offset += n;
        done += n;
    }
    struct stat now;
    if (fstat(input.handle(), &now) != 0 || now.st_size != src.st_size ||
        now.st_mtim.tv_sec != src.st_mtim.tv_sec || now.st_mtim.tv_nsec != src.st_mtim.tv_nsec)
        return "複製期間來源變更，未發佈目標檔";
    if (!output.flush() || fsync(fd) != 0)
        return "寫入目標失敗";
    if (!progress(done, total, "完成寫入　" + name))
        return "已中斷";
    output.setFileTime(input.fileTime(QFileDevice::FileModificationTime), QFileDevice::FileModificationTime);
    if (lstat(QFile::encodeName(partial), &now) != 0 || now.st_ino != dst.st_ino || now.st_dev != dst.st_dev)
        return "暫存檔已被替換";
    if (::renameat2(AT_FDCWD, QFile::encodeName(partial), AT_FDCWD, QFile::encodeName(to), RENAME_NOREPLACE))
        return QString::fromLocal8Bit(strerror(errno));
    if (fchmod(fd, src.st_mode & 0777) != 0)
        return "已複製，目標權限未能同步";
    return {};
}

QString copyPath(const QString &source, const QString &destination, const CopyProgress &progress)
{
    const QFileInfo input(source), target(destination);
    const QString dir = target.canonicalFilePath();
    if (input.isSymLink() || (!input.isDir() && !input.isFile()) || !target.isDir() || dir.isEmpty())
        return "限一般檔案與本機資料夾，不複製連結";
    const auto root = input.canonicalFilePath();
    const auto out = QDir(dir).filePath(input.fileName());
    if (root.isEmpty() || root == "/" || out == root || dir == root || dir.startsWith(root + '/'))
        return "不可複製到原位置或其子資料夾";
    qint64 done = 0;
    if (input.isFile())
        return copyFile(root, out, done, input.size(), progress);

    QStringList files, folders{out};
    qint64 total = 0;
    std::error_code ec;
    fs::recursive_directory_iterator it(fs::path(QFile::encodeName(root).constData()), ec), end;
    while (!ec && it != end) {
        if (!progress(0, 0, "計算大小…"))
            return "已中斷";
        const auto path = QFile::decodeName(it->path().c_str());
        const QFileInfo child(path);
        if (child.isSymLink() || (!child.isFile() && !child.isDir()))
            return "含連結或特殊檔案，未複製：" + path;
        if (child.isDir())
            folders << out + path.mid(root.size());
        else {
            files << path;
            total += child.size();
        }
        it.increment(ec);
    }
    if (ec)
        return QString::fromStdString(ec.message());
    for (const auto &folder : folders) {
        const QFileInfo info(folder);
        if (info.isSymLink() || (!info.isDir() && !QDir().mkdir(folder)))
            return "無法建立目錄：" + folder;
    }
    for (const auto &path : files) {
        auto error = copyFile(path, out + path.mid(root.size()), done, total, progress);
        if (!error.isEmpty())
            return error + "　" + path;
    }
    return {};
}

class CopyQueue : public QDialog {
    QTableWidget *table = new QTableWidget(0, 3);
    QProgressBar *progress = new QProgressBar;
    QLabel *detail = new QLabel;
    QPushButton *pause = new QPushButton("暫停");
    QPushButton *stop = new QPushButton("中斷本項");
    QFutureWatcher<QString> job;
    int next = 0;

    void startNext()
    {
        if (job.isRunning() || next >= table->rowCount())
            return;
        const auto from = table->item(next, 0)->text();
        const auto dest = table->item(next, 1)->text();
        table->item(next, 2)->setText("進行中");
        table->scrollToItem(table->item(next, 0));
        pause->setText("暫停");
        stop->setEnabled(true);
        pause->setEnabled(true);
        progress->setValue(0);
        detail->setText("準備中…");
        job.setFuture(QtConcurrent::run([from, dest](QPromise<QString> &promise) {
            promise.setProgressRange(0, 1000);
            const auto error = copyPath(from, dest, [&](qint64 done, qint64 total, const QString &text) {
                promise.suspendIfRequested();
                if (promise.isCanceled())
                    return false;
                const int value = total > 0 ? int(1000.0 * done / total) : 0;
                promise.setProgressValueAndText(value, text + "　" + QLocale().formattedDataSize(done) +
                                                        " / " + QLocale().formattedDataSize(total));
                return true;
            });
            promise.addResult(error);
        }));
    }

public:
    explicit CopyQueue(QMainWindow *parent) : QDialog(parent)
    {
        setObjectName("rfCopyQueue");
        setWindowTitle("複製佇列");
        resize(820, 420);
        auto *layout = new QVBoxLayout(this);
        table->setHorizontalHeaderLabels({"來源", "目標資料夾", "狀態"});
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        layout->addWidget(table);
        progress->setRange(0, 1000);
        detail->setTextFormat(Qt::PlainText);
        detail->setWordWrap(true);
        layout->addWidget(detail);
        layout->addWidget(progress);
        layout->addWidget(new QLabel("關閉佇列視窗仍會繼續。中斷後再加入相同來源及目標，可核對並續傳。"));
        auto *bar = new QHBoxLayout;
        layout->addLayout(bar);
        bar->addWidget(pause);
        bar->addWidget(stop);
        bar->addStretch();
        auto *hide = new QPushButton("隱藏");
        bar->addWidget(hide);
        pause->setEnabled(false);
        stop->setEnabled(false);
        connect(hide, &QPushButton::clicked, this, &QDialog::hide);
        connect(pause, &QPushButton::clicked, this, [this] {
            const bool resume = job.isSuspending() || job.isSuspended();
            job.setSuspended(!resume);
            pause->setText(resume ? "暫停" : "繼續");
            table->item(next, 2)->setText(resume ? "進行中" : "暫停中");
        });
        connect(stop, &QPushButton::clicked, this, [this] {
            job.cancel();
            job.resume();
            stop->setEnabled(false);
            pause->setEnabled(false);
        });
        connect(&job, &QFutureWatcherBase::progressValueChanged, progress, &QProgressBar::setValue);
        connect(&job, &QFutureWatcherBase::progressTextChanged, detail, &QLabel::setText);
        connect(&job, &QFutureWatcherBase::finished, this, [this] {
            const QString error = job.isCanceled() ? "已中斷" : job.result();
            const QString status = error.isEmpty() ? "已完成" : error;
            table->item(next, 2)->setText(status);
            table->item(next, 2)->setToolTip(status);
            detail->setText(status);
            if (error.isEmpty())
                progress->setValue(1000);
            pause->setEnabled(false);
            stop->setEnabled(false);
            ++next;
            startNext();
        });
    }

    ~CopyQueue() override
    {
        job.cancel();
        job.resume();
    }

    void enqueue(const QStringList &paths, const QString &destination)
    {
        const bool idle = next == table->rowCount();
        for (const auto &file : paths) {
            const int row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem(file));
            table->setItem(row, 1, new QTableWidgetItem(destination));
            table->setItem(row, 2, new QTableWidgetItem("排隊中"));
        }
        if (idle)
            startNext();
    }
};

void showCopyQueue(QMainWindow *window, const QStringList &files, const QString &suggestedFolder)
{
    QString dest;
    if (!files.isEmpty()) {
        dest = QFileDialog::getExistingDirectory(window, "選擇複製目標資料夾", suggestedFolder);
        if (dest.isEmpty())
            return;
    }
    auto *queue = static_cast<CopyQueue *>(window->findChild<QDialog *>("rfCopyQueue"));
    if (!queue)
        queue = new CopyQueue(window);
    queue->show();
    queue->raise();
    if (!files.isEmpty())
        queue->enqueue(files, dest);
}
