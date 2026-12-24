#!/bin/bash
# When does macOS 27 leave our item out after a start? How long the app ran before and how long it
# was away seem to matter. Then the same with a variant of the app, see variants.sh.
#   PLAN: "variant:runs for:is away for" ...   ROUNDS
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/seen.m -framework AppKit -o $OUT/seen || exit 1
[ "${AS_IT_IS:-}" ] || git apply probe/variants.diff || exit 1
make 2>&1 | grep -i "warning\|error"
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $6}'; }
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n "$N"; }
sleep 60; echo "nothing: $(server 5)"
echo "% of a core of the window server from second 4 to 7 after the start, colored pixels then"
for round in $(seq 1 $ROUNDS); do
    for x in $PLAN; do
        IFS=: read v run away <<<"$x"
        sleep $away; open --env VARIANT=$v "/Applications/Stats Lite.app"; sleep 4; s=$(server 3); c=$(count); sleep $((run - 7)); pkill -x StatsLite
        echo "variant $v after being away $away s, runs $run s: $s $c"
    done
done | tee $OUT/all; sort $OUT/all | awk -F: '{split($2, a, " "); n[$1]++; bad[$1] += a[1] > 3; miss[$1] += a[2] < 200} END {for (k in n) print bad[k] " of " n[k] " busy, " miss[k] " missing: " k}' | sort -k6
exit 0
