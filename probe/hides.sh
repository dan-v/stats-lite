#!/bin/bash
# On macOS 27 the menu bar did not hide itself in 14 seconds while our tiles changed every second.
# Another app reports that a moving item keeps the menu bar there. Is it us, and at which pace?
. probe/lib.sh
build_tools
for t in seen gone; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -o $OUT/$t || exit 1; done
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app $OUT/plain.app
for p in probe/[0-9]-*.patch; do git apply $p || exit 1; done; make 2>&1 | grep -i "warning\|error"; ditto build/StatsLite.app $OUT/fixed.app
hide() { osa "tell application \"System Events\" to set autohide menu bar of dock preferences to $1" >/dev/null; }
bar() { within 15 screencapture -x $OUT/a.png; L=$($OUT/seen $OUT/a.png 520 1 light); [ "$L" -gt 90 ] && echo -n " there" || echo -n " away"; }
try() { # name command...
    n=$1; shift; "$@" & sleep 7; ui click 300 500; sleep 1; bar; echo -n " |"; hide true
    for s in 4 4 8 10; do sleep $s; bar; done
    ui move $((W / 2)) 0; sleep 0.3; ui move $((W / 2 + 6)) 0; sleep 2; echo -n " | mouse at the top:"; bar; ui move 300 500; echo -n ", gone again:"; for s in 3 4 6; do sleep $s; bar; done; echo "   $n"
    hide false; pkill -x StatsLite; pkill -x gone; sleep 3
}
app() { defaults write dev.statslite.app refresh -int $2; open $OUT/$1.app; }
echo "before | after 4 8 16 26 s"
for round in 1; do
    try "nothing of ours" true
    try "a small program, twice a second" $OUT/gone 60
    for a in "plain 1" "plain 2" "plain 5" "fixed 1" "fixed 2"; do set -- $a; try "$1, every $2 s" app $1 $2; done
done
exit 0
