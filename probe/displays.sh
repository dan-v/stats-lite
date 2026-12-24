#!/bin/bash
# Two displays, the second made of nothing: is the item the same on both, where does the panel
# open, and what happens when a display goes away. First the app as it is, then with the fixes.
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/second.m -framework AppKit -o $OUT/second || exit 1
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
APP="/Applications/Stats Lite.app"
ditto build/StatsLite.app $OUT/plain.app
for p in probe/[0-9]-*.patch; do git apply $p || exit 1; done; make 2>&1 | grep -i "warning\|error"; ditto build/StatsLite.app $OUT/fixed.app
main_width() { W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}'); }
plug() { $OUT/second 1440 900 $1 5000 0 >$OUT/second.out 2>&1 & SECOND=$!; sleep 5; main_width; }
unplug() { kill $SECOND; wait $SECOND 2>/dev/null; sleep ${1:-4}; main_width; }
both() { # name: the right ends of both menu bars, at the same moment
    rm -f $OUT/a.png $OUT/b.png; within 15 screencapture -x $OUT/a.png $OUT/b.png
    for d in a b; do
        [ -f $OUT/$d.png ] || continue
        read PW PH <<<"$(sips -g pixelWidth -g pixelHeight $OUT/$d.png | awk '/pixel/ {printf "%s ", $2}')"
        s=1; [ "$PW" -gt 2000 ] && s=2
        sips -c $((32 * s)) $((520 * s)) --cropOffset 0 $((PW - 520 * s)) -s format jpeg -s formatOptions 85 $OUT/$d.png --out $OUT/$1-$d.jpg >/dev/null 2>&1 && picture $1-$d $OUT/$1-$d.jpg
    done
}
busy() { for i in 1 2 3; do yes >/dev/null & done; sleep $1; }
idle() { killall yes 2>/dev/null; sleep $1; }
A() { pgrep -x MenuBarAgent; }
places() { # x of everything as wide as our item, on any display
    { [ -n "$(A)" ] && ui tree $(A) 6; ui windows 0 20; } | sed -n -e "s/.*AXButton.*\[\([0-9]*\) [0-9]* ${IW}x[0-9]*\].*/\1/p" -e "s/.* at \([0-9]*\) [0-9]*, $((IW + 14))x.*/\1/p" | sort -n | uniq
}
there() { places | awk -v w=$W '$1 >= w {print; exit}'; }
here() { places | awk -v w=$W '$1 < w {print; exit}'; }
panel() { ui windows $PID | grep "324x\|420x" || echo "  no panel"; }
try() {
    part "$1"
    rm -rf "$APP"; ditto $OUT/$1.app "$APP"; open "$APP"; sleep 7; PID=$(pgrep -x StatsLite); read X Y IW IH <<<"$(ui item $PID)"; echo "item at $X, $IW wide"
    plug 2; sleep 5; echo "second display plugged in, the first is $W wide, items at: $(places | tr '\n' ' ')"; both $1-start
    busy 4; both $1-busy; idle 5; both $1-idle
    echo "k instr/s median, mean, wake-ups/s, mW, MB, %: $($OUT/meter 10 $PID)"
    ui click $((W + 300)) 600; sleep 3; echo "now the second is the active one, items at: $(places | tr '\n' ' ')"; both $1-second; busy 4; both $1-second-busy; idle 5; both $1-second-idle
    T=$(there); echo "a click on it there, at ${T:-nowhere}"; [ -n "$T" ] || T=$((W + 1440 - 458))
    ui click $((T + 30)) 12; sleep 2; panel; shot $1-panel $((W + 700)) 0 740 640; both $1-open
    ui click $((T + 30)) 12; sleep 1.5; echo "the same tile again:"; panel
    ui click $((T + 30)) 12; sleep 1.5; H=$(here); echo "open there, then a click on the first display, at ${H:-nowhere}"; [ -n "$H" ] || H=$((W - 458)); ui click $((H + 30)) 12; sleep 2; panel
    ui click $((H + 30)) 12; sleep 1.5; echo "the same tile again:"; panel; ui key 53; sleep 1
    ui click $((W + 300)) 600; sleep 1; T=$(there); ui click $((${T:-$((W + 982))} + 30)) 12; sleep 2; echo "open there, then unplugged:"; panel; unplug; echo "after:"; panel; ui windows $PID; both $1-unplugged
    read X Y IW IH <<<"$(ui item $PID)"; ui click $((X + 30)) 12; sleep 2; echo "a click:"; panel; ui key 53; sleep 1
    plug 1; sleep 3; both $1-plain; echo "$($OUT/meter 6 $PID)"; unplug 2; ps -o rss=,time= -p $PID
    pkill -x StatsLite; sleep 1
}
try plain
try fixed
exit 0
