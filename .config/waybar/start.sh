#!/usr/bin/env bash
# Starts Waybar. If the glass plug-in fails, starts a plain readable bar.
dir=${WAYBAR_DIR:-$HOME/.config/waybar}
run=${XDG_RUNTIME_DIR:-/tmp}
log=$run/waybar.log so=$dir/wsbubble/wsbubble.so
# rebuild only if the plug-in is missing or a library it needs is gone
if [ ! -f "$so" ] || ldd "$so" | grep -q 'not found'; then
  make -s -B -C "$dir/wsbubble" >"$run/wsbubble-build.log" 2>&1
fi
waybar >"$log" 2>&1 & pid=$!
for _ in {1..20}; do
  sleep 0.5
  grep -q 'module cffi/wsbubble:' "$log" && break
  kill -0 $pid 2>/dev/null || break
done
if kill -0 $pid 2>/dev/null && ! grep -q 'module cffi/wsbubble:' "$log"; then
  wait $pid; exit
fi
kill $pid 2>/dev/null; wait $pid 2>/dev/null
sed 's|"modules-center": \["cffi/wsbubble"\]|"modules-center": ["hyprland/workspaces"]|' "$dir/config" >"$run/waybar-plain.jsonc"
printf '@import url("%s");\n.modules-left, .modules-center, .modules-right { background-color: rgba(12,12,16,0.85); border-radius: 18px; }\n' "$dir/style.css" >"$run/waybar-plain.css"
notify-send "Waybar: plain bar" "Glass plug-in failed. See $log" &
exec waybar -c "$run/waybar-plain.jsonc" -s "$run/waybar-plain.css"
