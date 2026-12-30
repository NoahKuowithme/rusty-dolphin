#include "analysis.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <QMap>
#include <QHash>
#include <QFile>
#include <vector>
#include <filesystem>

namespace fs = std::filesystem;

static bool cancelled(uintptr_t ctx)
{
    return reinterpret_cast<std::atomic_bool *>(ctx)->load();
}

QList<int> Report::matching(const QString &query) const
{
    const auto needle = query.toCaseFolded();
    QList<int> matches;
    if (needle.size() < 2) {
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i].other.contains(needle))
                matches << i;
    } else {
        if (!pairs)
            return {};
        size_t length;
        const int *hits = rf_candidates(pairs.get(), needle.utf16(), needle.size(), &length);
        for (size_t i = 0; i < length; ++i)
            if (rows[hits[i]].other.contains(needle))
                matches << hits[i];
    }
    return matches;
}

static QString digest(const QString &path, const Stop &stop)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!*stop) {
        auto block = f.read(1024 * 1024);
        if (f.error() != QFile::NoError)
            return {};
        if (block.isEmpty())
            return QString::fromLatin1(hash.result().toHex());
        hash.addData(block);
    }
    return {};
}

static QString difference(const QFileInfo &a, const QFileInfo &b, const Stop &stop)
{
    if (a.isSymLink() || b.isSymLink())
        return a.isSymLink() && b.isSymLink() && a.readSymLink() == b.readSymLink()
            ? QString() : "連結不同";
    if (a.isDir() && b.isDir())
        return {};
    if (!a.isFile() || !b.isFile())
        return "類型不同";
    if (a.size() != b.size())
        return "大小不同";
    const auto delta = a.lastModified().toMSecsSinceEpoch() - b.lastModified().toMSecsSinceEpoch();
    if (qAbs(delta) > 2000)
        return delta > 0 ? "目前欄較新" : "另一欄較新";
    const int same = rf_equal(QFile::encodeName(a.filePath()), QFile::encodeName(b.filePath()),
                              cancelled, uintptr_t(stop.get()));
    return same < 0 ? "無法讀取" : same ? QString() : "內容不同";
}

Report analyze(Task task, const QStringList &roots, const Stop &stop)
{
    Report report;
    QMap<QString, QFileInfo> sides[2];
    QMap<QString, qint64> totals;
    QMap<qint64, QStringList> sizes;
    if (task == Task::Search)
        report.pairs.reset(rf_index(), rf_free);
    auto visit = [&](const QFileInfo &f, int side, const QDir &base) {
        auto path = f.absoluteFilePath();
        auto relative = base.relativeFilePath(path);
        if (task == Task::Compare) {
            sides[side].insert(relative, f);
        } else if (f.isFile() && !f.isSymLink()) {
            sizes[f.size()].append(path);
        }
    };
    for (int i = 0; i < roots.size() && !*stop; ++i) {
        const QString root = roots.at(i);
        QFileInfo fi(root);
        if (task == Task::Checksums) {
            if (!fi.isFile() || fi.isSymLink()) {
                ++report.unreadable;
                continue;
            }
            auto hash = digest(root, stop);
            if (hash.isEmpty())
                ++report.unreadable;
            else
                report.rows.append({root, hash, {}, fi.size()});
            continue;
        }
        if (!fi.isDir()) {
            if (task == Task::Duplicates && fi.isFile())
                visit(fi, i, fi.dir());
            else
                ++report.unreadable;
            continue;
        }
        QDir base(root);
        if (task == Task::Usage || task == Task::Search) {
            const QString prefix = QDir::cleanPath(base.absolutePath());
            const qsizetype start = prefix == "/" ? 1 : prefix.size() + 1;
            auto accept = [&](const unsigned char *p, size_t len, uint8_t flags, uint64_t bytes) {
                if (flags & 4) {
                    ++report.unreadable;
                    return;
                }
                const auto path = QFile::decodeName(QByteArray::fromRawData(reinterpret_cast<const char *>(p), len));
                if (task == Task::Usage) {
                    if (!(flags & 1)) {
                        const auto slash = path.indexOf('/', start);
                        totals[slash < 0 ? path : path.left(slash)] += qint64(bytes);
                    }
                    return;
                }
                const auto name = path.sliced(path.lastIndexOf('/') + 1).toCaseFolded();
                if (!rf_add(report.pairs.get(), name.utf16(), name.size(), report.rows.size())) {
                    *stop = true;
                    return;
                }
                report.rows.append({path, flags & 2 ? "資料夾" : "檔案", name, qint64(bytes)});
            };
            auto errors = rf_walk(QFile::encodeName(prefix), cancelled, uintptr_t(stop.get()),
                [](uintptr_t ctx, const unsigned char *p, size_t len, uint8_t flags, uint64_t size) {
                    (*reinterpret_cast<decltype(accept) *>(ctx))(p, len, flags, size);
                }, uintptr_t(&accept));
            if (errors < 0)
                return {};
            report.unreadable += errors;
            continue;
        }
        std::error_code ec;
        fs::recursive_directory_iterator it(fs::path(QFile::encodeName(root).constData()), ec), end;
        if (ec)
            ++report.unreadable;
        while (it != end && !*stop) {
            const auto path = QFile::decodeName(it->path().c_str());
            if (!QFileInfo(path).isReadable() && QFileInfo(path).isDir()) {
                ++report.unreadable;
                it.disable_recursion_pending();
            }
            visit(QFileInfo(path), i, base);
            it.increment(ec);
            if (ec)
                ++report.unreadable;
        }
    }
    if (*stop)
        return {};
    if (task == Task::Compare) {
        for (const auto &[name, f] : std::as_const(sides[0]).asKeyValueRange()) {
            if (*stop)
                return {};
            const auto peer = sides[1].take(name);
            const QString status = peer.filePath().isEmpty() ? "只有目前欄" : difference(f, peer, stop);
            if (!status.isEmpty())
                report.rows.append({f.filePath(), status, peer.filePath(), f.isFile() ? f.size() : 0});
        }
        for (const auto &f : std::as_const(sides[1]))
            report.rows.append({{}, "只有另一欄", f.filePath(), f.isFile() ? f.size() : 0});
    } else if (task == Task::Usage) {
        for (const auto &[path, size] : std::as_const(totals).asKeyValueRange())
            report.rows.append({path, QFileInfo(path).isDir() ? "資料夾" : "檔案", {}, size});
    } else if (task == Task::Duplicates) {
        int number = 0;
        for (const auto &[size, paths] : std::as_const(sizes).asKeyValueRange()) {
            if (paths.size() < 2)
                continue;
            QList<QByteArray> names;
            for (const auto &p : paths)
                names << QFile::encodeName(p);
            std::vector<const char *> inputs;
            for (const auto &name : std::as_const(names))
                inputs.push_back(name.constData());
            std::vector<int64_t> ids(inputs.size());
            if (!rf_groups(inputs.data(), inputs.size(), ids.data(), cancelled, uintptr_t(stop.get())))
                return {};
            QMap<int64_t, QStringList> groups;
            for (size_t i = 0; i < ids.size(); ++i) {
                if (ids[i] < 0)
                    ++report.unreadable;
                else if (ids[i])
                    groups[ids[i]] << paths.at(i);
            }
            for (const auto &group : std::as_const(groups)) {
                if (group.size() < 2)
                    continue;
                ++number;
                for (const auto &path : group)
                    report.rows.append({path, QString("第 %1 組（%2 份）").arg(number).arg(group.size()), {}, size});
            }
        }
    }
    if (task == Task::Usage || task == Task::Duplicates)
        std::stable_sort(report.rows.begin(), report.rows.end(),
                         [](const Row &a, const Row &b) { return a.size > b.size; });
    return report;
}
