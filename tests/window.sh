#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
file=$1 screen="$2/Xvfb_screen0" output=$3
folder="$2/pictures"
mkdir -p "$folder" "$(dirname "$output")"
cp "$file" "$folder/photo without extension"
printf 'plain text' > "$folder/00-wrong.${file##*.}"
/Programs/image-viewer "$file" &
viewer=$!
trap 'kill "$viewer" 2>/dev/null || true' EXIT
find_window() {
    timeout 8 xdotool search --sync --onlyvisible --name "$1" | head -n 1
}
capture() {
    local -a geometry
    mapfile -t geometry < <(xdotool getwindowgeometry --shell "$1" |
        awk -F= '/^(X|Y|WIDTH|HEIGHT)=/ {print $2}')
    ./build/window "$2" "$screen" "$output-$2.xwd" "${geometry[@]}"
}
main=$(find_window '^Image Viewer')
capture "$main" coast
xdotool windowfocus --sync "$main"
xdotool key ctrl+o
dialog=$(find_window '^Open image$')
xdotool windowfocus --sync "$dialog"
xdotool key ctrl+l
xdotool type --delay 10 "$folder"
xdotool key Return
sleep .3
grep -Fq '/System/Libraries/asl.so' "/proc/$viewer/maps"
point=$(capture "$dialog" thumbnail)
read -r x y <<< "$point"
xdotool mousemove "$x" "$y" click 1
sleep .3
capture "$dialog" preview
xdotool key Return
selected=$(find_window '^Image Viewer.*photo without extension')
capture "$selected" selected
echo 'Verified the viewer, ASL thumbnail and extensionless selection.'
