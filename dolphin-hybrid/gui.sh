#!/bin/bash
set -eu
if [[ "$0" != /gui.sh ]]; then
    root=$(cd "$(dirname "$0")" && pwd)
    test -x "$root/build/bin/dolphin" && test -f "$root/build/bin/libdolphinprivate.so.6" || {
        echo '缺少 build/bin/dolphin 或 build/bin/libdolphinprivate.so.6' >&2; exit 1
    }
    plugin=()
    if [[ ${1:-} != --native && -f "$root/plugin-build/generic/librftools.so" ]]; then
        plugin=(--ro-bind "$root/plugin-build/generic/librftools.so" /plugins/generic/librftools.so)
    fi
    out=$(mktemp -d "$root/gui-XXXXXX")
    echo "$out"
    exec timeout 65 bwrap --unshare-all --die-with-parent --clearenv \
        --ro-bind /usr /usr --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib64 /lib64 \
        --ro-bind /dev/null /usr/lib/x86_64-linux-gnu/qt6/plugins/kf6/kded/kded_plasma_welcome.so \
        --ro-bind /etc/fonts /etc/fonts --ro-bind /etc/ld.so.cache /etc/ld.so.cache \
        --ro-bind /etc/alternatives /etc/alternatives --ro-bind /var/cache/fontconfig /var/cache/fontconfig \
        --ro-bind /etc/xdg /etc/xdg --ro-bind /etc/dbus-1 /etc/dbus-1 \
        --ro-bind /etc/machine-id /etc/machine-id --ro-bind /etc/localtime /etc/localtime \
        --ro-bind /etc/hosts /etc/hosts --ro-bind /etc/nsswitch.conf /etc/nsswitch.conf --ro-bind /etc/passwd /etc/passwd \
        --proc /proc --dev /dev --tmpfs /tmp --tmpfs /home --dir /home/test --dir /run/user \
        --setenv LANG zh_TW.UTF-8 --setenv USER test --setenv HOME /home/test --setenv PATH /usr/bin:/bin \
        --setenv XDG_RUNTIME_DIR /run/user --chdir /home/test --ro-bind "$root/gui.sh" /gui.sh \
        --ro-bind "$root/integration/deps/usr" /extras --ro-bind "$root/integration/init-db" /hybrid/init-db \
        --ro-bind "$root/integration/index-sample.sh" /hybrid/index-sample.sh \
        --ro-bind "$root/build/bin" /hybrid/bin "${plugin[@]}" --bind "$out" /out /bin/bash /gui.sh
fi

ulimit -c 0
if [[ -z ${DBUS_SESSION_BUS_ADDRESS:-} ]]; then
    chmod 700 /run/user
    mkdir -m 1777 /tmp/.X11-unix
    export DISPLAY=:49 LIBGL_ALWAYS_SOFTWARE=1 QT_QPA_PLATFORM=xcb XDG_CURRENT_DESKTOP=KDE QT_QUICK_BACKEND=software
    export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
    Xvfb :49 -screen 0 1440x900x24 -nolisten tcp -ac >/out/screen.log 2>&1 &
    sleep .5
    exec dbus-run-session -- /bin/bash /gui.sh
fi

mkdir -p "雙欄 A" B .config .local/state
printf '[FilterBar]\nfilterMode=0\n' >.local/state/dolphinstaterc
if [[ -x /hybrid/bin/kfileitemmodeltest ]]; then
    LD_LIBRARY_PATH=/hybrid/bin /hybrid/bin/kfileitemmodeltest testLargeDirectoryIndex testIndexForKeyboardSearch testSorting testNaturalSorting testChangeSortRole testSizeSortingAfterRefresh testFilterModesAndCaseSensitivity testNameFilter testRemoveFilteredExpandedItems testAddItemToFilteredExpandedFolder testDeleteItemsWithExpandedFolderWithFilter testRefreshItemsWithFilter testRefreshExpandedFolderWithFilter testChangeRolesForFilteredItems testChangeSortRoleWhileFiltering testRefreshFilteredItems >/out/model.log 2>&1 || { cat /out/model.log; exit 1; }
    tail -3 /out/model.log
fi
cp /usr/share/color-schemes/BreezeLight.colors .config/kdeglobals
printf 'Dolphin + Rust rustindexmarker\n' > "雙欄 A/Sample.txt"
cp "雙欄 A/Sample.txt" B/
printf 'Other\n' > B/Other.txt
export SHELL=/bin/bash XDG_DATA_DIRS=/extras/share:/usr/share
export LD_LIBRARY_PATH=/hybrid/bin:/extras/lib/x86_64-linux-gnu
export QT_PLUGIN_PATH=/extras/lib/x86_64-linux-gnu/qt6/plugins
bash /hybrid/index-sample.sh "$HOME/雙欄 A" "$HOME/雙欄 A/Sample.txt" > /out/index.log
args=()
if [[ -f /plugins/generic/librftools.so ]]; then
    export QT_PLUGIN_PATH=/plugins:$QT_PLUGIN_PATH
    args=(-plugin rftools)
fi
/hybrid/bin/dolphin "${args[@]}" --new-window --split "$HOME/雙欄 A" "$HOME/B" >/out/dolphin.log 2>&1 &
pid=$!
capture() { xwd -root -silent | convert xwd:- "/out/$1.png"; }
trap 'tail -n 15 /out/dolphin.log >&2; capture failed' ERR
id=$(timeout 10 xdotool search --limit 1 --sync --onlyvisible --all --pid "$pid" --class '^dolphin$')
test "$(readlink /proc/$pid/exe)" = /hybrid/bin/dolphin
grep -m1 '/hybrid/bin/libdolphinprivate.so' "/proc/$pid/maps"
xdotool windowfocus --sync "$id" windowsize "$id" 1360 800
sleep 1
capture split
if (( ${#args[@]} )); then
    grep -m1 '/plugins/generic/librftools.so' "/proc/$pid/maps"
    xdotool key ctrl+a
    sleep .2
    xdotool key space
    preview=$(timeout 5 xdotool search --sync --limit 1 --onlyvisible --name 'Sample.txt — 快速預覽')
    xdotool windowfocus --sync "$preview"
    sleep .4
    capture preview
    xdotool key space
    sleep .3
    ! xdotool search --onlyvisible --name '快速預覽' || exit 1
    echo 'Space 開關預覽通過'
    xdotool windowfocus --sync "$id" key shift+68
    compare=$(timeout 5 xdotool search --sync --limit 1 --onlyvisible --name '比較雙欄資料夾')
    xdotool windowfocus --sync "$compare"
    sleep 2
    xwininfo -id "$compare" > /out/depth.log
    xwd -id "$compare" -silent | convert xwd:- /out/compare.png
    xdotool key Escape
    sleep .3
    echo 'Shift+F2 雙欄比較視窗通過'
fi
xdotool windowfocus --sync "$id" key 70
sleep 1
capture terminal
grep -m1 '/extras/.*konsolepart.so' "/proc/$pid/maps"
xdotool type --delay 35 'pwd > /out/terminal-cwd'
xdotool key Return
sleep .8
capture command
grep -Fx "$HOME/雙欄 A" /out/terminal-cwd
xdotool key 70
sleep .5
printf 'second\n' > "雙欄 A/Other.txt"
sleep .8
xdotool windowfocus --sync "$id" key ctrl+i
sleep .3
xdotool type --delay 50 'Other'
sleep .6
capture filter
xdotool key Escape
sleep .4
xdotool key ctrl+f
sleep .3
xdotool type --delay 50 'Sample'
xdotool key Return
sleep 2
capture search
xdotool key ctrl+l
sleep .3
xdotool key ctrl+a ctrl+c
sleep .3
xclip -selection clipboard -o > /out/search-url
grep -q "^baloosearch:" /out/search-url
kill -0 "$pid"
echo '已擷取 Ctrl+I 過濾與 Ctrl+F 搜尋結果，請核對 filter.png 和 search.png'
