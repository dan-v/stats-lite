#!/bin/bash
# In three of seven pictures of two displays on macOS 27 an item was missing in the menu bar one
# works with, ours and that of a small program. When does that happen, does it pass, what helps?
. probe/lib.sh
build_tools
for t in second wall seen gone; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -o $OUT/$t || exit 1; done
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
$OUT/second 1440 900 2 5000 0 & SECOND=$!; sleep 5
n=0
count() { # colored pixels at the right end of both menu bars
    rm -f $OUT/a.png $OUT/b.png; within 15 screencapture -x $OUT/a.png $OUT/b.png
    A=$($OUT/seen $OUT/a.png 520 1); B=$($OUT/seen $OUT/b.png 520 2); echo -n " $A/$B"
}
keep() { # name: the picture that count has taken
    for d in a b; do
        s=1; [ $d = b ] && s=2
        w=$(sips -g pixelWidth $OUT/$d.png | awk '/pixelWidth/ {print $2}')
        sips -c $((32 * s)) $((520 * s)) --cropOffset 0 $((w - 520 * s)) -s format jpeg -s formatOptions 85 $OUT/$d.png --out $OUT/$1-$d.jpg >/dev/null 2>&1 && picture $1-$d $OUT/$1-$d.jpg
    done
}
bar() { ui windows 0 20 | grep -v "Wallpaper\|Dock" | cut -c1-120; }
missing() { [ "${A:-0}" -lt $1 ]; }
small() { # name: five starts of the small program
    part "$1"; local walls=${2:-}
    for i in 1 2 3 4 5 6; do
        [ "$walls" = wall ] && { $OUT/wall 0 $((i % 2)) >/dev/null; $OUT/wall 1 $((1 - i % 2)) >/dev/null; sleep 2; }
        $OUT/gone 60 & P=$!; echo -n "$i:"
        for s in 1 1 2 2; do sleep $s; count; done; echo
        if missing 200; then
            n=$((n + 1)); [ $n -le 3 ] && { keep "missing-$n"; echo "  windows:"; bar; kill -HUP $P; sleep 0.5; }
            for try in "WINCH drawn again" "PROF brought to the front" "USR2 another width" "USR1 hidden and shown" "INFO a new item"; do
                set -- $try; kill -$1 $P; sleep 2; shift; echo -n "  $*:"; count; echo; missing 200 || break
            done
        fi
        kill $P; wait $P 2>/dev/null; sleep 0.7
    done
}
app() {
    part "$1"; local walls=${2:-}
    for i in 1 2 3 4 5; do
        [ "$walls" = wall ] && { $OUT/wall 0 $((i % 2)) >/dev/null; $OUT/wall 1 $((1 - i % 2)) >/dev/null; sleep 2; }
        open build/StatsLite.app; echo -n "$i:"; for s in 3 3 5; do sleep $s; count; done; echo
        if missing 200; then
            n=$((n + 1)); keep "app-missing-$n"; bar; X=$(ui rights | head -3); echo "$X"
            sleep 20; echo -n "  20 s later:"; count; echo
            ui click $((1920 + 300)) 600; sleep 2; echo -n "  the other display is the active one:"; count; echo
            ui click 300 600; sleep 2; echo -n "  and this one again:"; count; echo
        fi
        pkill -x StatsLite; sleep 1.5
    done
}
fresh() { # as walls.sh does it
    defaults write com.apple.universalaccess reduceTransparency -bool false; defaults write -g SLSMenuBarUseBlurredAppearance -bool false
    killall universalaccessd ControlCenter SystemUIServer MenuBarAgent Dock 2>/dev/null; sleep 6
    echo -n "nothing:"; count; echo
}
echo -n "nothing:"; count; echo
if [ "${PART:-small}" = small ]; then
    small "as the machine comes"
    small "a new wallpaper 2 s before each start" wall
    fresh
    small "transparency on, menu bar and Dock started again"
    small "and a new wallpaper before each start" wall
else
    app "our app, as the machine is"
    app "our app, a new wallpaper before each start" wall
    fresh
    app "transparency on, menu bar and Dock started again, a new wallpaper before each start" wall
fi
kill $SECOND; sleep 3
[ "${PART:-small}" = small ] && small "one display, a new wallpaper before each start" wall || app "one display, a new wallpaper before each start" wall
exit 0
