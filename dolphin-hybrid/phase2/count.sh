#!/bin/bash
set -eu
cd "$(dirname "$0")"
export TMPDIR="$PWD"
src=$1
shift
/usr/lib/qt6/libexec/moc "$src/kdirectorycontentscounterworker.h" -o moc_kdirectorycontentscounterworker.cpp
g++ -std=c++20 -I. -I"$src" count.cpp "$src/kdirectorycontentscounterworker.cpp" "$@" $(pkg-config --cflags --libs Qt6Core) -o count
./count data
./count rootlink
