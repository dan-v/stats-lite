#!/bin/bash
# On a real Mac, 3 minutes, with the screen unlocked and nobody touching it: does macOS keep drawing
# the menu bar after a start of Stats Lite, and are the tiles there? No root, changes nothing.
#   sh starts.sh ["/Applications/Stats Lite.app"]
# Good: the numbers after the start stay near those without. On GitHub's macOS 27 the window server
# took 25 to 30% after many starts, and the tiles were missing until it was over. That only happened
# if the app had run for more than some 10 seconds before, so every start gets 15.
APP="${1:-/Applications/Stats Lite.app}"
spent() { ps -o time= -p "$(pgrep -x "$1" | head -1)" 2>/dev/null | awk -F: '{print $(NF - 1) * 60 + $NF + (NF > 2 ? $1 * 3600 : 0)}'; }
busy() { # seconds: % of a core of the window server and of the menu bar's own program
    a=$(spent WindowServer) b=$(spent MenuBarAgent); sleep "$1"
    awk -v a="$a" -v b="$b" -v c="$(spent WindowServer)" -v d="$(spent MenuBarAgent)" -v s="$1" 'BEGIN {printf "%.1f/%.1f", (c - a) * 100 / s, (d - b) * 100 / s}'
}
sw_vers -productVersion
running=$(pgrep -x StatsLite | wc -l | tr -d " ")
pkill -x StatsLite; sleep 2
for i in 1 2 3 4 5 6 7 8; do
    without=$(busy 5); open "$APP"; sleep 3; with=$(busy 6); later=$(busy 6)
    echo "$i: without $without, second 3 to 9 $with, 9 to 15 $later   (window server/menu bar, % of a core)"
    pkill -x StatsLite; sleep 1.5
done
[ "$running" = 0 ] || open "$APP"
