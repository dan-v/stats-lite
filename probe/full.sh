#!/bin/bash
# Does our item, which changes every second, keep the menu bar on the screen while a window is in
# full screen, or while the menu bar hides itself? Others report that on macOS 27.
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
osa 'tell application "Finder" to activate' >/dev/null
for p in probe/[0-9]-*.patch; do [ "${1:-}" = plain ] || git apply $p || exit 1; done; make 2>&1 | grep -i "warning\|error"
defaults write dev.statslite.app refresh -int 1
open build/StatsLite.app; sleep 8; PID=$(pgrep -x StatsLite); corner before
part "a window in full screen, the mouse stays where it is"
ui move 300 500; $OUT/item cover full 26 >/dev/null & sleep 6; corner full-6; sleep 5; corner full-12; yes >/dev/null & Y=$!; sleep 5; corner full-18-busy; kill $Y; wait $! 2>/dev/null; sleep 8
corner after
part "the menu bar hides itself"
osa 'tell application "System Events" to set autohide menu bar of dock preferences to true'; sleep 5; corner hides-5; yes >/dev/null & Y=$!; sleep 5; corner hides-10-busy; kill $Y; sleep 4; corner hides-14
osa 'tell application "System Events" to set autohide menu bar of dock preferences to false'; sleep 3; corner back
pkill -x StatsLite
exit 0
