#!/bin/bash
set -eu
exec bwrap --unshare-all --die-with-parent --clearenv --ro-bind /usr /usr --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib64 /lib64 --ro-bind /etc /etc --dev /dev --proc /proc --tmpfs /tmp --dir /home/test --dir /run/test --setenv HOME /home/test --setenv USER test --setenv LANG zh_TW.UTF-8 --setenv XDG_RUNTIME_DIR /run/test --setenv PATH /usr/bin:/bin --ro-bind "$PWD/integration/index-sample.sh" /hybrid/index-sample.sh --ro-bind "$PWD/integration/init-db" /hybrid/init-db --chdir /home/test dbus-run-session -- /bin/bash -ec '
mkdir -p .local/share/baloo "雙欄 A"
printf "rustindexmarker\n" >"雙欄 A/Sample.txt"
bash /hybrid/index-sample.sh "$HOME/雙欄 A" "$HOME/雙欄 A/Sample.txt"
ls -l .local/share/baloo'
