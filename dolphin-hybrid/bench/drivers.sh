#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export TMPDIR="$PWD/bench/work"
if (( $# == 0 )); then set -- original hybrid; fi
for v in "$@"; do
    src=bench/work/$v/src
    out=bench/work/build-$v
    cp bench/model.cpp "$src/tests/kfileitemmodelbenchmark.cpp"
    ninja -C "$out" -j4 kfileitemmodelbenchmark
    test "$(readlink -f "$(ldd "$out/bin/kfileitemmodelbenchmark" | awk '/libdolphinprivate.so/{print $3}')")" = "$(readlink -f "$out/bin/libdolphinprivate.so.6")"
    worker=$src/kitemviews/private
    /usr/lib/qt6/libexec/moc "$worker/kdirectorycontentscounterworker.h" -o "$out/moc_kdirectorycontentscounterworker.cpp"
    libs=()
    if [[ $v == hybrid ]]; then
        libs+=("$out/src/libdolphin_engine.a" -ldl -pthread)
    fi
    g++ -std=c++20 -O2 -DNDEBUG -I"$worker" -I"$out" bench/walk.cpp "$worker/kdirectorycontentscounterworker.cpp" \
      "${libs[@]}" $(pkg-config --cflags --libs Qt6Core) -o "$out/bin/walk-bench"
done
