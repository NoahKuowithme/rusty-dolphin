#!/bin/bash
set -eu
cd "$(dirname "$0")"
prefix=$PWD/deps/usr
lib=$prefix/lib/x86_64-linux-gnu
for file in "$lib"/*.so; do
 target=$(readlink "$file" || true)
 if [[ -n "$target" && ! -e "$file" && -e "/usr/lib/x86_64-linux-gnu/$target" ]]; then
 ln -s "/usr/lib/x86_64-linux-gnu/$target" "$lib/$target"
 fi
done
cmake -S source -B build -G Ninja -DCMAKE_INSTALL_PREFIX="$PWD/stage" -DCMAKE_PREFIX_PATH="$prefix;$PWD/integration/deps/usr" -DCMAKE_REQUIRE_FIND_PACKAGE_KF6Baloo=ON -DCMAKE_REQUIRE_FIND_PACKAGE_KF6BalooWidgets=ON -DCMAKE_BUILD_RPATH_USE_ORIGIN=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" -DBUILD_TESTING=ON
