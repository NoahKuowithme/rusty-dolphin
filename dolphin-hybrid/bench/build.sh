#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p bench/work
export TMPDIR="$PWD/bench/work"
echo 'f5635feff84e7070d35342d6defb46e9b42ff1c44e3896635f4bd9f43da947c1  dolphin.tar.xz' | sha256sum -c -
cp {engine,filter,walk,sort,index}.rs bench/work/
for v in original hybrid; do
    src=bench/work/$v
    out=bench/work/build-$v
    if [[ ! -d $src/src ]]; then
        mkdir -p "$src"
        tar -xf dolphin.tar.xz --strip-components=1 -C "$src"
    fi
    if [[ $v == hybrid ]]; then
        for file in CMakeLists.txt kitemviews/kfileitemmodel.{cpp,h} kitemviews/private/{kdirectorycontentscounterworker,kfileitemmodelfilter}.cpp; do
            cp "source/src/$file" "$src/src/$file"
        done
    fi
    cmake -S "$src" -B "$out" -G Ninja -DCMAKE_INSTALL_PREFIX="$PWD/bench/work/stage" \
      -DCMAKE_PREFIX_PATH="$PWD/deps/usr;$PWD/integration/deps/usr" -DCMAKE_REQUIRE_FIND_PACKAGE_KF6Baloo=ON \
      -DCMAKE_REQUIRE_FIND_PACKAGE_KF6BalooWidgets=ON -DCMAKE_BUILD_RPATH_USE_ORIGIN=ON \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" -DBUILD_TESTING=ON
    ninja -C "$out" -j"${JOBS:-6}" dolphinprivate
done
