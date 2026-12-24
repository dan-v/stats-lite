#!/bin/bash
# macOS 27 sometimes leaves a new item out of the menu bar, most often when the wallpaper changed
# just before. A picture of the screen seems to bring it back, so here every start gets one first
# picture only. How long does it last, and which remedy brings it back without a picture?
. probe/lib.sh
build_tools
for t in wall seen gone; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -o $OUT/$t || exit 1; done
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
i=0
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n " $N"; }
walls() { i=$((i + 1)); $OUT/wall 0 $((i % 2)) >/dev/null; sleep 2; }
bar() { ui windows 0 20 | grep -v "Wallpaper\|Dock" | cut -c1-120; }
end() { kill $P 2>/dev/null; wait $P 2>/dev/null; sleep 0.7; }
walls; echo -n "nothing:"; count; echo
if [ "${PART:-when}" = when ]; then
    part "new wallpaper, start, first picture after so many seconds, second one a second later"
    for d in 1 3 6 12 30 1 3 6 12; do walls; $OUT/gone 90 & P=$!; sleep $d; echo -n "$d s:"; count; sleep 1; count; echo; end; done
    part "the windows while it is missing, then after the first picture"
    walls; $OUT/gone 90 & P=$!; sleep 4; bar; kill -HUP $P; sleep 0.3; count; echo; sleep 1; bar; kill -HUP $P; sleep 0.3; count; echo; end
    part "no new wallpaper: one item goes, the next comes at once, first picture after 5 s"
    for n in 1 2 3 4; do $OUT/gone 90 & Q=$!; sleep 2; kill $Q; $OUT/gone 90 & P=$!; sleep 5; count; end; done; echo
    part "our app: new wallpaper, start, first picture after 10 s; then without a new wallpaper"
    for n in 1 2 3; do walls; open build/StatsLite.app; sleep 10; count; sleep 1; count; echo; pkill -x StatsLite; sleep 1; done
    for n in 1 2 3; do sleep 2; open build/StatsLite.app; sleep 10; count; sleep 1; count; echo; pkill -x StatsLite; sleep 1; done
    part "our app started at once after it was quit"
    for n in 1 2 3; do open build/StatsLite.app; sleep 3; pkill -x StatsLite; sleep 0.3; open build/StatsLite.app; sleep 6; count; pkill -x StatsLite; sleep 1; done; echo
else
    part "new wallpaper, start, 4 s, a remedy, 1.5 s, first picture"
    for n in 1 2 3; do
        for try in "URG none" "WINCH drawn again" "PROF brought to the front" "USR2 another width" "USR1 hidden and shown" "INFO a new item"; do
            walls; $OUT/gone 90 & P=$!; sleep 4; set -- $try; kill -$1 $P; shift; sleep 1.5; echo -n "$*:"; count; echo; end
        done
    done
    part "things that happen by themselves: 4 s, then this, 1.5 s, first picture"
    for n in 1 2; do
        walls; $OUT/gone 90 & P=$!; sleep 4; ui move 700 10; sleep 1.5; echo -n "the mouse over the menu bar:"; count; echo; ui move 300 500; end
        walls; $OUT/gone 90 & P=$!; sleep 4; ui click 300 500; sleep 1.5; echo -n "a click on the desktop:"; count; echo; end
        walls; $OUT/gone 90 & P=$!; sleep 4; open -a TextEdit; sleep 2.5; echo -n "another app in front:"; count; echo; pkill -x TextEdit; osa 'tell application "Finder" to activate' >/dev/null; end
        walls; $OUT/gone 90 & P=$!; sleep 4; $OUT/gone 3 & sleep 1.5; echo -n "a second item comes:"; count; echo; end; sleep 2
    done
fi
exit 0
