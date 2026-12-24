#!/bin/bash
# On macOS 27 the window server took up to 30% of a core after half of our starts, and the item was
# missing. Does that happen to every kind of item, or only to ours? No picture before the
# measurement, because a picture seems to end it.
. probe/lib.sh
build_tools
for t in seen kinds; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -framework IOSurface -o $OUT/$t || exit 1; done
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $3, $6}'; }  # seconds: wake-ups a second, % of a core
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n "$N"; }
sleep 45; echo "nothing: $(server 6), $(count) colored"
names=("a text that stays" "a picture that stays" "a text that changes" "a layer that stays" "a layer that changes" "a layer that changes, from another thread" "a picture that changes")
for k in $KINDS; do
    part "${names[$k]}: wake-ups a second and % of a core of the window server from second 4 to 9; colored pixels"
    for i in 1 2 3 4 5 6 7 8; do
        $OUT/kinds $k 60 & P=$!; sleep 4; s=$(server 5); echo "$s  $(count)"; kill $P; wait $P 2>/dev/null; sleep 1.5
    done
done
exit 0
