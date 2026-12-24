#!/bin/bash
# What happens to the app when things around it change: the program that draws the menu bar
# starts again, the app is held for a while, the display changes.
. probe/lib.sh
build_tools
clang -O1 -w probe/mode.c -framework ApplicationServices -o $OUT/mode
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
open "/Applications/Stats Lite.app"; sleep 15; PID=$(pgrep -x StatsLite); corner start
open_panel() { X=$(ui item $PID | awk '{print $1 + 30}'); ui click $X 15; sleep 2; shot $1 $((W - 640 > 0 ? W - 640 : 0)) 0 640 640; ui windows $PID; ui key 53; sleep 1; }
part "the menu bar's own program starts again"
for n in MenuBarAgent ControlCenter SystemUIServer; do
    pgrep -x $n >/dev/null || continue
    echo "-- $n"; killall $n; sleep 3; corner $(echo $n | tr A-Z a-z)-3; sleep 7; corner $(echo $n | tr A-Z a-z)-10; ui item $PID; ps -o rss=,time= -p $PID
done
sleep 5; corner later; open_panel panel-after-restart
part "held for 40 seconds"
kill -STOP $PID; sleep 40; kill -CONT $PID; sleep 1; corner held-1; sleep 3; corner held-4; open_panel panel-after-hold
part "another display mode"
$OUT/mode list | sort -u | head -40
for m in "1920 1080 1" "1280 800 1" "800 600 1" "1024 768 2"; do
    $OUT/mode set $m || { echo "no $m"; continue; }
    sleep 4; W=$(echo $m | cut -d' ' -f1); n=$(echo $m | tr ' ' x); corner mode$n; open_panel panel$n
done
$OUT/mode set 1024 768 1; sleep 4; W=1024; corner back; open_panel panel-back
part "the display changes while the panel is open"
X=$(ui item $PID | awk '{print $1 + 30}'); ui click $X 15; sleep 2; $OUT/mode set 1280 800 1; sleep 3; W=1280; ui windows $PID; corner changed 640
kill $PID; sleep 2; $OUT/mode set 1024 768 1; sleep 3; W=1024
part "the button for what does not fit"
mkdir -p $OUT/two && ditto build/StatsLite.app "$OUT/two/Second.app" && plutil -replace CFBundleIdentifier -string dev.statslite.second "$OUT/two/Second.app/Contents/Info.plist" && codesign --force --sign - "$OUT/two/Second.app" 2>/dev/null
open "$OUT/two/Second.app"; sleep 5; open "/Applications/Stats Lite.app"; sleep 8; corner overflow
A=$(pgrep -x MenuBarAgent); [ -n "$A" ] && { ui tree $A 4 | grep -i "hidden\|225x24"; B=$(ui tree $A 2 | sed -n 's/.*Show Hidden Menu Bar Items \[\([0-9]*\) .*/\1/p' | head -1); echo "button at $B"; ui click $((B + 9)) 15; sleep 2; shot shown 0 0 $W 200; ui tree $A 4 | grep -i "hidden\|225x24"; ui click $((B - 100)) 15; sleep 2; shot shown-click 0 0 $W 640; }
pkill -x StatsLite
exit 0
