#!/bin/bash
# The app on a machine with a screen that nobody looks at.
. probe/lib.sh
build_tools
part "machine"; sw_vers; sysctl -n machdep.cpu.brand_string hw.ncpu hw.memsize; xcrun --show-sdk-version; launchctl managername; ui rights; spctl --status; date
part "names of drives"
for kind in ExFAT 'MS-DOS FAT32'; do
    hdiutil create -quiet -size 60m -fs "$kind" -volname SLPROBE $OUT/v.dmg && hdiutil attach -quiet -nobrowse $OUT/v.dmg && $OUT/fs /Volumes/SLPROBE
    hdiutil detach -quiet /Volumes/SLPROBE; rm -f $OUT/v.dmg
done
part "api"; $OUT/item api
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
part "everything at the top, screen is $W wide"; ui windows 0 20
shot before 0 0 $W 40

part "the app with its first settings"
ditto build/StatsLite.app "/Applications/Stats Lite.app"
open "/Applications/Stats Lite.app"; sleep 15
PID=$(pgrep -x StatsLite); echo "pid $PID"; ps -o rss=,time= -p $PID
ui tree $PID 5
ui windows $PID
read X Y IW IH <<<"$(ui item $PID)"; echo "item at $X $Y, $IW x $IH"
shot bar $((W - 900 > 0 ? W - 900 : 0)) 0 900 40
[ -n "${IW:-}" ] || exit 0
CY=$((Y + IH / 2)) FIRST=$((X + 30)) LAST=$((X + IW - 30))
AREA="$((X - 500 > 0 ? X - 500 : 0)) 0 900 900"

part "a click on the first tile"; ui click $FIRST $CY; sleep 2; ui windows $PID; shot panel-first $AREA; ui tree $PID 6
part "a click on the last tile"; ui click $LAST $CY; sleep 2; ui windows $PID; shot panel-last $AREA
part "the same tile again"; ui click $LAST $CY; sleep 1; ui windows $PID; shot closed $((X - 200 > 0 ? X - 200 : 0)) 0 600 60
part "keys"; ui click $FIRST $CY; sleep 1; ui key 124; sleep 1; shot arrow $AREA; ui key 53; sleep 1; echo "after Esc:"; ui windows $PID
part "a click elsewhere"; ui click $FIRST $CY; sleep 1; ui windows $PID; ui click 300 500; sleep 1; echo "after:"; ui windows $PID
part "right click"; ui right $FIRST $CY; sleep 1; shot menu $AREA; ui windows $PID; ui key 53; sleep 1
part "tooltip"
for i in 1 2 3; do
    ui move $FIRST $CY; sleep 3; $OUT/tips; [ $i = 1 ] && shot tip $AREA
    [ $i = 2 ] && ui click $FIRST $CY && sleep 1 && ui click $FIRST $CY
    [ $i = 3 ] && ui move $LAST $CY && sleep 2 && $OUT/tips
    ui move 300 500; sleep 3; echo "away:"; $OUT/tips
done
shot after-tips $AREA

part "what is told about being seen, while the menu bar hides and then in full screen"
$OUT/item watch 34 & sleep 3; $OUT/item cover hide 6; sleep 2; $OUT/item cover full 8; sleep 2; wait
part "an item that does not fit"; $OUT/item watch 6 $((W - 200)) & sleep 4; shot overflow 0 0 $W 40; ui windows $PID; wait
part "what the app does meanwhile: k instr/s median, mean, wake-ups/s, mW, MB, % of a core"
echo "in the open"; $OUT/meter 28 $PID
$OUT/item cover full 40 >/dev/null & sleep 5; echo "under a window in full screen"; $OUT/meter 28 $PID; wait
$OUT/item cover hide 40 >/dev/null & sleep 5; echo "menu bar hides itself, for one app"; $OUT/meter 28 $PID; wait
osa 'tell application "System Events" to set autohide menu bar of dock preferences to true'; sleep 3
echo "menu bar hides itself, always"; $OUT/meter 28 $PID; shot bar-hidden $((W - 900 > 0 ? W - 900 : 0)) 0 900 40
ui move $((W / 2)) 0; sleep 2; shot bar-back $((W - 900 > 0 ? W - 900 : 0)) 0 900 40; ui windows $PID; ui move 300 500
osa 'tell application "System Events" to set autohide menu bar of dock preferences to false'; sleep 3

part "settings"; open "/Applications/Stats Lite.app"; sleep 3; ui windows $PID; shot settings 0 0 $W 900; ui tree $PID 7
part "the other appearance, with everything open"
osa 'tell application "System Events" to tell appearance preferences to set dark mode to not dark mode'; sleep 2; shot settings-other 0 0 $W 900
osa 'tell application "System Events" to keystroke "w" using command down'; sleep 1
ui click $FIRST $CY; sleep 2; shot panel-other $AREA
osa 'tell application "System Events" to tell appearance preferences to set dark mode to not dark mode'; sleep 2; shot panel-back $AREA; ui key 53
kill $PID; sleep 2

part "more contrast, less transparency"
defaults write com.apple.universalaccess increaseContrast -bool true 2>&1; defaults write com.apple.universalaccess reduceTransparency -bool true 2>&1; sleep 2
open "/Applications/Stats Lite.app"; sleep 12; PID=$(pgrep -x StatsLite); shot bar-contrast $((W - 900 > 0 ? W - 900 : 0)) 0 900 40
ui click $FIRST $CY; sleep 2; shot panel-contrast $AREA; ui key 53
defaults delete com.apple.universalaccess increaseContrast 2>&1; defaults delete com.apple.universalaccess reduceTransparency 2>&1

part "a second copy from another folder"
mkdir -p $OUT/two && ditto "/Applications/Stats Lite.app" "$OUT/two/Stats Lite.app"
open -n "$OUT/two/Stats Lite.app"; sleep 8; pgrep -x StatsLite | wc -l; shot two $((W - 900 > 0 ? W - 900 : 0)) 0 900 40
pkill -x StatsLite; sleep 1
part "reports"; ls ~/Library/Logs/DiagnosticReports /Library/Logs/DiagnosticReports 2>/dev/null
exit 0
