#include "core.h"
#include "analysis.h"
#include "archiveedit.h"
#include "copyqueue.h"
#include "tools.h"
#include <QAbstractButton>
#include <QDialog>
#include <QScreen>
#include <QThread>
#include <QApplication>
#include <QImage>
#include <QProcess>
#include <QFile>
#include <QDir>
#include <QTemporaryDir>
#include <QDebug>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) qFatal("Failed at %d: %s", __LINE__, #c); } while(0)

QString convertOne(const QStringList &, const QString &);

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto a = dir.filePath("甲 A"), b = dir.filePath("B");
    CHECK(QDir().mkpath(a + "/sub"));
    CHECK(QDir().mkpath(b + "/sub"));
    auto write = [](const QString &path, const QByteArray &data) {
        QFile file(path);
        CHECK(file.open(QIODevice::NewOnly | QIODevice::WriteOnly));
        CHECK(file.write(data) == data.size());
    };
    write(a + "/sub/same", "abc");
    write(b + "/sub/same", "abc");
    write(a + "/note", "123");
    write(b + "/note", "456");
    write(a + "/only", "1234");
    write(b + "/extra", "1");
    auto stop = std::make_shared<std::atomic_bool>(false);
    auto run = [&](Task t, QStringList roots) { return analyze(t, roots, stop); };
    auto diff = run(Task::Compare, {a, b});
    CHECK(!diff.unreadable && diff.rows.size() == 3);
    CHECK(diff.rows[0].status == "內容不同");
    CHECK(diff.rows[1].status == "只有目前欄");
    CHECK(diff.rows[2].status == "只有另一欄");
    auto usage = run(Task::Usage, {a});
    CHECK(usage.rows.size() == 3 && usage.rows.first().size == 4 && usage.rows.last().size == 3);
    const auto index = run(Task::Search, {a});
    CHECK(index.matching("NOTE").size() == 1);
    CHECK(index.matching("n").size() == 2);
    CHECK(index.matching("sub/").isEmpty());
    CHECK(index.matching("").size() == 4);
    CHECK(run(Task::Checksums, {a + "/sub/same"}).rows.first().status ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(QFile::link(a, a + "/sub/loop"));
    CHECK(link(QFile::encodeName(a + "/note"), QFile::encodeName(a + "/hardlink")) == 0);
    CHECK(run(Task::Duplicates, {a}).rows.isEmpty());
    CHECK(run(Task::Duplicates, {a, b}).rows.size() == 2);
    CHECK(run(Task::Checksums, {a + "/missing"}).unreadable == 1);
    *stop = true;
    CHECK(run(Task::Compare, {a, b}).rows.isEmpty());
    *stop = false;
    qInfo() << "Folder operations OK";
    auto convert = [&](const QString &source, const QString &format) {
        auto result = convertOne({a + "/" + source}, format);
        qInfo().noquote() << result;
        CHECK(result.startsWith("已建立"));
    };
    auto read = [&](const QString &name) {
        QFile f(a + "/" + name);
        CHECK(f.open(QFile::ReadOnly));
        return f.readAll();
    };
    write(a + "/資料.csv", "a,b\n1,\"兩,個\"\n");
    CHECK(run(Task::Search, {a}).matching("資料").size() == 1);
    convert("資料.csv", "xlsx");
    convert("資料.xlsx", "ods");
    convert("資料.ods", "tsv");
    CHECK(read("資料.tsv").contains("兩,個"));
    convert("資料.csv", "json");
    convert("資料.json", "html");
    convert("資料.json", "md");
    CHECK(read("資料.html").contains("兩,個") && read("資料.md").contains("兩,個"));
    write(a + "/A B.md", "# 標題\n\nHello world");
    convert("A B.md", "docx");
    convert("A B.docx", "txt");
    CHECK(read("A B.txt").contains("Hello world"));
    convert("A B.txt", "pdf");
    CHECK(read("A B.pdf").startsWith("%PDF"));
    convert("A B.pdf", "png");
    auto existing = read("A B.pdf");
    CHECK(convertOne({a + "/A B.txt"}, "pdf").contains("已存在"));
    CHECK(read("A B.pdf") == existing);
    QImage pic(64, 56, QImage::Format_RGB32);
    pic.fill(Qt::blue);
    CHECK(pic.save(a + "/img.png"));
    convert("img.png", "jpg");
    convert("img.png", "webp");
    CHECK(convertOne({a + "/img.png", a + "/img.jpg"}, "pdf").startsWith("已建立"));
    CHECK(QProcess::execute("/usr/bin/bsdtar", {"-cf", a + "/archive.tar", "-C", a, "note"}) == 0);
    convert("archive.tar", "zip");
    convert("archive.zip", "7z");
    convert("archive.7z", "tar.zst");
    for (const auto &fmt : QStringList{"zip", "7z", "tar.zst", "tar.gz"}) {
        const auto input = a + "/archive." + (fmt == "tar.gz" ? "tar" : fmt);
        const auto output = a + "/新增." + fmt;
        const auto original = readArchive(input);
        CHECK(original.error.isEmpty() && original.paths == QStringList{"note"});
        const auto error = saveArchive(input, output, original.paths, {"資料/改名.txt"}, {{a + "/only", "第二份.txt"}});
        if (!error.isEmpty())
            qWarning() << error;
        CHECK(error.isEmpty());
        const auto entries = readArchive(output);
        CHECK(entries.error.isEmpty() && entries.paths.contains("資料/改名.txt") && entries.paths.contains("第二份.txt"));
        for (const auto &path : entries.paths) {
            QProcess check;
            check.start("/usr/bin/bsdtar", {"-xOf", output, path});
            CHECK(check.waitForFinished() && check.exitCode() == 0);
            CHECK(check.readAllStandardOutput() == (path == "第二份.txt" ? "1234" : "123"));
        }
        CHECK(!saveArchive(input, output, original.paths, original.paths, {}).isEmpty());
        CHECK(readArchive(input).paths == original.paths);
    }
    CHECK(!saveArchive(a + "/archive.zip", a + "/bad.zip", {"note"}, {"../bad"}, {}).isEmpty());
    CHECK(!saveArchive(a + "/archive.zip", a + "/bad.zip", {"note"}, {"a"}, {{a + "/only", "a"}}).isEmpty());
    CHECK(!QFileInfo::exists(a + "/bad.zip"));
    qInfo() << "Archive edits OK";
    const auto dest = dir.filePath("目的地");
    CHECK(QDir().mkpath(dest));
    const QByteArray payload = QByteArray(1024 * 1024, 'A') + QByteArray(1024 * 1024 + 21, 'B');
    write(a + "/大檔", payload);
    auto interrupt = [](qint64 done, qint64, const QString &) { return done < 1024 * 1024; };
    auto proceed = [](qint64, qint64, const QString &) { return true; };
    CHECK(copyPath(a + "/大檔", dest, interrupt) == "已中斷");
    CHECK(!QFileInfo::exists(dest + "/大檔"));
    const auto parts = QDir(dest).entryInfoList({"*.part"}, QDir::Hidden | QDir::Files);
    CHECK(parts.size() == 1 && parts.first().size() == 1024 * 1024);
    bool resumed = false;
    CHECK(copyPath(a + "/大檔", dest, [&](qint64 n, qint64, const QString &msg) {
        if (n == 1024 * 1024 && msg.startsWith("續傳"))
            resumed = true;
        return true;
    }).isEmpty());
    CHECK(resumed && !QFileInfo::exists(parts.first().filePath()));
    QFile result(dest + "/大檔");
    CHECK(result.open(QFile::ReadOnly) && result.readAll() == payload);
    CHECK(copyPath(b, dest, proceed).isEmpty());
    CHECK(QFileInfo(dest + "/B/sub/same").size() == 3);
    CHECK(!copyPath(b, b + "/sub", proceed).isEmpty());
    write(dest + "/note", "xyz");
    CHECK(!copyPath(a + "/note", dest, proceed).isEmpty());
    QFile unchanged(dest + "/note");
    CHECK(unchanged.open(QFile::ReadOnly) && unchanged.readAll() == "xyz");
    qInfo() << "Resume, tree and collision tests OK";
    CHECK(QProcess::execute("/usr/bin/ffmpeg", {"-v", "error", "-f", "lavfi", "-i", "anullsrc", "-t", "0.2", a + "/quiet.wav"}) == 0);
    convert("quiet.wav", "flac");
    CHECK(read("quiet.flac").startsWith("fLaC"));
    qInfo() << "Conversion tests OK";
    const QString track = a + "/封面.mp3";
    CHECK(QProcess::execute("/usr/bin/ffmpeg", {"-v", "error", "-i", a + "/quiet.wav", "-i", a + "/img.png",
          "-map", "0:a", "-map", "1:v", "-c:v", "copy", "-metadata:s:v", "comment=Cover (front)", track}) == 0);
    QImage rustCover;
    CHECK(rf_cover(QFile::encodeName(track), 128, [](uintptr_t ctx, const unsigned char *p, size_t len) {
        *reinterpret_cast<QImage *>(ctx) = QImage::fromData(p, int(len), "PNG");
    }, uintptr_t(&rustCover)));
    CHECK(!rustCover.isNull() && rustCover.width() <= 128 && rustCover.height() <= 128);
    pic.fill(Qt::green);
    CHECK(pic.save(a + "/Cover.png"));
    QWidget host;
    host.show();
    auto checkPreview = [&](const QString &path, QColor expected) {
        preview(&host, {path});
        auto *overlay = host.findChild<QDialog *>("rfPreview");
        CHECK(overlay);
        auto *full = overlay->findChild<QAbstractButton *>("rfFull");
        auto *close = overlay->findChild<QAbstractButton *>("rfClose");
        bool cover = false;
        for (int i = 0; i < 60 && !cover; ++i) {
            app.processEvents();
            auto shot = overlay->grab().toImage();
            cover = shot.pixelColor(shot.rect().center()) == expected;
            QThread::msleep(20);
        }
        const auto target = host.screen()->availableGeometry().size() * .85;
        const bool frameless = overlay->windowFlags().testFlag(Qt::FramelessWindowHint);
        qInfo() << "preview" << overlay->size() << "expected" << target << "frameless" << frameless << "cover" << cover;
        CHECK(overlay->size() == target && frameless && cover && full && close);
        full->click();
        app.processEvents();
        CHECK(overlay->isFullScreen());
        full->click();
        app.processEvents();
        CHECK(!overlay->isFullScreen() && overlay->size() == target);
        close->click();
        CHECK(!overlay->isVisible());
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    checkPreview(track, Qt::blue);
    checkPreview(a + "/quiet.flac", Qt::green);
}
