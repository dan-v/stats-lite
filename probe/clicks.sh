#!/bin/bash
# After the menu of a right click: does the next click arrive? Closed with Esc, and with an item
# chosen. Then in the app: does the first click in the settings window count, and the first on a tile?
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/menu.m -framework AppKit -framework QuartzCore -o $OUT/menu || exit 1
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
popup() { ui windows $1 | sed -n 's/.*level 101 at \([0-9-]*\) \([0-9-]*\), \([0-9x]*\),.*/\1 \2 \3/p' | head -1; }  # x y size of a menu
for way in 0 4 5; do
    part "way $way: Esc, then an item"
    $OUT/menu $way 14 & P=$!; sleep 2; read X Y IW IH <<<"$(ui item $P)"; CX=$((X + IW / 2)) CY=$((Y + IH / 2))
    ui right $CX $CY; sleep 0.7; corner menu$way-open 100; ui key 53; sleep 1; echo "a left click:"; ui click $CX $CY; sleep 1
    ui right $CX $CY; sleep 0.7; read MX MY MS <<<"$(popup $P)"; echo "menu at ${MX:-?} ${MY:-?}, $MS"; ui click $((${MX:-$X} + 25)) $((${MY:-30} + 16)); sleep 1; echo "a left click:"; ui click $CX $CY; wait $P
done
APP="/Applications/Stats Lite.app"
panel() { ui windows $PID | grep "324x\|420x" || echo "  no panel"; }
value() { ui tree $PID 9 | grep "$1" | head -1 | cut -c1-120; }
at() { ui tree $PID 9 | grep "$1" | head -1 | sed -n 's/.*\[\([0-9-]*\) \([0-9-]*\) \([0-9]*\)x\([0-9]*\)\].*/\1 \2 \3 \4/p' | awk '{printf "%d %d", $1 + $3 / 2, $2 + $4 / 2}'; }  # the middle of it
try() {
    part "the app, $1"
    rm -rf "$APP"; ditto $OUT/$1.app "$APP"; open "$APP"; sleep 8; PID=$(pgrep -x StatsLite); read X Y IW IH <<<"$(ui item $PID)"; F=$((X + 30)) CY=$((Y + IH / 2))
    ui right $F $CY; sleep 1; corner $1-menu 130; ui windows $PID; read MX MY MS <<<"$(popup $PID)"; ui click $((${MX:-$X} + 30)) $((${MY:-30} + 18)); sleep 3
    echo "the settings after the first item:"; ui windows $PID; shot $1-settings 0 0 $W 768
    value "=Plain"; P="$(at '=Plain')"; echo "one click on Plain at $P"; ui click $P; sleep 1.5; value "=Plain"
    C="$(at '=Color')"; echo "one click on Color at $C"; ui click $C; sleep 1.5; value "=Color"
    echo "Cmd-W:"; osa 'tell application "System Events" to keystroke "w" using command down'; sleep 1; ui windows $PID | grep Settings || echo "  the window is closed"
    echo "one click on a tile:"; ui click $F $CY; sleep 1.5; panel; ui key 53; sleep 1
    ui right $F $CY; sleep 1; ui key 53; sleep 1; corner $1-esc; echo "one click after Esc:"; ui click $F $CY; sleep 1.5; panel; corner $1-panel 60; ui key 53; sleep 1
    ui right $F $CY; sleep 1; ui click 300 500; sleep 1; echo "one click after a click elsewhere:"; ui click $F $CY; sleep 1.5; panel; ui key 53; sleep 1
    osa 'tell application "System Events" to key down control'; ui click $F $CY; osa 'tell application "System Events" to key up control'; sleep 1; echo "a menu with Control:"; ui windows $PID | grep "level 101" || echo "  none"; ui key 53; sleep 1; echo "one click after it:"; ui click $F $CY; sleep 1.5; panel
    pkill -x StatsLite; sleep 1
}
ditto build/StatsLite.app $OUT/plain.app
for p in probe/[0-9]-*.patch; do git apply $p || exit 1; done; make 2>&1 | grep -i "warning\|error"; ditto build/StatsLite.app $OUT/fixed.app
try plain
try fixed
exit 0
