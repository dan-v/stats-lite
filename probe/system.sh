#!/bin/bash
# What the rest of macOS does because of our item: processor time and wake-ups of who draws the menu bar.
. probe/lib.sh
build_tools
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
sleep 240  # a new machine is busy with itself for a while
who() { for n in WindowServer MenuBarAgent ControlCenter Finder StatsLite; do p=$(pgrep -x $n | head -1); [ -n "$p" ] && echo "$n:$p"; done; }
measure() {
    for x in $(who); do ( r=$(sudo $OUT/meter 48 ${x#*:} 2>&1); echo "$1 ${x%:*} $r" ) & done; wait
}
for round in 1 2 3; do
    measure "nothing"
    open "/Applications/Stats Lite.app"; sleep 12; measure "four-tiles"; pkill -x StatsLite; sleep 4
done
defaults write dev.statslite.app tiles "cpu:number,memory:number"; open "/Applications/Stats Lite.app"; sleep 12; corner two-numbers; measure "two-numbers"; measure "two-numbers"; pkill -x StatsLite; sleep 3
defaults write dev.statslite.app tiles "cpu:both,gpu:both,memory:both,disk:both"; defaults write dev.statslite.app refresh 1; open "/Applications/Stats Lite.app"; sleep 12; measure "four-tiles-every-second"
P=$(pgrep -x StatsLite); X=$(ui item $P | awk '{print $1 + 30}'); ui click $X 15; sleep 3; corner panel-open 620; measure "panel-open"
exit 0
