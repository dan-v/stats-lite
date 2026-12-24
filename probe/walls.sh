#!/bin/bash
# Two displays with different wallpapers: is one menu bar light and the other dark at the same
# time, and what look does macOS give the copy of our item then?
. probe/lib.sh
build_tools
for t in second wall replica; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -framework IOSurface -framework CoreImage -o $OUT/$t || exit 1; done
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
defaults read com.apple.universalaccess 2>&1 | grep -i "transp\|contrast\|motion"; defaults read -g 2>/dev/null | grep -i "menubar\|menu bar\|AppleInterface"
defaults write com.apple.universalaccess reduceTransparency -bool false; defaults write -g SLSMenuBarUseBlurredAppearance -bool false
killall universalaccessd ControlCenter SystemUIServer MenuBarAgent Dock 2>/dev/null; sleep 5
$OUT/second 1440 900 2 5000 0 & SECOND=$!; sleep 5
bars() { # name: the right ends of both menu bars and a bit of the desktop
    rm -f $OUT/a.png $OUT/b.png; within 15 screencapture -x $OUT/a.png $OUT/b.png
    for d in a b; do
        read PW PH <<<"$(sips -g pixelWidth -g pixelHeight $OUT/$d.png | awk '/pixel/ {printf "%s ", $2}')"
        s=1; [ "$PW" -gt 2000 ] && s=2
        sips -c $((48 * s)) $((520 * s)) --cropOffset 0 $((PW - 520 * s)) $OUT/$d.png >/dev/null 2>&1; sips -z 48 520 -s format jpeg -s formatOptions 85 $OUT/$d.png --out $OUT/$1-$d.jpg >/dev/null 2>&1 && picture $1-$d $OUT/$1-$d.jpg
    done
}
for walls in "1 0" "0 1" "1 1" "0 0"; do
    set -- $walls; part "the first screen's wallpaper $1, the second's $2 (0 black, 1 white)"
    $OUT/wall 0 $1; $OUT/wall 1 $2; sleep 3
    $OUT/replica 2 9 & sleep 7; bars "small-$1$2"; wait $!
done
$OUT/wall 0 1; $OUT/wall 1 0; sleep 2
part "the app as it is"
open build/StatsLite.app; sleep 12; bars plain-10; pkill -x StatsLite; sleep 1
part "with the fixes"
for p in probe/[0-9]-*.patch; do git apply $p || exit 1; done; make 2>&1 | grep -i "warning\|error"
open build/StatsLite.app; sleep 12; bars fixed-10
$OUT/wall 0 0; $OUT/wall 1 1; sleep 6; bars fixed-01
pkill -x StatsLite; kill $SECOND
exit 0
