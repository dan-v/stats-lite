#!/bin/bash
# How an item gets to a second display, and what keeps it fresh there. See replica.m.
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/second.m -framework AppKit -o $OUT/second || exit 1
clang -O1 -fobjc-arc -w probe/replica.m -framework AppKit -framework QuartzCore -framework IOSurface -framework CoreImage -o $OUT/replica || exit 1
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
both() { # name: the right ends of both menu bars, at the same moment
    within 15 screencapture -x $OUT/a.png $OUT/b.png
    for d in a b; do
        read PW PH <<<"$(sips -g pixelWidth -g pixelHeight $OUT/$d.png | awk '/pixel/ {printf "%s ", $2}')"
        s=1; [ "$PW" -gt 2000 ] && s=2
        sips -c $((32 * s)) $((520 * s)) --cropOffset 0 $((PW - 520 * s)) -s format jpeg -s formatOptions 85 $OUT/$d.png --out $OUT/$1-$d.jpg >/dev/null 2>&1 && picture $1-$d $OUT/$1-$d.jpg
    done
}
osa 'tell application "Finder" to activate' >/dev/null
$OUT/second 1440 900 2 $W 0 >$OUT/second.out 2>&1 & SECOND=$!; sleep 6; cat $OUT/second.out; ui rights
for way in 0 1 3 2; do
    part "way $way"
    $OUT/replica $way 17 & P=$!; sleep 7
    ui windows 0 20 | grep " 60x\| 7[0-9]x\| 8[0-9]x"
    for i in 1 2 3; do both w$way-$i; sleep 0.3; done
    wait $P
done
part "a click on the copy goes where"
$OUT/item watch 14 & P=$!; sleep 4; ui windows 0 20 | grep -v Dock | tail -30; wait $P
kill $SECOND; sleep 3
part "one display again"
for way in 0 1; do $OUT/replica $way 9 & P=$!; sleep 5; corner one$way; wait $P; done
exit 0
