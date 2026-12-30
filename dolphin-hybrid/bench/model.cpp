// SPDX-License-Identifier: GPL-2.0-or-later
#include "kitemviews/kfileitemmodel.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cstdio>
#include <sys/resource.h>

static void checkOrder(const KFileItemModel &model, const QStringList &expected)
{
    if (model.count() != expected.size()) {
        qFatal("Expected %lld files, got %d", static_cast<long long>(expected.size()), model.count());
    }
    for (int i = 0; i < model.count(); ++i) {
        if (model.fileItem(i).text() != expected.at(i)) {
            qFatal("Unexpected filename at row %d", i);
        }
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    if (argc != 3) {
        qFatal("Usage: kfileitemmodelbenchmark DIRECTORY COUNT");
    }
    const QDir dir(QString::fromLocal8Bit(argv[1]));
    const int n = QString::fromLatin1(argv[2]).toInt();
    if (n < 100 || n > 1000000 || !dir.exists()) {
        qFatal("Invalid fixture");
    }
    KFileItemModel model;
    model.setSortRole("text");
    model.setSortOrder(Qt::AscendingOrder);
    model.setFilterMode(KFileItemModelFilter::PlainText);

    QEventLoop loop;
    bool loaded = false;
    QObject::connect(&model, &KFileItemModel::directoryLoadingCompleted, &loop, [&] {
        loaded = true;
        loop.quit();
    });
    QTimer::singleShot(120000, &loop, &QEventLoop::quit);
    const auto url = QUrl::fromLocalFile(dir.absolutePath());
    QElapsedTimer clock;
    clock.start();
    model.loadDirectory(url);
    if (!loaded) {
        loop.exec();
    }
    const double load = clock.nsecsElapsed() / 1e6;
    if (!loaded) {
        qFatal("Directory load timeout");
    }

    // Build independent expected rows outside the timers. Fixed-width numeric
    // fields put natural sort and lexical sort in the same order.
    QStringList names;
    names.reserve(n);
    for (int letter = 0; letter < 26; ++letter) {
        for (int i = letter; i < n; i += 26) {
            names.append(QStringLiteral("%1%2.txt").arg(QChar(ushort('a' + letter))).arg(i, 6, 10, QLatin1Char('0')));
        }
    }
    checkOrder(model, names);
    clock.restart();
    model.setSortOrder(Qt::DescendingOrder);
    const double sort = clock.nsecsElapsed() / 1e6;
    std::reverse(names.begin(), names.end());
    checkOrder(model, names);

    clock.restart();
    const int firstRow = model.indexForKeyboardSearch(names.at(n / 2), 0);
    const double first = clock.nsecsElapsed() / 1e6;
    if (firstRow != n / 2) {
        qFatal("Wrong first keyboard hit");
    }

    std::array<int, 100> hits;
    clock.restart();
    for (int i = 0; i < 100; ++i) {
        hits[i] = model.indexForKeyboardSearch(names.at(i * (n - 1) / 99), 0);
    }
    const double repeat = clock.nsecsElapsed() / 1e6;
    int sum = 0;
    for (int i = 0; i < 100; ++i) {
        if (hits[i] != i * (n - 1) / 99) {
            qFatal("Wrong keyboard hit at query %d", i);
        }
        sum += hits[i];
    }

    const QString pattern = QStringLiteral("42");
    const auto filtered = names.filter(pattern);
    clock.restart();
    model.setNameFilter(pattern);
    const double filter = clock.nsecsElapsed() / 1e6;
    checkOrder(model, filtered);
    clock.restart();
    model.setNameFilter(QString());
    const double restore = clock.nsecsElapsed() / 1e6;
    checkOrder(model, names);

    struct rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0) qFatal("getrusage failed");
    const QJsonObject result{
        {QStringLiteral("peak_kib"), qint64(usage.ru_maxrss)},
        {QStringLiteral("count"), n}, {QStringLiteral("order_ok"), true},
        {QStringLiteral("filtered"), int(filtered.size())}, {QStringLiteral("first_row"), firstRow},
        {QStringLiteral("row_sum"), sum}, {QStringLiteral("load_ms"), load},
        {QStringLiteral("sort_ms"), sort}, {QStringLiteral("first_ms"), first},
        {QStringLiteral("repeat100_ms"), repeat}, {QStringLiteral("filter_ms"), filter},
        {QStringLiteral("restore_ms"), restore},
    };
    std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
}
