#!/bin/bash
# The menu bar item for people who do not use a mouse: what does VoiceOver get to read, does a
# press through accessibility open the panel, does Ctrl-F8 reach the item? The app as it is, then
# with the fixes.
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app $OUT/plain.app
for p in probe/[0-9]-*.patch; do git apply $p || exit 1; done; make 2>&1 | grep -i "warning\|error"; ditto build/StatsLite.app $OUT/fixed.app
panel() { ui windows $PID | grep "324x\|420x" || echo "  no panel"; }
tell() { ui tree $PID 3; for n in MenuBarAgent ControlCenter; do pgrep -x $n >/dev/null && ui tree $(pgrep -x $n) 6 | grep -i "stats lite"; done; }
go() { rm -rf "/Applications/Stats Lite.app"; ditto $OUT/$1.app "/Applications/Stats Lite.app"; open "/Applications/Stats Lite.app"; sleep 9; PID=$(pgrep -x StatsLite); }
try() {
    go $1; part "$1"; tell
    ui move 300 500; ui press $PID; sleep 1.5; echo "after a press through accessibility:"; panel; shot $1-press $((W - 700)) 0 700 640
    ui press $PID; sleep 1.5; echo "pressed again:"; panel; ui key 53; sleep 1
    if pgrep -x MenuBarAgent >/dev/null; then ui press $(pgrep -x MenuBarAgent) "Stats Lite"; sleep 1.5; echo "pressed in the menu bar's own process:"; panel; ui key 53; sleep 1; fi
    osa 'tell application "System Events" to key code 100 using control down'; sleep 1; ui key 123; sleep 0.5; ui key 123; sleep 0.5; ui key 123; sleep 0.7; shot $1-focus $((W - 700)) 0 700 40
    ui key 36; sleep 1.5; echo "Ctrl-F8, three times left, Return:"; panel; ui key 53; ui key 53; sleep 1
    pkill -x StatsLite; sleep 1
}
try plain
try fixed
part "with VoiceOver switched on in the settings"
defaults write com.apple.universalaccess voiceOverOnOffKey -bool true; sleep 2
for a in plain fixed; do go $a; echo "$a:"; tell; echo "  $($OUT/meter 10 $PID)"; pkill -x StatsLite; sleep 1; done
defaults delete com.apple.universalaccess voiceOverOnOffKey
part "VoiceOver itself, started as with Cmd-F5"
go fixed; osa 'tell application "System Events" to key code 96 using command down'; sleep 10
pgrep -lx VoiceOver; ui windows 0 0 | grep -i voice; shot voiceover 0 0 $W 768; tell
exit 0
