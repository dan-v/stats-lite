#!/bin/bash
# VoiceOver presses with Control and Option held. Control alone means "menu" to the item. Which of the two opens?
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
shopt -s nullglob
P=$(printf '%s\n' probe/[0-9]*-*.patch | sort -t/ -k2 -n)
for p in $P; do case $p in *17-*) make 2>&1 | grep -i "warning\|error"; ditto build/StatsLite.app $OUT/before.app;; esac; git apply $p || exit 1; done
[ -d $OUT/before.app ] || ditto build/StatsLite.app $OUT/before.app  # no patches: the commit as it is, twice
for p in probe/review/*.patch; do git apply $p && echo "$p" || exit 1; done
rm -rf build; make 2>&1 | grep -i "warning\|error"; ditto build/StatsLite.app $OUT/after.app  # make 3.81 does not see a change within the same second
cmp $OUT/before.app/Contents/MacOS/StatsLite $OUT/after.app/Contents/MacOS/StatsLite | cut -c1-20
seen() { ui windows $PID | grep "level 101" | awk '{for (i = 1; i <= NF; i++) if ($i ~ /^[0-9]+x[0-9]+,$/) s = $i} {print "  -> " (s ~ /^(324|420)x/ ? "panel " : "menu ") s; n = 1} END {if (!n) print "  -> nothing"}'; [ -n "${1:-}" ] && shot $a-$1 $((W - 700)) 0 700 500; }
for a in before after; do
  part "$a"; rm -rf "/Applications/Stats Lite.app"; ditto $OUT/$a.app "/Applications/Stats Lite.app"; open "/Applications/Stats Lite.app"; sleep 9; PID=$(pgrep -x StatsLite)
  read X Y IW IH <<<"$(ui item $PID)"; CX=$((X + 30)) CY=$((Y + IH / 2)); ui move 300 500
  echo "press without keys"; ui press $PID; sleep 1.5; seen; ui press $PID; sleep 1; seen
  echo "press with Control and Option"; ui modifiers 1 59 58; within 9 $OUT/ui press $PID & sleep 2; seen keys; ui modifiers 0 58 59; ui key 53; ui key 53; sleep 1.5; wait
  if pgrep -x MenuBarAgent >/dev/null; then echo "the same through the menu bar's own process"; ui modifiers 1 59 58; within 4 $OUT/ui press $(pgrep -x MenuBarAgent) "Stats Lite" & sleep 2; seen agent; ui modifiers 0 58 59; ui key 53; ui key 53; sleep 1.5; wait; fi
  echo "click with Control"; ui modifiers 1 59; ui click $CX $CY; sleep 1.5; seen; ui modifiers 0 59; ui key 53; sleep 1
  echo "right click"; ui right $CX $CY; sleep 1.5; seen; ui key 53; sleep 1
  echo "click"; ui click $CX $CY; sleep 1.5; seen; ui key 53; sleep 1
  pkill -x StatsLite; sleep 1
done
exit 0
