#!/bin/bash
# How long does the window server stay busy after a start of our app on macOS 27, if nobody takes a
# picture? And does it start again later, at an update of the tiles?
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/seen.m -framework AppKit -o $OUT/seen || exit 1
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $6}'; }
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n "$N"; }
sleep 45; echo "nothing: $(server 6)"
part "% of a core of the window server, every 6 seconds after a start; then colored pixels, and 6 seconds more"
for i in 1 2 3 4; do
    open "/Applications/Stats Lite.app"; sleep 3; echo -n "$i:"
    for s in 1 2 3 4 5 6 7 8 9 10; do echo -n " $(server 6)"; done
    echo -n "  | $(count) |"; sleep 1; echo " $(server 6)"; pkill -x StatsLite; sleep 2
done
exit 0
