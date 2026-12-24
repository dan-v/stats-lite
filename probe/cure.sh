#!/bin/bash
# When the window server does not come to rest after a start of our app on macOS 27, what ends it?
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/seen.m -framework AppKit -o $OUT/seen || exit 1
clang -O1 -fobjc-arc -w -dynamiclib probe/cure.m -framework AppKit -framework QuartzCore -o $OUT/cure.dylib || exit 1
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $6}'; }
high() { awk -v v="$1" 'BEGIN {exit !(v > 3)}'; }
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n "$N"; }
begin() { open --env DYLD_INSERT_LIBRARIES=$OUT/cure.dylib "/Applications/Stats Lite.app"; }
sleep 40; echo "nothing: $(server 5)"
begin; sleep 3; P=$(pgrep -x StatsLite); kill -HUP $P; sleep 1; log show --last 20s --style compact --predicate 'process == "StatsLite" AND eventMessage CONTAINS "cure:"' 2>/dev/null | tail -1 | cut -c1-220; vmmap $P 2>/dev/null | grep -c cure.dylib; pkill -x StatsLite; sleep 2
ALL=("URG nothing" "USR2 another width" "USR1 hidden and shown" "WINCH drawn again" "PROF to the front" "XCPU button hidden and shown" "XFSZ a picture for a moment")
n=${FIRST:-0}
part "% of a core of the window server at second 4 to 7 after a start, then after each remedy, until it is quiet"
for i in $(seq 1 ${STARTS:-15}); do
    begin; sleep 4; P=$(pgrep -x StatsLite); s=$(server 3); echo -n "$i: $s"
    if high $s; then
        for t in 0 1 2 3 4 5 6; do
            set -- ${ALL[$(((n + t) % 7))]}; kill -$1 $P; shift; sleep 1.2; s=$(server 3); echo -n " | $*: $s"; high $s || break
        done
        n=$((n + 1))
    fi
    echo " | $(count)"; pkill -x StatsLite; sleep 1.5
done
exit 0
