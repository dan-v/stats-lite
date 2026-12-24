#!/bin/bash
# Which of the things our app does at its start leave the item missing on macOS 27, with a window
# server that never comes to rest? One build, whose variants are chosen by a variable:
#   1 no new drawing when only the appearance went back and forth   2 the right width from the start
#   4 no tooltip   8 the width set only when it changes   16 no change of a tile in the first 4 seconds
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/seen.m -framework AppKit -o $OUT/seen || exit 1
git apply probe/variants.diff || exit 1
make 2>&1 | grep -i "warning\|error"
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $6}'; }
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n "$N"; }
sleep 40; echo "nothing: $(server 5)"
for round in 1 2; do for v in $VARIANTS; do
    echo -n "variant $v:"
    for i in 1 2 3 4 5 6; do open --env VARIANT=$v "/Applications/Stats Lite.app"; sleep 4; echo -n " $(server 3)/$(count)"; pkill -x StatsLite; sleep 1.3; done
    echo
done; done
exit 0
