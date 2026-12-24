#!/bin/bash
# A second copy opened from another folder while the first runs: does the newer one take over,
# with one item, the history and the settings, and what if both start at the same time?
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
A="/Applications/Stats Lite.app"; mkdir -p ~/Downloads/probe; B=~/Downloads/probe/"Stats Lite.app"
curl -fsSL -o $OUT/r.zip https://github.com/dan-v/stats-lite/releases/download/v0.2.0/StatsLite.zip && ditto -x -k $OUT/r.zip $OUT/released
ditto "$OUT/released/Stats Lite.app" "$A"; ditto build/StatsLite.app "$B"
H=~/Library/"Application Support"/dev.statslite.app/history
who() { ps -axo pid=,lstart=,comm= | grep "MacOS/StatsLite" | sed "s,$HOME,~,"; }
held() { python3 - "$H" <<'P'
import fcntl, sys
f = open(sys.argv[1], "r+b")
try: fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB); print("history: nobody has it")
except OSError: print("history: held")
P
lsof -nP "$H" 2>/dev/null | awk 'NR > 1 {print "  open in", $2, $4}'; }

part "the released one runs for 80 seconds"
open "$A"; sleep 80; who; held; cp "$H" $OUT/before
part "then the new one is opened from another folder"
open "$B"; for i in 1 2 3 4 5 6; do sleep 1; who | sed "s/^/  $i s: /"; done; held; shot one-item $((W - 700)) 0 700 40
python3 - "$OUT/before" "$H" <<'P'
import sys
a, b = (open(p, "rb").read() for p in sys.argv[1:])
print("bytes", len(a), len(b), "different", sum(x != y for x, y in zip(a, b)), "not zero before", sum(x != 0 for x in a), "after", sum(x != 0 for x in b))
P
part "and the released one again"
open "$A"; sleep 5; who; held; pkill -x StatsLite; sleep 2
part "both at the same time, five times (new builds)"
rm -rf "$A"; ditto build/StatsLite.app "$A"
for i in 1 2 3 4 5; do open "$A" & open "$B" & wait; sleep 6; echo "$i: $(pgrep -x StatsLite | wc -l) running"; who; held; pkill -x StatsLite; sleep 2; done
part "the same copy opened twice"
open "$A"; sleep 3; open "$A"; sleep 3; who; pkill -x StatsLite
part "log"
within 50 log show --last 6m --style compact --predicate 'process == "StatsLite" AND messageType >= 16' 2>/dev/null | cut -c1-200 | sort | uniq -c | sort -rn | head -20
rm -rf ~/Downloads/probe "$A"
exit 0
