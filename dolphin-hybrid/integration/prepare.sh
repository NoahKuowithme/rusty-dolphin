#!/bin/bash
# Ubuntu 26.10 amd64, Baloo 6.29.0 and KDE Gear 26.08.1
set -eu
cd "$(dirname "$0")"
python3 ../fetch.py
lib=deps/usr/lib/x86_64-linux-gnu
for f in /usr/lib/x86_64-linux-gnu/libKF6Baloo*.so.*; do
    if [[ ! -e "$lib/${f##*/}" ]]; then ln -s "$f" "$lib/"; fi
done
while read -r hash file; do
    if [[ ! -e "$file" ]]; then
        curl -fsSL "https://raw.githubusercontent.com/KDE/baloo/v6.29.0/src/engine/$file" -o "$file"
    fi
    echo "$hash  $file" | sha256sum -c -
done < headers.sha256
bash build-init.sh
