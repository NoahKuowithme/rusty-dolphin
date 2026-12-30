/*
 * SPDX-FileCopyrightText: 2011 Peter Penz <peter.penz19@gmail.com>
 * SPDX-FileCopyrightText: 2013 Frank Reininghaus <frank78ac@googlemail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kdirectorycontentscounterworker.h"

// Required includes for countDirectoryContents():
#if defined(Q_OS_WIN) || defined(Q_OS_HAIKU)
#include <QDir>
#else
#include <QElapsedTimer>
#include <fts.h>
#include <sys/stat.h>
#include <sys/types.h>
#endif

KDirectoryContentsCounterWorker::KDirectoryContentsCounterWorker(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<KDirectoryContentsCounterWorker::Options>();
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_HAIKU)
namespace
{
// C ABI shared with walk.rs. Only this adapter depends on the platform FTS layout.
enum class EntryKind : unsigned char { End, Cancelled, Ignore, Error, Dir, Item };

struct Entry {
    const char *name;
    size_t len;
    int level;
    long long bytes;
    long long elapsed;
};

struct Totals {
    long long size;
    int count;
    bool cancelled;
};

struct WalkContext {
    KDirectoryContentsCounterWorker *worker;
    const QString &path;
    FTS *tree;
    FTSENT *node;
    QElapsedTimer timer;
};

EntryKind nextEntry(void *context, bool skip, Entry *entry)
{
    auto &ctx = *static_cast<WalkContext *>(context);
    if (skip) {
        fts_set(ctx.tree, ctx.node, FTS_SKIP);
    }
    if (ctx.worker->stopping()) {
        return EntryKind::Cancelled;
    }
    auto *node = ctx.node = fts_read(ctx.tree);
    if (!node) {
        return EntryKind::End;
    }
    const auto info = node->fts_info;
    if (info == FTS_DC || info == FTS_DNR || info == FTS_DP) {
        return EntryKind::Ignore;
    }
    if (info == FTS_ERR) {
        return EntryKind::Error;
    }

    // Count logical bytes only for regular files with allocated blocks.
    const auto bytes = info == FTS_F && node->fts_statp->st_blocks > 0 ? node->fts_statp->st_size : 0;
    *entry = {node->fts_name, node->fts_namelen, node->fts_level, bytes, ctx.timer.elapsed()};
    return info == FTS_D ? EntryKind::Dir : EntryKind::Item;
}

void progress(void *context, int count, long long size)
{
    auto &ctx = *static_cast<WalkContext *>(context);
    Q_EMIT ctx.worker->intermediateResult(ctx.path, count, size);
    ctx.timer.restart();
}
}

extern "C" Totals dolphin_walk(void *, bool, int, EntryKind (*)(void *, bool, Entry *), void (*)(void *, int, long long));

void KDirectoryContentsCounterWorker::walkDir(const QString &dirPath, bool countHiddenFiles, uint allowedRecursiveLevel)
{
    QByteArray text = dirPath.toLocal8Bit();
    char *path[2]{text.data(), nullptr};

    // follow symlink only for root dir
    auto tree = ::fts_open(path, FTS_COMFOLLOW | FTS_PHYSICAL | FTS_XDEV, nullptr);
    if (!tree) {
        return;
    }

    WalkContext ctx{this, dirPath, tree, nullptr, {}};
    ctx.timer.start();
    const auto totals = dolphin_walk(&ctx, countHiddenFiles, static_cast<int>(allowedRecursiveLevel), nextEntry, progress);
    fts_close(tree);
    if (errno == 0 && !totals.cancelled && !m_stopping) {
        Q_EMIT result(dirPath, totals.count, totals.size);
    }
}
#endif

void KDirectoryContentsCounterWorker::stop()
{
    m_stopping = true;
}

bool KDirectoryContentsCounterWorker::stopping() const
{
    return m_stopping;
}

QString KDirectoryContentsCounterWorker::scannedPath() const
{
    return m_scannedPath;
}

void KDirectoryContentsCounterWorker::countDirectoryContents(const QString &path, Options options, int maxRecursiveLevel)
{
    const bool countHiddenFiles = options & CountHiddenFiles;

#if defined(Q_OS_WIN) || defined(Q_OS_HAIKU)
    QDir dir(path);
    QDir::Filters filters = QDir::NoDotAndDotDot | QDir::System | QDir::AllEntries;
    if (countHiddenFiles) {
        filters |= QDir::Hidden;
    }

    Q_EMIT result(path, static_cast<int>(dir.entryList(filters).count()), 0);
#else

    m_scannedPath = path;
    walkDir(path, countHiddenFiles, maxRecursiveLevel);

#endif

    m_stopping = false;
    Q_EMIT finished();
}

#include "moc_kdirectorycontentscounterworker.cpp"
