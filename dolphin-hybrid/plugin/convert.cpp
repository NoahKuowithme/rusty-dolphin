#include "tools.h"
#include <QApplication>
#include <QDialog>
#include <QFutureWatcher>
#include <QImageReader>
#include <QLabel>
#include <QMenu>
#include <QMimeDatabase>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <fcntl.h>
#include <stdio.h>

static QStringList formats(const QString &path)
{
    const QFileInfo f(path);
    if (!f.isFile())
        return {};
    QString ext = f.suffix().toLower();
    auto mime = QMimeDatabase().mimeTypeForFile(f, QMimeDatabase::MatchExtension).name();
    QStringList options;
    if (ext == "pdf")
        options = {"png", "jpg", "txt"};
    else if (mime.startsWith("image/"))
        options = {"png", "jpg", "webp", "avif", "bmp", "tiff", "ico", "pdf"};
    else if (mime.startsWith("video/"))
        options = {"mp4", "webm", "mp3", "wav", "gif", "png"};
    else if (mime.startsWith("audio/"))
        options = {"mp3", "wav", "flac", "ogg", "opus", "m4a"};
    else if (QStringList{"zip","rar","7z","tar","tgz","gz","bz2","xz","zst","iso"}.contains(ext))
        options = {"zip", "7z", "tar.zst"};
    else if (QStringList{"csv","tsv","ods","xlsx","json"}.contains(ext))
        options = {"xlsx", "ods", "csv", "tsv", "html", "json", "md"};
    else if (QStringList{"txt","md","html","htm"}.contains(ext))
        options = {"pdf", "docx", "txt", "html"};
    else if (ext == "docx" || ext == "odt")
        options = {"txt"};
    options.removeAll(ext);
    if (f.fileName().endsWith(".tar.zst", Qt::CaseInsensitive))
        options.removeAll("tar.zst");
    return options;
}

static bool imagePdf(const QStringList &files, const QString &output)
{
    QPdfWriter pdf(output);
    pdf.setResolution(144);
    QPainter painter(&pdf);
    if (!painter.isActive())
        return false;
    bool first = true;
    for (const auto &file : files) {
        QImageReader reader(file);
        reader.setAutoTransform(true);
        const QSize page(pdf.width(), pdf.height());
        if (reader.size().isValid())
            reader.setScaledSize(reader.size().scaled(page, Qt::KeepAspectRatio));
        const auto image = reader.read();
        if (image.isNull() || (!first && !pdf.newPage()))
            return false;
        first = false;
        QRect target(QPoint(), image.size().scaled(page, Qt::KeepAspectRatio));
        target.moveCenter(QPoint(page.width() / 2, page.height() / 2));
        painter.drawImage(target, image);
    }
    return painter.end();
}

class LocalText : public QTextDocument {
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

QString convertOne(const QStringList &inputs, const QString &format)
{
    const auto input = inputs.first();
    QFileInfo file(input);
    QTemporaryDir temp(file.dir().filePath(".rf-XXXXXX"));
    if (!temp.isValid())
        return temp.errorString();
    const auto stem = file.completeBaseName();
    const auto base = temp.filePath(stem);
    const auto output = base + "." + format;
    const auto type = QMimeDatabase().mimeTypeForFile(file, QMimeDatabase::MatchExtension).name();
    QString program;
    QStringList args;
    if (file.suffix().toLower() == "pdf") {
        if (format == "txt") {
            program = "/usr/bin/pdftotext";
            args = {input, output};
        } else {
            program = "/usr/bin/pdftoppm";
            args = {format == "png" ? "-png" : "-jpeg", "-r", "144", input, base};
        }
    } else if (type.startsWith("image/")) {
        if (format == "pdf") {
            if (!imagePdf(inputs, output))
                return "無法產生 PDF";
        } else {
            QImageReader reader(input);
            reader.setAutoTransform(true);
            const auto image = reader.read();
            if (image.isNull() || !image.save(output, nullptr, 92))
                return "圖片解碼或編碼失敗";
        }
    } else if (type.startsWith("audio/") || type.startsWith("video/")) {
        program = "/usr/bin/ffmpeg";
        args = {"-nostdin", "-n", "-v", "error", "-protocol_whitelist", "file", "-i", input};
        if (format == "png")
            args << "-frames:v" << "1";
        if (QStringList{"mp3","wav","flac","ogg","opus","m4a"}.contains(format))
            args << "-vn";
        args << output;
    } else if (QStringList{"zip","7z","tar.zst"}.contains(format)) {
        program = "/usr/bin/bsdtar";
        args = {"-caf", output, "@" + input};
    } else {
        QString source = input;
        auto ext = file.suffix().toLower();
        if (QStringList{"txt","md","html","htm"}.contains(ext)) {
            QFile text(input);
            if (!text.open(QFile::ReadOnly))
                return text.errorString();
            LocalText doc;
            const auto content = QString::fromUtf8(text.readAll());
            if (ext == "md")
                doc.setMarkdown(content);
            else if (ext == "html" || ext == "htm")
                doc.setHtml(content);
            else
                doc.setPlainText(content);
            if (format == "pdf") {
                QPdfWriter pdf(output);
                doc.print(&pdf);
            } else {
                if (format == "docx") {
                    QDir(temp.path()).mkdir("input");
                    source = temp.filePath("input/content.txt");
                }
                QFile out(format == "docx" ? source : output);
                const auto bytes = (format == "html" ? doc.toHtml() : doc.toPlainText()).toUtf8();
                if (!out.open(QFile::WriteOnly | QFile::NewOnly) || out.write(bytes) != bytes.size())
                    return out.errorString();
            }
        }
        if (!QFileInfo::exists(output)) {
            QFile script(":/rftools/documents.py");
            if (!script.open(QFile::ReadOnly))
                return script.errorString();
            program = "/usr/bin/python3";
            args = {"-I", "-c", QString::fromUtf8(script.readAll()), source, output};
        }
    }
    if (!program.isEmpty()) {
        QProcess process;
        process.setStandardInputFile(QProcess::nullDevice());
        process.start(program, args);
        if (!process.waitForStarted() || !process.waitForFinished(-1) ||
            process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            const QString message = QString::fromLocal8Bit(process.readAllStandardError()).left(250);
            return message.isEmpty() ? "轉檔失敗，請檢查輸入格式。" : message;
        }
    }
    const auto files = QDir(temp.path()).entryInfoList(QDir::Files | QDir::NoSymLinks | QDir::Hidden);
    if (files.isEmpty())
        return "沒有產生輸出檔案。";
    QStringList results;
    for (const auto &part : files) {
        QString dest = file.dir().filePath(part.fileName());
        if (QFileInfo::exists(dest) || QFileInfo(dest).isSymLink())
            return "目標已存在，已跳過：" + dest;
        results << dest;
    }
    for (int i = 0; i < files.size(); ++i) {
        if (::renameat2(AT_FDCWD, QFile::encodeName(files[i].filePath()), AT_FDCWD,
                        QFile::encodeName(results[i]), RENAME_NOREPLACE) != 0)
            return "無法輸出：" + results[i] + "  " + QString::fromLocal8Bit(strerror(errno));
    }
    return "已建立：" + results.join("\n");
}

void addConversions(QMenu *menu, QWidget *window, const QStringList &paths)
{
    auto *sub = menu->addMenu(QIcon::fromTheme("document-export"), "轉換格式");
    auto options = paths.isEmpty() ? QStringList{} : formats(paths.first());
    bool allImages = true;
    for (const auto &path : paths) {
        if (options.isEmpty())
            break;
        const auto current = formats(path);
        options.removeIf([&](const QString &fmt) { return !current.contains(fmt); });
        allImages &= QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).name().startsWith("image/");
    }
    sub->setEnabled(!options.isEmpty());
    for (const auto &fmt : options) {
        const bool merge = fmt == "pdf" && allImages && paths.size() > 1;
        sub->addAction(merge ? "合併為 PDF" : fmt.toUpper(), [=] {
            auto *dialog = new QDialog(window);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->resize(610, 280);
            dialog->setWindowTitle("轉換格式");
            auto *layout = new QVBoxLayout(dialog);
            auto *box = new QPlainTextEdit;
            box->setReadOnly(true);
            box->setPlainText(paths.join('\n'));
            layout->addWidget(new QLabel("輸出至原資料夾，遇到同名檔案時跳過。"));
            layout->addWidget(box);
            auto *go = new QPushButton("轉成 " + fmt.toUpper());
            layout->addWidget(go);
            QObject::connect(go, &QPushButton::clicked, [=] {
                go->setEnabled(false);
                box->setPlainText("轉換中，關閉視窗後仍會在背景執行。");
                auto *job = new QFutureWatcher<QString>(dialog);
                QObject::connect(job, &QFutureWatcherBase::finished, dialog, [=] {
                    box->setPlainText(job->result());
                    go->setText("完成");
                });
                job->setFuture(QtConcurrent::run([=]() -> QString {
                    if (merge)
                        return convertOne(paths, fmt);
                    QStringList results;
                    for (const auto &path : paths)
                        results << path + "\n" + convertOne({path}, fmt);
                    return results.join("\n\n");
                }));
            });
            dialog->show();
        });
    }
}
