#!/bin/bash
# The released app, built with the SDK of macOS 26, on macOS 27: what of our findings holds for it?
. probe/lib.sh
build_tools
S=$(pwd); W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
sw_vers -productVersion
for t in item proto; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -Wl,-platform_version,macos,13.0,26.5 -o $OUT/$t-26 && vtool -show-build $OUT/$t-26 | grep -i sdk; done
mkdir $OUT/zip && cd $OUT/zip && curl -sSfL -O https://github.com/dan-v/stats-lite/releases/download/v0.2.0/StatsLite.zip && shasum -a 256 StatsLite.zip && ditto -x -k StatsLite.zip . && ls && cd $S
APP="$OUT/zip/Stats Lite.app"; vtool -show-build "$APP/Contents/MacOS/StatsLite" | grep -i "sdk\|minos"
ditto "$APP" "/Applications/Stats Lite.app"; osa 'tell application "Finder" to activate' >/dev/null
open "/Applications/Stats Lite.app"; sleep 15; PID=$(pgrep -x StatsLite); ui tree $PID 3
read X Y IW IH <<<"$(ui item $PID)"; FIRST=$((X + 30)) CY=$((Y + IH / 2))
part "highlight"; corner closed; ui click $FIRST $CY; sleep 1.5; corner open 640; ui key 53; sleep 1
part "right click, then Esc"; ui right $FIRST $CY; sleep 1; corner menu 120; ui key 53; sleep 1.5; corner after-menu
part "tooltip"; ui move 300 500; sleep 1; glide $FIRST $CY; sleep 1; glide $((FIRST + 6)) $CY; sleep 3; corner tip 90; ui move 300 500
part "full screen: k instr/s median, mean, wake-ups/s, mW, MB, % of a core"
echo "in the open"; $OUT/meter 28 $PID
$OUT/item cover full 36 >/dev/null & sleep 6; echo "under a window in full screen"; $OUT/meter 28 $PID; wait
part "the same with small programs of the older SDK"
$OUT/item-26 watch 30 & sleep 3; $OUT/item cover hide 5; sleep 1; $OUT/item cover full 7; sleep 2; wait
for m in 0 2 3; do $OUT/proto-26 light $m & sleep 4; echo "light $m"; corner light$m; kill $!; wait 2>/dev/null; done
for m in 0 1; do
    $OUT/proto-26 tip $m & sleep 2; read TX TY TW TH <<<"$(ui item $!)"; glide $((TX + TW / 2)) $((TY + TH / 2)); sleep 1; glide $((TX + TW / 2 + 4)) $((TY + TH / 2)); sleep 3; corner tip$m 90
    ui move 300 500; kill $!; wait 2>/dev/null
done
$OUT/proto-26 track & P=$!; sleep 2; read TX TY TW TH <<<"$(ui item $P)"; glide $((TX + TW / 2)) $((TY + TH / 2)); sleep 3; corner track 90; ui move 300 500; sleep 1; kill $P
exit 0
