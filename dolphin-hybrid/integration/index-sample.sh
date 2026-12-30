#!/bin/bash
set -eu
[[ -x /hybrid/init-db && -f /hybrid/index-sample.sh && ! -e "$HOME/.config/baloofilerc" ]]
unset BALOO_DB_PATH
folder=$1
file=$2
[[ "$folder" == "$HOME/"* && "$file" == "$folder/"* && -f "$file" && ! -L "$file" ]]
mkdir -p "$HOME/.config" "$HOME/.local/share"
printf '[Basic Settings]\nIndexing-Enabled=true\n[General]\nfolders=%s/\nonly basic indexing=false\n' "$folder" >"$HOME/.config/baloofilerc"
printf '\n[Search]\nSearchTool=Baloo\nLocation=FromHere\nWhat=FileNames\n' >>"$HOME/.config/dolphinrc"
/hybrid/init-db "$HOME/.local/share"
balooctl6 index "$file"
baloosearch6 -d "$folder" rustindexmarker | grep -F -- "$file"
