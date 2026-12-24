#!/bin/bash
# The app is replaced while it runs: by Finder, as people do it, and from a shell. What does macOS say,
# what runs afterwards, and what happens to history and settings?
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
A="/Applications/Stats Lite.app"; N=~/Downloads/probe; mkdir -p $N; NEW="$N/Stats Lite.app"
curl -fsSL -o $OUT/r.zip https://github.com/dan-v/stats-lite/releases/download/v0.2.0/StatsLite.zip && ditto -x -k $OUT/r.zip $OUT/released
version() { plutil -extract CFBundleShortVersionString raw "$1/Contents/Info.plist" 2>&1; }
fresh() { pkill -x StatsLite; sleep 1; rm -rf "$A" "$NEW"; ditto "$OUT/released/Stats Lite.app" "$A"; ditto build/StatsLite.app "$NEW"; xattr -cr "$A" "$NEW"; open "$A"; sleep 8; PID=$(pgrep -x StatsLite); echo "running: $PID, on disk $(version "$A")"; }
after() { P=$(pgrep -x StatsLite | tr '\n' ' '); echo "on disk $(version "$A"), running: ${P:-nothing}(before: $PID)"; open "$A"; sleep 5; P=$(pgrep -x StatsLite | tr '\n' ' '); echo "opened again: ${P:-nothing}"; for p in $P; do ui tree $p 9 | grep -i "version\|0\.2\.[01]" | cut -c1-160; ps -o etime= -p $p; done; shot $1 0 0 $W 768; }
H=~/Library/"Application Support"/dev.statslite.app/history
part "Finder, asked by a script to replace it"
fresh; osa "tell application \"Finder\" to duplicate (POSIX file \"$NEW\" as alias) to (POSIX file \"/Applications\" as alias) with replacing"; sleep 3; after script
part "Finder, copied and pasted by hand"
fresh; open -R "$NEW"; sleep 3; osa 'tell application "Finder" to activate' >/dev/null; osa 'tell application "System Events" to keystroke "c" using command down'; sleep 1
open /Applications; sleep 3; osa 'tell application "System Events" to keystroke "v" using command down'; sleep 4; shot paste 0 0 $W 768
F=$(pgrep -x Finder); ui tree $F 8 | grep -i "button\|statictext" | grep -i "replace\|keep\|stop\|in use\|open\|already" | cut -c1-260
ui do $F "Replace" ; sleep 4; shot replaced 0 0 $W 768; ui tree $F 8 | grep -i "statictext\|button" | grep -i "use\|open\|quit\|can’t\|OK" | cut -c1-260; ui key 36; sleep 1; after pasted
part "from a shell, removed and copied anew, as make install does"
fresh; S=$(stat -f %z "$H"); rm -rf "$A"; ditto "$NEW" "$A"; sleep 5; after shell; stat -f "history %z bytes (before $S)" "$H"
part "then quit and opened"
pkill -x StatsLite; sleep 2; open "$A"; sleep 5; open "$A"; sleep 3; P=$(pgrep -x StatsLite); ui tree $P 9 | grep -i "version\|0\.2\.[01]" | cut -c1-160
pkill -x StatsLite; ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -i stats; rm -rf $N "$A"; exit 0
