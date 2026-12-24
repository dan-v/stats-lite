#!/bin/bash
# macOS 27: the app was started while the menu bar was hidden, then the setting was turned off, and the
# tiles stayed slow. What does the app see, and when? A build that says so in the log.
. probe/lib.sh
build_tools
sw_vers -productVersion
python3 - <<'P'
p='src/app/main.m'; s=open(p).read()
a='    if (!there) [self lookForMenuBarIn:60];'
assert a in s
s=s.replace(a,'    fprintf(stderr, "%.1f looked: there %d, hidden so far %d\\n", CFAbsoluteTimeGetCurrent(), there, _barHidden);\n'+a)
b='- (void)lookForMenuBarIn:(NSTimeInterval)delay {\n'
assert b in s
s=s.replace(b,b+'    fprintf(stderr, "%.1f will look in %.0f\\n", CFAbsoluteTimeGetCurrent(), delay);\n')
open(p,'w').write(s)
P
sleep 1; make 2>&1 | grep -i "warning\|error"
hide() { osa "tell application \"System Events\" to set autohide menu bar of dock preferences to $1" >/dev/null; echo "$(now) hide $1, the setting says $(osa 'tell application "System Events" to get autohide menu bar of dock preferences')"; }
now() { python3 -c 'import time; print("%.1f" % (time.time() - 978307200))'; }
there() { ui windows 0 20 | grep -c "level 24 "; }
start() { pkill -x StatsLite; sleep 1; : >$OUT/log; open --stderr $OUT/log build/StatsLite.app; sleep 2; PID=$(pgrep -x StatsLite); echo "$(now) started"; }
see() { for i in $(seq $1); do echo "$(now) windows $(there), $($OUT/meter 8 $PID)"; done; }
nap() { sudo taskinfo $PID 2>/dev/null | grep -i "nap\|suppress\|throttl\|role\|latency\|darwinbg" | tr -s ' \t' ' ' | tr '\n' ';'; echo; }
ui move 300 500
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
start; sleep 6
for round in 1 2 3; do
  part "$round: full screen, then hidden, started, and the setting turned off, nobody touches anything"
  $OUT/item cover full 12 >/dev/null; sleep 9
  hide true; sleep 4; start; sleep 38; echo "$(now) $($OUT/meter 20 $PID)"
  hide false; sleep 66; echo "$(now) $($OUT/meter 20 $PID), windows $(there)"; corner back$round
  see 1; cat $OUT/log
done
pkill -x StatsLite; exit 0
