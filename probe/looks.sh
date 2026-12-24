#!/bin/bash
# Names for VoiceOver, ways to look pressed, tooltips, and macOS 27's own kind of session.
. probe/lib.sh
build_tools
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
part "names"
for m in 0 1 2 3 4 5 6; do $OUT/proto label $m & sleep 2.5; echo "label $m"; ui tree $! 4; kill $!; wait 2>/dev/null; done
part "the app itself"
open build/StatsLite.app; sleep 8; PID=$(pgrep -x StatsLite); ui tree $PID 4; kill $PID; sleep 1
part "light"
for m in 0 1 2 3 4; do $OUT/proto light $m & sleep 4; echo "light $m"; corner light$m; kill $!; wait 2>/dev/null; done
part "tooltips"
for m in 0 1 2; do
    $OUT/proto tip $m & sleep 2; read X Y IW IH <<<"$(ui item $!)"; echo "tip $m at $X $Y $IW $IH"
    glide $((X + IW / 2)) $((Y + IH / 2)); sleep 1; glide $((X + IW / 2 + 4)) $((Y + IH / 2)); sleep 3; $OUT/tips; corner tip$m 90
    ui move 300 500; sleep 2; echo "away:"; $OUT/tips; kill $!; wait 2>/dev/null
done
part "a session"
H=$(xcrun --show-sdk-path)/System/Library/Frameworks/AppKit.framework/Headers; grep -n -i -A12 "expandedInterface" $H/NSStatusItem.h | head -150; ls $H | grep -i statusitem
$OUT/proto session & P=$!; sleep 2; read X Y IW IH <<<"$(ui item $P)"; C="$((X + IW / 2)) $((Y + IH / 2))"
ui click $C; sleep 1.5; corner session-on 420
ui click $C; sleep 1.5; corner session-off 420
ui click $C; sleep 1.5; ui click 200 500; sleep 1.5; corner session-elsewhere 420
ui right $C; sleep 1; kill $P; wait 2>/dev/null
exit 0
