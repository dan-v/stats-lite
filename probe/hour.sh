#!/bin/bash
# An hour of use: does anything grow?
. probe/lib.sh
build_tools
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
sw_vers -productVersion; MINUTES=${1:-10}
codesign -d --entitlements - build/StatsLite.app 2>/dev/null
cat >$OUT/debug.plist <<X
<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict><key>com.apple.security.get-task-allow</key><true/></dict></plist>
X
ditto build/StatsLite.app "/Applications/Stats Lite.app"; codesign --force --sign - --options runtime --entitlements $OUT/debug.plist "/Applications/Stats Lite.app"
open "/Applications/Stats Lite.app"; sleep 20; PID=$(pgrep -x StatsLite)
look() {
    echo "== $1: $(ps -o rss=,time= -p $PID)"; footprint -p $PID 2>/dev/null | grep -i "footprint:" | head -1
    leaks $PID 2>/dev/null | grep "leaks for"; heap $PID 2>/dev/null | grep -i "zones\|all zones\|total" | head -3
    vmmap -summary $PID 2>/dev/null | grep -E "^(MALLOC|IOSurface|CoreAnimation|CG image|TOTAL|Physical|Stack |mapped file)" | cut -c1-110
}
look start
read X Y IW IH <<<"$(ui item $PID)"; CY=$((Y + IH / 2))
END=$((SECONDS + MINUTES * 60)) n=0
while [ $SECONDS -lt $END ]; do
    n=$((n + 1)); echo "$n: $($OUT/meter 40 $PID) $(ps -o rss=,time= -p $PID)"
    ui click $((X + 30 + (n % 4) * 60)) $CY; sleep 8; ui key 124; sleep 3; ui key 124; sleep 3; ui key 53; sleep 1
    [ $n = 5 ] && look "after 5"
    [ $((n % 15)) = 0 ] && look "after $n"
done
look end
$OUT/meter 40 $PID
leaks $PID 2>/dev/null | grep -A3 "ROOT\|STACK OF" | head -80
kill $PID
exit 0
