#include "core.h"
#include "tools.h"
#include <QAudioOutput>
#include <QDialog>
#include <QDirIterator>
#include <QFile>
#include <QFutureWatcher>
#include <QImageReader>
#include <QLabel>
#include <QMediaPlayer>
#include <QMediaMetaData>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QToolButton>
#include <QWindow>
#include <taglib/fileref.h>
#include <taglib/tvariant.h>
#include <QMimeDatabase>
#include <QPdfDocument>
#include <QPdfView>
#include <QProcess>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QVBoxLayout>
#include <QVideoWidget>
#include <QtConcurrentRun>
#include <archive.h>
#include <archive_entry.h>

static QString listing(const QString &path)
{
    QStringList lines;
    constexpr int limit = 1500;
    if (QFileInfo(path).isDir()) {
        QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot);
        while (lines.size() < limit && it.hasNext()) {
            const auto file = it.nextFileInfo();
            lines << file.fileName() + (file.isDir() ? "/" : "");
        }
        lines.sort(Qt::CaseInsensitive);
    } else if (QStringList{"docx", "odt", "xlsx", "ods"}.contains(QFileInfo(path).suffix().toLower())) {
        QFile script(":/rftools/documents.py");
        if (!script.open(QFile::ReadOnly))
            return script.errorString();
        QProcess process;
        process.start("/usr/bin/python3", {"-I", "-c", QString::fromUtf8(script.readAll()), path});
        if (!process.waitForFinished(10000) || process.exitCode() != 0)
            return "無法預覽此文件。";
        return QString::fromUtf8(process.readAllStandardOutput());
    } else {
        std::unique_ptr<archive, decltype(&archive_read_free)> ar(archive_read_new(), archive_read_free);
        archive_read_support_filter_all(ar.get());
        archive_read_support_format_all(ar.get());
        if (archive_read_open_filename(ar.get(), QFile::encodeName(path), 65536) == ARCHIVE_OK) {
            archive_entry *entry;
            while (lines.size() < limit && archive_read_next_header(ar.get(), &entry) == ARCHIVE_OK)
                lines << QString::fromUtf8(archive_entry_pathname(entry));
            if (archive_errno(ar.get()))
                lines << QString::fromUtf8(archive_error_string(ar.get()));
        } else {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return file.errorString();
            const auto data = file.read(256 * 1024);
            if (data.contains('\0'))
                return "無法直接預覽此檔案類型。";
            return QString::fromUtf8(data) + (file.atEnd() ? "" : "\n…（僅顯示前 256 KiB）");
        }
    }
    if (lines.size() == limit)
        lines << "…（僅顯示前 1,500 筆）";
    return lines.isEmpty() ? "沒有項目" : lines.join('\n');
}

static QImage albumCover(const QString &path)
{
    QImage cover;
    rf_cover(QFile::encodeName(path), 1600, [](uintptr_t ctx, const unsigned char *data, size_t len) {
        *reinterpret_cast<QImage *>(ctx) = QImage::fromData(data, int(len), "PNG");
    }, uintptr_t(&cover));
    if (!cover.isNull())
        return cover;
    const TagLib::FileRef track(QFile::encodeName(path).constData(), false);
    QImage other;
    if (!track.isNull()) {
        const auto images = track.complexProperties("PICTURE");
        for (const auto &entry : images) {
            const auto bytes = entry["data"].toByteVector();
            const auto image = QImage::fromData(reinterpret_cast<const uchar *>(bytes.data()), bytes.size());
            if (image.isNull())
                continue;
            if (entry["pictureType"].toString() == "Front Cover")
                return image;
            if (other.isNull())
                other = image;
        }
    }
    if (!other.isNull())
        return other;
    const QDir folder = QFileInfo(path).dir();
    const auto names = folder.entryList({"cover.*", "folder.*", "front.*", "albumart.*"}, QDir::Files | QDir::Readable);
    for (const auto &name : names) {
        if (!QStringList{"jpg", "jpeg", "png", "webp", "avif"}.contains(QFileInfo(name).suffix().toLower()))
            continue;
        QImageReader reader(folder.filePath(name));
        reader.setAutoTransform(true);
        auto image = reader.read();
        if (!image.isNull())
            return image;
    }
    return {};
}

class Artwork : public QWidget {
    QImage image;
    QString placeholder;

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        if (image.isNull()) {
            painter.setPen(QColor("#acb5c0"));
            painter.drawText(rect(), Qt::AlignCenter, placeholder);
            return;
        }
        QRect target(QPoint(), image.size().scaled(size(), Qt::KeepAspectRatio));
        target.moveCenter(rect().center());
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target, image);
    }

public:
    Artwork(QWidget *parent, const QString &path, bool album) : QWidget(parent)
    {
        auto *job = new QFutureWatcher<QImage>(this);
        connect(job, &QFutureWatcher<QImage>::finished, this, [this, job, album] {
            image = job->result();
            if (image.isNull())
                placeholder = album ? "沒有專輯封面" : "無法解碼圖片";
            update();
            job->deleteLater();
        });
        const QSize bounds = parent->screen()->size() * parent->screen()->devicePixelRatio();
        job->setFuture(QtConcurrent::run([path, album, bounds] {
            if (album)
                return albumCover(path);
            QImageReader reader(path);
            reader.setAutoTransform(true);
            if (reader.size().isValid() && bounds.expandedTo(reader.size()) != bounds)
                reader.setScaledSize(reader.size().scaled(bounds, Qt::KeepAspectRatio));
            return reader.read();
        }));
    }
};

static QWidget *content(const QString &path, QWidget *parent)
{
    const QFileInfo info(path);
    if (!info.isDir() && !info.isFile())
        return new QLabel("無法讀取這個項目。", parent);
    const auto type = QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).name();
    if (info.isFile() && type == "application/pdf") {
        auto *pdf = new QPdfView(parent);
        auto *doc = new QPdfDocument(pdf);
        if (doc->load(path) != QPdfDocument::Error::None) {
            delete pdf;
            return new QLabel("無法開啟 PDF，檔案可能受密碼保護。", parent);
        }
        pdf->setDocument(doc);
        pdf->setPageMode(QPdfView::PageMode::MultiPage);
        pdf->setZoomMode(QPdfView::ZoomMode::FitToWidth);
        return pdf;
    }
    if (info.isFile() && (type.startsWith("video/") || type.startsWith("audio/"))) {
        auto *box = new QWidget(parent);
        auto *layout = new QVBoxLayout(box);
        auto *player = new QMediaPlayer(box);
        auto *audio = new QAudioOutput(box);
        player->setAudioOutput(audio);
        if (type.startsWith("video/")) {
            auto *video = new QVideoWidget(box);
            layout->addWidget(video, 1);
            player->setVideoOutput(video);
        } else {
            layout->addWidget(new Artwork(box, path, true), 1);
            auto *title = new QLabel(box);
            title->setTextFormat(Qt::PlainText);
            title->setAlignment(Qt::AlignCenter);
            title->setObjectName("trackTitle");
            title->setText(info.completeBaseName());
            title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            layout->addWidget(title);
            auto *byline = new QLabel(box);
            byline->setTextFormat(Qt::PlainText);
            byline->setAlignment(Qt::AlignCenter);
            byline->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            layout->addWidget(byline);
            QObject::connect(player, &QMediaPlayer::metaDataChanged, box, [=] {
                const auto meta = player->metaData();
                const auto track = meta.stringValue(QMediaMetaData::Title);
                title->setText(track.isEmpty() ? info.completeBaseName() : track);
                QStringList labels{meta.stringValue(QMediaMetaData::ContributingArtist),
                                   meta.stringValue(QMediaMetaData::AlbumTitle)};
                labels.removeAll("");
                byline->setText(labels.join("  ·  "));
            });
        }
        auto *status = new QLabel(box);
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        status->hide();
        layout->addWidget(status);
        auto *position = new QSlider(Qt::Horizontal, box);
        layout->addWidget(position);
        auto *play = new QPushButton("播放", box);
        play->setFocusPolicy(Qt::NoFocus);
        play->setAutoDefault(false);
        layout->addWidget(play, 0, Qt::AlignCenter);
        QObject::connect(player, &QMediaPlayer::playingChanged, play, [play](bool playing) {
            play->setText(playing ? "暫停" : "播放");
        });
        QObject::connect(play, &QPushButton::clicked, player, [player] {
            player->isPlaying() ? player->pause() : player->play();
        });
        QObject::connect(player, &QMediaPlayer::durationChanged, position, &QSlider::setMaximum);
        QObject::connect(player, &QMediaPlayer::positionChanged, position, &QSlider::setValue);
        QObject::connect(position, &QSlider::sliderMoved, player, &QMediaPlayer::setPosition);
        QObject::connect(player, &QMediaPlayer::errorOccurred, status, [status, player] {
            status->setText(player->errorString());
            status->show();
        });
        player->setSource(QUrl::fromLocalFile(path));
        player->play();
        return box;
    }
    if (info.isFile() && type.startsWith("image/"))
        return new Artwork(parent, path, false);
    auto *text = new QPlainTextEdit(parent);
    text->setReadOnly(true);
    auto *job = new QFutureWatcher<QString>(text);
    QObject::connect(job, &QFutureWatcher<QString>::finished, text, [=] { text->setPlainText(job->result()); });
    job->setFuture(QtConcurrent::run(listing, path));
    return text;
}

class Preview : public QDialog {
    QStringList paths;
    int index = 0;
    QVBoxLayout layout{this};
    QWidget *page = nullptr;
    QLabel title, footer;
    QToolButton *full;

    void toggleFull()
    {
        isFullScreen() ? showNormal() : showFullScreen();
        full->setText(isFullScreen() ? "還原" : "全螢幕");
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && event->position().y() < 52 && !isFullScreen())
            windowHandle()->startSystemMove();
        else
            QDialog::mousePressEvent(event);
    }

    void showItem(int delta)
    {
        if (delta && paths.size() == 1) {
            const QFileInfo current(paths.first());
            const auto siblings = current.dir().entryInfoList(QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
            QStringList files;
            for (const auto &file : siblings)
                files << file.absoluteFilePath();
            if (files.contains(current.absoluteFilePath())) {
                index = files.indexOf(current.absoluteFilePath());
                paths = files;
            }
        }
        index = (index + delta + paths.size()) % paths.size();
        const QFileInfo file(paths.at(index));
        setWindowTitle(file.fileName() + " — 快速預覽");
        title.setText(file.fileName());
        title.setToolTip(file.fileName());
        footer.setText(QString("%1 / %2      %3").arg(index + 1).arg(paths.size()).arg(
            file.isFile() ? QLocale().formattedDataSize(file.size()) : QString()));
        delete page;
        page = content(file.absoluteFilePath(), this);
        layout.insertWidget(1, page, 1);
    }

public:
    Preview(QWidget *parent, const QStringList &files)
        : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint), paths(files)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setObjectName("rfPreview");
        const QRect area = parent->screen()->availableGeometry();
        resize(area.size() * .85);
        move(area.center() - rect().center());
        setStyleSheet(R"(
            #rfPreview { background: #14171c; border: 1px solid #404651; }
            QLabel { color: #aeb7c6; }
            #rfTitle { color: #f5f7fa; font-weight: 600; }
            #trackTitle { color: #f5f7fa; font-size: 20px; font-weight: 600; }
            QToolButton, QPushButton { color: #f3f6fa; background: #282e37;
                border: none; border-radius: 7px; padding: 7px 14px; }
            QToolButton:hover, QPushButton:hover { background: #3c4552; }
            #rfClose:hover { background: #b34048; }
            QPlainTextEdit { background: #1b2028; color: #e4ebf6; border: none; padding: 12px; }
            QSlider::groove:horizontal { height: 5px; background: #424a57; }
            QSlider::sub-page:horizontal { background: #82c3f8; }
            QSlider::handle:horizontal { background: white; width: 13px; border-radius: 6px; margin: -4px 0; }
        )");
        layout.setContentsMargins(14, 10, 14, 12);
        auto *header = new QHBoxLayout;
        layout.addLayout(header);
        auto button = [&](QString text, QString tip, auto action) {
            auto *btn = new QToolButton(this);
            btn->setText(text);
            btn->setToolTip(tip);
            btn->setAccessibleName(tip);
            btn->setFocusPolicy(Qt::NoFocus);
            connect(btn, &QToolButton::clicked, this, action);
            header->addWidget(btn);
            return btn;
        };
        button("←", "上一項", [this] { showItem(-1); });
        button("→", "下一項", [this] { showItem(1); });
        title.setObjectName("rfTitle");
        title.setTextFormat(Qt::PlainText);
        title.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        title.setAlignment(Qt::AlignCenter);
        header->addWidget(&title, 1);
        full = button("全螢幕", "切換全螢幕 (F11)", [this] { toggleFull(); });
        full->setObjectName("rfFull");
        button("✕", "關閉 (Esc)", [this] { close(); })->setObjectName("rfClose");
        footer.setTextFormat(Qt::PlainText);
        footer.setAlignment(Qt::AlignCenter);
        layout.addWidget(&footer);
        new QShortcut(Qt::Key_F11, this, [this] { toggleFull(); });
        new QShortcut(Qt::Key_Space, this, [this] { close(); });
        new QShortcut(Qt::Key_Left, this, [this] { showItem(-1); });
        new QShortcut(Qt::Key_Right, this, [this] { showItem(1); });
        showItem(0);
    }
};

void preview(QWidget *parent, QStringList paths)
{
    if (paths.isEmpty())
        return;
    if (auto *old = parent->findChild<QDialog *>("rfPreview"))
        old->close();
    (new Preview(parent, paths))->show();
}
