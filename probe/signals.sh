#!/bin/bash
# How can the owner of a menu bar item tell that nobody sees it?
. probe/lib.sh
build_tools
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
now() { echo "------------ $*"; }
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
part "signals"
$OUT/proto signals 92 & sleep 4
now "an app hides the menu bar"; $OUT/item cover hide 6; sleep 2
now "full screen"; $OUT/item cover full 10 & COVER=$!; sleep 6
now "full screen, pointer at the top"; ui move $((W / 2)) 0; sleep 1; ui move $((W / 2 + 5)) 0; sleep 2; corner full-top; ui move 300 500; wait $COVER; sleep 2
now "hides itself, always"; osa 'tell application "System Events" to set autohide menu bar of dock preferences to true'; sleep 5
now "pointer at the top"; ui move $((W / 2)) 0; sleep 3; corner auto-top; ui move 300 500; sleep 4
now "no longer"; osa 'tell application "System Events" to set autohide menu bar of dock preferences to false'; sleep 5
wait

part "the button for what does not fit"
ditto build/StatsLite.app "/Applications/Stats Lite.app"; open "/Applications/Stats Lite.app"; sleep 8
mkdir -p $OUT/two && ditto build/StatsLite.app "$OUT/two/Second.app" && plutil -replace CFBundleIdentifier -string dev.statslite.second "$OUT/two/Second.app/Contents/Info.plist" && codesign --force --sign - "$OUT/two/Second.app" 2>/dev/null
open "$OUT/two/Second.app"; sleep 8
corner overflow; ui windows 0 20
for p in $(pgrep -x StatsLite); do echo "pid $p:"; ui item $p; done
read X Y <<<"$(for p in $(pgrep -x StatsLite); do ui item $p; done | sort -n | awk '$1 > 0 {print $1, $2; exit}')"
echo "left end at $X"
ui tree $(pgrep -x MenuBarAgent) 4 | head -40
for x in $((X - 28)); do ui click $x 15; sleep 2; shot opened$x 0 0 $W 400; ui windows 0 20; ui key 53; sleep 1; done
pkill -x StatsLite; sleep 1

part "the display sleeps"
open "/Applications/Stats Lite.app"; sleep 8; PID=$(pgrep -x StatsLite)
echo "awake"; $OUT/meter 16 $PID
sudo pmset displaysleepnow; sleep 4; echo "asleep"; $OUT/meter 16 $PID; pmset -g log | grep -i "display is turned" | tail -2
caffeinate -u -t 3; sleep 3; echo "awake again"; $OUT/meter 16 $PID; corner after-sleep
FIRST=$(ui item $PID | awk '{print $1 + 30}'); ui click $FIRST 15; sleep 2; shot after-sleep-panel $((W - 600)) 0 600 620; ui key 53
kill $PID
exit 0
