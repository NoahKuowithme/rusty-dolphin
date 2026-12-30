#!/bin/bash
set -eu
cd "$(dirname "$0")"
root=$PWD
# Use KDE's current XWayland cursor, even if the parent still has an old theme.
if command -v xrdb >/dev/null && [ -n "${DISPLAY:-}" ]; then
    resources=$(xrdb -query 2>/dev/null | grep '^Xcursor\.' || true)
    theme=$(printf '%s\n' "$resources" | sed -n 's/^Xcursor.theme:[[:space:]]*//p')
    size=$(printf '%s\n' "$resources" | sed -n 's/^Xcursor.size:[[:space:]]*//p')
    if [ -n "$theme" ]; then export XCURSOR_THEME="$theme"; fi
    if [ -n "$size" ]; then export XCURSOR_SIZE="$size"; fi
fi
export XCURSOR_PATH="$HOME/.icons:$HOME/.local/share/icons:${XCURSOR_PATH:-/usr/local/share/icons:/usr/share/icons:/usr/share/pixmaps}"
profile=$(mktemp -d "$root/dark-XXXXXX")
mkdir -p "$profile"/{.config,.local/share/kxmlgui5/dolphin,.local/share/icons,.local/state,.cache,files}
cp /usr/share/color-schemes/OpalFruitsDark.colors "$profile/.config/kdeglobals"
printf '\n[Icons]\nTheme=WhiteSur\n' >>"$profile/.config/kdeglobals"
ln -s "$HOME/.local/share/icons/WhiteSur" "$profile/.local/share/icons/WhiteSur"
sed '/<ToolBar .*name="mainToolBar"/,/<\/ToolBar>/ {
 /<Action name="go_forward"/a\  <Action name="go_up"/>\n  <Action name="go_home"/>
 /<Action name="url_navigators"/a\  <Action name="view_settings"/>\n  <Action name="split_view"/>\n  <Action name="toggle_search"/>\n  <Action name="toggle_filter"/>\n  <Action name="show_hidden_files"/>
}' "$HOME/.local/share/kxmlgui5/dolphin/dolphinui.rc" > "$profile/.local/share/kxmlgui5/dolphin/dolphinui.rc"
printf '[General]\nVersion=202\n[MainWindow]\nMenuBar=Enabled\n' >"$profile/.config/dolphinrc"
printf '[FilterBar]\nfilterMode=0\n' >"$profile/.local/state/dolphinstaterc"
if [[ -f test-home/.local/state/dolphinstaterc ]]; then
    awk '/^State=/{print "[State]";print;exit}' test-home/.local/state/dolphinstaterc >> "$profile/.local/state/dolphinstaterc"
fi
printf 'Dolphin Rust Core rustindexmarker\n' > "$profile/files/預覽測試.txt"
printf '%s\n' "$profile"
exec bwrap --ro-bind /usr /usr --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib64 /lib64 --ro-bind /etc /etc --ro-bind /var /var --ro-bind /home /home --ro-bind /run /run --ro-bind /sys /sys --tmpfs /tmp --ro-bind /tmp/.X11-unix /tmp/.X11-unix --dev-bind /dev /dev --proc /proc --bind "$profile" "$profile" \
 --ro-bind "$root/integration/deps/usr" /extras --ro-bind "$root/integration/init-db" /hybrid/init-db \
 --ro-bind "$root/integration/index-sample.sh" /hybrid/index-sample.sh --unsetenv BALOO_DB_PATH \
 --setenv XDG_DATA_DIRS /extras/share:/usr/share --setenv SHELL /bin/bash \
 --ro-bind "$root/build/bin" /hybrid/bin --ro-bind /dev/null /usr/lib/x86_64-linux-gnu/qt6/plugins/kf6/kded/kded_plasma_welcome.so \
 --setenv HOME "$profile" --setenv XDG_CONFIG_HOME "$profile/.config" --setenv XDG_DATA_HOME "$profile/.local/share" \
 --setenv XDG_STATE_HOME "$profile/.local/state" --setenv XDG_CACHE_HOME "$profile/.cache" \
 --setenv XDG_RUNTIME_DIR "$profile" --setenv TMPDIR "$profile" --unsetenv SESSION_MANAGER \
 --setenv LANGUAGE zh_TW --setenv LANG zh_TW.UTF-8 --setenv LC_ALL zh_TW.UTF-8 --setenv QT_QPA_PLATFORM xcb --chdir "$profile/files" dbus-run-session -- env \
 LD_LIBRARY_PATH=/hybrid/bin:/extras/lib/x86_64-linux-gnu QT_PLUGIN_PATH="$root/plugin-build:/extras/lib/x86_64-linux-gnu/qt6/plugins" \
 /bin/bash -ec '
    bash /hybrid/index-sample.sh "$HOME/files" "$HOME/files/預覽測試.txt"
    exec /hybrid/bin/dolphin -plugin rftools --new-window "$HOME/files"
 ' >"$profile/window.log" 2>&1
