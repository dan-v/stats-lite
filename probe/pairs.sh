#!/bin/bash
# Two copies started in the same moment: how often do both stay? Opened, and started from a shell.
. probe/lib.sh
sw_vers -productVersion
make 2>&1 | grep -i "warning\|error"
A="/Applications/Stats Lite.app"; B=$OUT/"Stats Lite.app"; for a in "$A" "$B"; do rm -rf "$a"; ditto build/StatsLite.app "$a"; done
bin() { "$1/Contents/MacOS/StatsLite" >/dev/null 2>&1 & }
count() { sleep 5; echo -n "$(pgrep -x StatsLite | wc -l | tr -d ' ') "; pkill -x StatsLite; sleep 1.5; }
echo -n "opened: "; for i in $(seq 15); do open "$A" & open "$B" & count; done; echo
echo -n "from a shell: "; for i in $(seq 15); do bin "$A"; bin "$B"; count; done 2>/dev/null; echo
rm -rf "$A"; exit 0
