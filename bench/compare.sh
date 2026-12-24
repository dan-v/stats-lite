#!/bin/sh
# Compares two builds of the app. They take turns, because next to a notch there may be no
# room for two items, and an app whose item is hidden does next to nothing. The copies get
# bundle IDs of their own, so an installed Stats Lite keeps running and keeps its settings;
# only the processes started here are ended.
#
#   bench/compare.sh <A.app> <B.app> [seconds=40] [rounds=2] [tiles=both|number]
#
# Leave the screen on and unlocked: nothing is drawn otherwise.
set -eu
A=$1 B=$2 SECONDS_EACH=${3:-40} ROUNDS=${4:-2} STYLE=${5:-both}
OLD=text; [ "$STYLE" = both ] && OLD=both
cd "$(dirname "$0")/.."
TMP=$(mktemp -d)
PIDS=
finish() {
    [ -z "$PIDS" ] || kill $PIDS 2>/dev/null || true
    sleep 0.3
    for x in a b; do
        defaults delete dev.statslite.bench-$x >/dev/null 2>&1 || true
        rm -rf "$HOME/Library/Application Support/dev.statslite.bench-$x"
    done
    rm -rf "$TMP"
}
trap finish EXIT
clang -O2 bench/meter.c -o "$TMP/meter"
copy() {
    cp -R "$1" "$TMP/$2.app"
    plutil -replace CFBundleIdentifier -string dev.statslite.bench-$2 "$TMP/$2.app/Contents/Info.plist"
    codesign -f -s - "$TMP/$2.app" 2>/dev/null
}
start() {  # settings for this version, and the ones version 0.1 understands
    thrifty=$(plutil -extract LSEnvironment.MallocSpaceEfficient raw "$TMP/$1.app/Contents/Info.plist" 2>/dev/null) || thrifty=
    env ${thrifty:+MallocSpaceEfficient=$thrifty} "$TMP/$1.app/Contents/MacOS/StatsLite" -tiles "cpu:$STYLE,gpu:$STYLE,memory:$STYLE" -refresh 2 -alerts 0 \
        -modules cpu,gpu,mem -style.cpu $OLD -style.gpu $OLD -style.mem $OLD -interval 2 -historyPath "$TMP/$1.history" 2>/dev/null &
    PIDS="$PIDS $!"
}
copy "$A" a
copy "$B" b
printf '%-8s %12s %10s %12s %10s %10s\n' '' 'k instr/s' '(mean)' 'wake-ups/s' 'mW' 'memory'
for round in $(seq "$ROUNDS"); do
    order="a b"; [ $((round % 2)) = 1 ] || order="b a"  # whoever goes second inherits a warmer machine
    for x in $order; do
        PIDS=
        start $x
        sleep 20  # until every digit has been drawn once
        "$TMP/meter" "$SECONDS_EACH" $PIDS > "$TMP/out"
        awk -v r="$round" -v x=$x '{ printf "%s %-6s %12d %10d %12.2f %10.3f %7.1f MB%s\n", r, toupper(x), $1, $2, $3, $4, $5, ($1 < 20 ? "   hidden?" : "") }' "$TMP/out"
        { kill $PIDS; wait $PIDS || true; } 2>/dev/null
        PIDS=
    done
done
