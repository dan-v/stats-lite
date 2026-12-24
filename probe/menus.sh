#!/bin/bash
# The menu of a right click, closed with Esc: does the item stay highlighted, does the next click work?
# Then the first launch of a downloaded copy.
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/menu.m -framework AppKit -framework QuartzCore -o $OUT/menu || exit 1
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
for way in 0 1 2 3 4; do
    part "way $way"
    $OUT/menu $way 11 & P=$!; sleep 2; read X Y IW IH <<<"$(ui item $P)"; CX=$((X + IW / 2)) CY=$((Y + IH / 2))
    ui right $CX $CY; sleep 1; ui key 53; sleep 1; ui move 300 500; sleep 1; corner menu$way-esc; echo "a left click:"; ui click $CX $CY; sleep 1; corner menu$way-click; wait $P
done
part "the app itself"
ditto build/StatsLite.app "/Applications/Stats Lite.app"; open "/Applications/Stats Lite.app"; sleep 8; PID=$(pgrep -x StatsLite); read X Y IW IH <<<"$(ui item $PID)"; F=$((X + 30)) CY=$((Y + IH / 2))
ui right $F $CY; sleep 1; ui key 53; sleep 1; echo "one left click after Esc:"; ui click $F $CY; sleep 1.5; ui windows $PID; corner app-click 200; ui key 53; sleep 1
ui right $F $CY; sleep 1; ui click 300 500; sleep 1; corner app-elsewhere; echo "one left click after a click elsewhere:"; ui click $F $CY; sleep 1.5; ui windows $PID; ui key 53
pkill -x StatsLite; sleep 1
part "first launch of a download"
APP="/Applications/Stats Lite.app"; rm -rf "$APP"; ditto build/StatsLite.app "$APP"
xattr -wr com.apple.quarantine "0081;$(printf %x $(date +%s));Safari;$(uuidgen)" "$APP"
( within 50 open "$APP" ) & sleep 8; shot blocked 0 0 $W 768; ui windows 0 1 | cut -c1-150
A=$(pgrep -x CoreServicesUIAgent); echo "agent $A"; [ -n "$A" ] && ui tree $A 8; [ -n "$A" ] && ui do $A "Done"; sleep 1
within 10 open "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?Security"; sleep 9; shot privacy 0 0 $W 768
S=$(pgrep -x "System Settings"); ui tree $S 30 | grep -i -B3 -A6 "stats lite\|open anyway" | head -60
ui do $S "Open Anyway"; sleep 3; shot anyway 0 0 $W 768; ui windows 0 1 | cut -c1-150
A=$(pgrep -x CoreServicesUIAgent); [ -n "$A" ] && ui tree $A 8
S=$(pgrep -x SecurityAgent); echo "SecurityAgent: ${S:-none}"
exit 0
