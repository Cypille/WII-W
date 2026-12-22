#!/usr/bin/env bash
# Lance un bundle rpxrecomp sur une sortie virtuelle Hyprland, capture la fenêtre
# et résume les dernières erreurs. Usage : tools/run-menu.sh <bundle-dir> [secondes]
set -u

BUNDLE=${1:?usage: run-menu.sh <bundle-dir> [secondes]}
WAIT=${2:-30}
CAP=/tmp/opencode/menu-capture.png
LOG=/tmp/opencode/menu-run.log

# Nettoyer les sorties virtuelles d'un run précédent.
for monitor in $(hyprctl monitors -j | jq -r '.[] | select(.name|test("HEADLESS")) | .name'); do
    hyprctl output remove "$monitor" >/dev/null 2>&1
done

hyprctl output create headless >/dev/null 2>&1
sleep 1
OUTPUT=$(hyprctl monitors -j | jq -r '[.[] | select(.name|test("HEADLESS"))][-1].name')
WS=$(hyprctl monitors -j | jq -r --arg o "$OUTPUT" '[.[] | select(.name==$o)][0].activeWorkspace.id')

setsid "$BUNDLE/men" > "$LOG" 2>&1 &
sleep "$WAIT"

PID=$(pgrep -n -x cafe || true)
if [ -n "$PID" ]; then
    ADDR=$(hyprctl clients -j | jq -r --arg pid "$PID" '.[] | select((.pid|tostring)==$pid) | .address' | head -1)
    if [ -n "$ADDR" ]; then
        hyprctl dispatch "hl.dsp.window.move({ workspace = $WS, window = \"address:$ADDR\" })" >/dev/null 2>&1
        hyprctl dispatch "hl.dsp.focus({ window = \"address:$ADDR\" })" >/dev/null 2>&1
        sleep 2
        grim -o "$OUTPUT" "$CAP" 2>/dev/null || true
    fi
fi

pkill -x cafe 2>/dev/null || true
sleep 1
hyprctl output remove "$OUTPUT" >/dev/null 2>&1
echo "capture : $CAP"
grep -aE 'fatal|OSPanic|unimplemented|no device for path' "$LOG" | tail -6
