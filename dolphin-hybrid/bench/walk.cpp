// SPDX-License-Identifier: GPL-2.0-or-later
#include "kdirectorycontentscounterworker.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 3)
        return 2;
    const QString path = QString::fromLocal8Bit(argv[1]);
    const int expected = QString::fromLatin1(argv[2]).toInt();
    if (expected <= 0)
        return 2;

    using Worker = KDirectoryContentsCounterWorker;
    Worker worker;
    int count = -1;
    long long bytes = -1;
    QObject::connect(&worker, &Worker::result, [&](const QString &, int n, long long size) {
        count = n;
        bytes = size;
    });

    QElapsedTimer timer;
    timer.start();
    worker.countDirectoryContents(path, Worker::NoOptions, 10);
    const double elapsed = timer.nsecsElapsed() / 1e6;
    if (count != expected || bytes != 64LL * expected) {
        std::fprintf(stderr, "Expected %d files and %lld bytes, got %d and %lld\n",
                     expected, 64LL * expected, count, bytes);
        return 1;
    }
    std::printf("{\"walk_ms\":%.6f,\"walk_count\":%d,\"walk_bytes\":%lld}\n", elapsed, count, bytes);
}
