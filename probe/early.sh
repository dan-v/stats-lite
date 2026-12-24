#!/bin/bash
# Is it a change of the item right after it was made that leaves it missing on macOS 27?
. probe/lib.sh
build_tools
for t in seen early; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -framework IOSurface -o $OUT/$t || exit 1; done
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $6}'; }
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n "$N"; }
sleep 40; echo "nothing: $(server 5)"
try() { # name what arguments...
    n=$1 what=$2; shift 2; echo -n "$n:"
    for i in 1 2 3 4 5 6; do WHAT=$what $OUT/early "$@" & P=$!; sleep 4; echo -n " $(server 3)/$(count)"; kill $P; wait $P 2>/dev/null; sleep 1; done; echo
}
if [ "${PART:-a}" = a ]; then
    try "wide, never changed" 1 225 0
    try "wide, width set after it was made" 1 225 0 0 0 variable
    try "wide, 20 new frames in 2 s" 1 225 20 100 100
    try "wide, 20 new surfaces in 2 s" 2 225 20 100 100
    try "narrow, 20 new frames in 2 s" 1 60 20 100 100
else
    try "wide, the same width set 20 times in 2 s" 4 225 20 100 100
    try "wide, 20 tooltips in 2 s" 8 225 20 100 100
    try "wide, everything 20 times in 2 s, width set after" 15 225 20 100 100 variable
    try "wide, everything 30 times in 0.5 s, width set after" 15 225 30 17 10 variable
    try "wide, one new frame after 1 s" 1 225 1 100 1000
fi
exit 0
