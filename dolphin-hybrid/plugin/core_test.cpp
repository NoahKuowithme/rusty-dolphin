#include "analysis.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QTemporaryDir>
#include <unistd.h>

#define CHECK(condition) do { if (!(condition)) qFatal("line %d: %s", __LINE__, #condition); } while (false)

int main()
{
    QTemporaryDir dir(QDir::current().filePath("core-test-XXXXXX"));
    dir.setAutoRemove(false);
    CHECK(dir.isValid());
    const auto left = dir.filePath("left");
    const auto right = dir.filePath("right");
    const auto tree = dir.filePath("tree");
    CHECK(QDir().mkpath(left) && QDir().mkpath(right) && QDir().mkpath(tree + "/子目錄"));
    auto write = [](const QString &path, const QByteArray &bytes, int seconds = 0) {
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        CHECK(f.write(bytes) == bytes.size() && f.flush());
        CHECK(f.setFileTime(QDateTime::fromSecsSinceEpoch(1700000000 + seconds), QFile::FileModificationTime));
    };

    const auto stop = std::make_shared<std::atomic_bool>(false);
    const QByteArray prefix(1024 * 1024, '\0');
    for (const auto &base : {left, right}) {
        write(base + "/equal", "same");
        write(base + "/不同", prefix + (base == left ? 'A' : 'B'));
        write(base + "/size", base == left ? "a" : "ab");
        write(base + "/new", "x", base == left ? 3 : 0);
    }
    write(left + "/a", "");
    write(right + "/b", "");
    auto comparison = analyze(Task::Compare, {left, right}, stop);
    CHECK(comparison.unreadable == 0 && comparison.rows.size() == 5);
    QMap<QString, QString> status;
    for (const auto &r : comparison.rows)
        status[r.path.isEmpty() ? r.other : r.path] = r.status;
    CHECK(status[left + "/不同"] == "內容不同");
    CHECK(status[left + "/size"] == "大小不同");
    CHECK(status[left + "/new"] == "目前欄較新");
    CHECK(status[left + "/a"] == "只有目前欄");
    CHECK(status[right + "/b"] == "只有另一欄");

    const auto a = tree + "/子目錄/AbAb音樂.txt";
    const auto b = tree + "/.hidden";
    const auto hard = tree + "/hard";
    const auto sym = tree + "/sym";
    write(a, "123");
    write(b, "123");
    write(tree + "/子目錄/single", "124");
    CHECK(::link(QFile::encodeName(a), QFile::encodeName(hard)) == 0);
    CHECK(QFile::link(a, sym));
    auto dup = analyze(Task::Duplicates, {tree, a}, stop);
    CHECK(dup.unreadable == 0 && dup.rows.size() == 2);
    CHECK(dup.rows[0].status == dup.rows[1].status);
    CHECK((dup.rows[0].path == b) != (dup.rows[1].path == b));
    for (const auto &r : dup.rows)
        CHECK(r.size == 3 && (r.path == a || r.path == hard || r.path == b));
    CHECK(analyze(Task::Duplicates, {left, right}, stop).rows.size() == 6);

    auto usage = analyze(Task::Usage, {tree}, stop);
    CHECK(usage.unreadable == 0 && usage.rows.size() == 3);
    CHECK(usage.rows[0].path == tree + "/子目錄" && usage.rows[0].size == 6);
    CHECK(usage.rows[1].size == 3 && usage.rows[2].size == 3);

    auto search = analyze(Task::Search, {tree}, stop);
    CHECK(search.unreadable == 0 && search.rows.size() == 6);
    CHECK(search.matching("").size() == 6 && search.matching("absent").isEmpty());
    for (const auto &query : {"AB", "ab音", "音", "TXT"}) {
        auto hits = search.matching(query);
        CHECK(hits.size() == 1 && search.rows.at(hits.first()).path == a);
    }
    CHECK(search.matching(".HID").size() == 1);
    CHECK(search.matching("子目").size() == 1);
    CHECK(analyze(Task::Search, {dir.filePath("missing")}, stop).unreadable == 1);
    *stop = true;
    for (auto task : {Task::Compare, Task::Duplicates, Task::Usage, Task::Search})
        CHECK(analyze(task, {left, right}, stop).rows.isEmpty());
    qInfo("Compare, Duplicates, Usage, Search and cancellation passed. Fixtures: %s", qPrintable(dir.path()));
}
