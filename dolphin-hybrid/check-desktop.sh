#!/bin/bash
set -eu
grep -q '^BackgroundNormal=20,22,24$' "$1/.config/kdeglobals"
! grep -q '^MenuBar=Disabled' "$1/.config/dolphinrc"
grep -q 'toggle_filter' "$1/.local/share/kxmlgui5/dolphin/dolphinui.rc"
grep -m1 'librftools.so' "/proc/$2/maps"
