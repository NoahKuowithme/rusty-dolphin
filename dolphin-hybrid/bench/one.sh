#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/work"
[[ $1 == original || $1 == hybrid ]]
[[ $2 == 10000 || $2 == 100000 ]]
exec timeout 180 bwrap --die-with-parent --unshare-all --clearenv \
    --ro-bind /usr /usr --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib64 /lib64 \
    --ro-bind /etc /etc --ro-bind /var/cache/fontconfig /var/cache/fontconfig \
    --dev /dev --proc /proc --tmpfs /tmp --dir /home/bench --dir /run/bench \
    --ro-bind "$PWD/build-$1/bin" /bench --ro-bind "$PWD/$2" /files \
    --setenv PATH /usr/bin:/bin --setenv LD_LIBRARY_PATH /bench --setenv LANG C.UTF-8 \
    --setenv QT_QPA_PLATFORM offscreen --setenv HOME /home/bench --setenv USER bench \
    --setenv XDG_RUNTIME_DIR /run/bench --setenv N "$2" --chdir /home/bench \
    /bin/bash -ec 'chmod 700 /run/bench
        /bench/walk-bench /files "$N"
        exec dbus-run-session -- /bench/kfileitemmodelbenchmark /files "$N"'
