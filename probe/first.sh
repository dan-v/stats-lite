#!/bin/bash
# First launch of a download, how long the item takes to appear, a second copy, a notification.
. probe/lib.sh
build_tools
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
APP="/Applications/Stats Lite.app"
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
part "how long until the tiles are there"
ditto build/StatsLite.app "$APP"
for round in 1 2 3; do
    open "$APP"; T=$(perl -MTime::HiRes=time -e 'print time')
    for i in 1 2 3 4 5 6 7 8; do
        sleep 1; PID=$(pgrep -x StatsLite)
        perl -MTime::HiRes=time -e "printf '%5.1f s after open: ', time - $T"; ui item ${PID:-0} || echo "no item"
        [ $i = 1 -o $i = 3 -o $i = 5 -o $i = 8 ] && corner launch$round-$i
    done
    [ $round = 2 ] && pkill -9 -x StatsLite || pkill -x StatsLite; sleep 2
done
part "right click, then Esc"
open "$APP"; sleep 8; PID=$(pgrep -x StatsLite); read X Y IW IH <<<"$(ui item $PID)"; FIRST=$((X + 30)) CY=$((Y + IH / 2))
corner menu-before; ui right $FIRST $CY; sleep 1; corner menu-open 120; ui key 53; sleep 1.5; corner menu-after; ui move 300 500; sleep 3; corner menu-later
part "right click, then a click elsewhere"
ui right $FIRST $CY; sleep 1; ui click 300 500; sleep 2; corner menu-elsewhere

part "a copy in another folder, opened while this one runs"
mkdir -p $OUT/two && ditto "$APP" "$OUT/two/Stats Lite.app"
open "$OUT/two/Stats Lite.app"; sleep 6; pgrep -lf StatsLite | sed "s,$OUT,(folder),"; ui windows 0 1 | grep -i stats; shot second 0 0 $W 640
pkill -x StatsLite; sleep 1

part "notifications"
open "$APP"; sleep 5; open "$APP"; sleep 3; PID=$(pgrep -x StatsLite); ui windows $PID
ui do $PID "Memory runs out"; sleep 4; shot asks 0 0 $W 768
NC=$(pgrep -x NotificationCenter); echo "NotificationCenter is $NC"; ui tree $NC 9
ui do $NC "Name:Allow" || { ui tree $NC 12; }
sleep 3; shot allowed 0 0 $W 768
ui do $PID "Send" >/dev/null; osa 'tell application "System Events" to keystroke "w" using command down'; sleep 1
echo "memory runs out, says macOS:"; sudo memory_pressure -S -l critical -s 30 >/dev/null 2>&1 & sleep 4; sysctl kern.memorystatus_vm_pressure_level
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do sleep 3; ui tree $NC 9 | grep -q "Stats Lite\|memory" && { echo "there after $((4 + i * 3)) s"; break; }; done
ui tree $NC 9; shot alert 0 0 $W 768
ui do $NC "AXPress" || true; sleep 2; ui windows $PID; shot alert-clicked 0 0 $W 768
wait
pkill -x StatsLite; sleep 1

part "first launch of a download"
rm -rf "$APP"; ditto build/StatsLite.app "$APP"
xattr -wr com.apple.quarantine "0081;$(printf %x $(date +%s));Safari;$(uuidgen)" "$APP"
open "$APP"; sleep 8; shot blocked 0 0 $W 768; ui windows 0 1 | cut -c1-150
A=$(pgrep -x CoreServicesUIAgent); echo "agent $A"; [ -n "$A" ] && ui tree $A 8; [ -n "$A" ] && ui do $A "Done"; sleep 1
open "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?Security"; sleep 12; shot privacy 0 0 $W 768
S=$(pgrep -x "System Settings"); ui tree $S 30 | grep -i -B3 -A6 "stats lite\|open anyway" | head -60
ui do $S "Open Anyway"; sleep 4; shot anyway 0 0 $W 768; ui windows 0 1 | cut -c1-150
A=$(pgrep -x CoreServicesUIAgent); [ -n "$A" ] && ui tree $A 8
exit 0
