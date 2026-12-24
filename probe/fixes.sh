#!/bin/bash
# The app with the fixes: highlight, a name for VoiceOver.
. probe/lib.sh
build_tools
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
open "/Applications/Stats Lite.app"; sleep 12; PID=$(pgrep -x StatsLite); ui tree $PID 3; for n in MenuBarAgent ControlCenter; do pgrep -x $n >/dev/null && ui tree $(pgrep -x $n) 4 | grep -B1 -A1 "\[56[0-9] 3 "; done
read X Y IW IH <<<"$(ui item $PID)"; FIRST=$((X + 30)) SECOND=$((X + 90)) CY=$((Y + IH / 2))
try() {
    corner $1-closed; ui click $FIRST $CY; sleep 1.5; corner $1-open 200; ui click $SECOND $CY; sleep 1.5; corner $1-other 200
    ui click $SECOND $CY; sleep 1.5; corner $1-again; ui right $FIRST $CY; sleep 1; corner $1-menu 120; ui key 53; sleep 1.5; corner $1-after-menu
    ui click $FIRST $CY; sleep 1; ui click 300 500; sleep 1.5; corner $1-elsewhere
}
part "light"; try light
osa 'tell application "System Events" to tell appearance preferences to set dark mode to not dark mode'; sleep 3
part "dark"; try dark
$OUT/proto session & P=$!; sleep 2; read SX SY SW SH <<<"$(ui item $P)"; ui click $((SX + SW / 2)) $((SY + SH / 2)); sleep 1.5; corner dark-system 60; kill $P
osa 'tell application "System Events" to tell appearance preferences to set dark mode to not dark mode'; sleep 2
part "VoiceOver"
/System/Library/CoreServices/VoiceOver.app/Contents/MacOS/VoiceOver >/dev/null 2>&1 & sleep 8
shot voiceover 0 0 $W 768; ui tree $PID 3; sleep 4; ui tree $PID 3
$OUT/meter 12 $PID
pkill -x VoiceOver; sleep 3; ui tree $PID 3
part "in full screen: k instr/s median, mean, wake-ups/s, mW, MB, % of a core"
echo "in the open"; $OUT/meter 24 $PID
$OUT/item cover full 34 >/dev/null & sleep 6; echo "under a window in full screen"; $OUT/meter 24 $PID; ui move $((W / 2)) 0; sleep 1; ui move $((W / 2 + 5)) 0; sleep 2; corner full-top; ui move 300 500; wait $!
sleep 3; echo "in the open again"; $OUT/meter 24 $PID
part "the mouse"
$OUT/proto track & P=$!; sleep 2; read X Y IW IH <<<"$(ui item $P)"; glide $((X + IW / 2)) $((Y + IH / 2)); sleep 3; corner track 90; ui move 300 500; sleep 1; kill $P
exit 0
