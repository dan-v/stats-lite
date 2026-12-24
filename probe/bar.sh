#!/bin/bash
# macOS 27, the finished 0.2.1: do the tiles slow down while the menu bar is hidden, and speed up again
# when it is back, whichever way it went? Wake-ups a second tell: about 0.5 at full speed, 0.25 to 0.4 slow.
. probe/lib.sh
build_tools
sw_vers -productVersion
hide() { osa "tell application \"System Events\" to set autohide menu bar of dock preferences to $1" >/dev/null; }
rate() { echo "$1: $($OUT/meter 20 $PID)"; }
there() { ui windows 0 20 | grep -c "level 24 "; }
start() { pkill -x StatsLite; sleep 1; open build/StatsLite.app; sleep $1; PID=$(pgrep -x StatsLite); }
ui move 300 500
part "columns: k instr/s median, mean, wake-ups/s, mW, MB, %"
start 40; rate "menu bar there, 40 s after the start"
hide true; sleep 5; echo "hidden, windows of the menu bar: $(there)"; rate "hidden by the setting while the app runs"
hide false; sleep 66; echo "back, windows: $(there)"; rate "66 s after the setting was turned off"
$OUT/item cover full 40 >/dev/null & sleep 8; echo "full screen, windows: $(there)"; rate "in full screen"; wait $! 2>/dev/null; sleep 9; rate "9 s after full screen"
hide true; sleep 4; start 40; rate "started while it was hidden, 40 s after"
hide false; sleep 66; rate "66 s after the setting was turned off"
part "displays off and on"
pmset displaysleepnow; sleep 6; rate "off"; caffeinate -u -t 3; sleep 5; rate "on again"
pkill -x StatsLite; exit 0
