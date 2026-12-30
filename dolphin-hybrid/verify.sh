#!/bin/bash
set -eu
cd "$(dirname "$0")"
export TMPDIR="$PWD"
bash integration/build-init.sh
bash integration/test-index.sh
bash configure.sh >configure.log 2>&1
ninja -C build -j6 dolphin kfileitemmodeltest
rustc --edition=2024 --test filter.rs -o filter-tests
./filter-tests
rustc --edition=2024 --test engine.rs -o phase2/tests
phase2/tests
bash phase2/count.sh baseline >phase2/base.txt
bash phase2/count.sh ../source/src/kitemviews/private ../build/src/libdolphin_engine.a -ldl -pthread >phase2/rust.txt
test "$(wc -l <phase2/base.txt)" -eq 16
diff -u phase2/base.txt phase2/rust.txt
echo "16 directory count and size checks passed"
g++ -std=c++20 check-filter.cpp build/src/filter-rust.o $(pkg-config --cflags --libs Qt6Core) -o check-filter
./check-filter
cmake -G Ninja -S plugin -B plugin-build -DCMAKE_BUILD_TYPE=Release
ninja -C plugin-build -j6 rftools
bash gui.sh --native
bash gui.sh
