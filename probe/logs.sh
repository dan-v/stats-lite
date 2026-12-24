#!/bin/bash
# What do macOS 27's own logs say when the item does not show up and the window server stays busy,
# compared with a start where all is well? A line that only the bad ones have can be searched for on
# a real Mac.
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/seen.m -framework AppKit -o $OUT/seen || exit 1
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $6}'; }
high() { awk -v v="$1" 'BEGIN {exit !(v > 10)}'; }
low() { awk -v v="$1" 'BEGIN {exit !(v < 1.5)}'; }
sleep 40; echo "nothing: $(server 5)"
b=0; g=0
for i in $(seq 1 14); do
    T=$(date "+%Y-%m-%d %H:%M:%S"); open "/Applications/Stats Lite.app"; sleep 4; s=$(server 3); U=$(date "+%Y-%m-%d %H:%M:%S")
    k=; high $s && [ $b -lt 3 ] && { b=$((b + 1)); k=bad$b; }; low $s && [ $g -lt 3 ] && { g=$((g + 1)); k=good$g; }
    echo "$i: $s $k"
    [ -n "$k" ] && sudo log show --start "$T" --end "$U" --info --style compact --predicate 'process == "WindowServer" OR process == "MenuBarAgent" OR process == "ControlCenter" OR process == "StatsLite"' 2>/dev/null >$OUT/$k.log
    pkill -x StatsLite; sleep 1.5
    [ $b -ge 3 ] && [ $g -ge 3 ] && break
done
python3 - $OUT <<'P'
import collections, glob, re, sys
def read(kind):
    runs = []
    for f in sorted(glob.glob(f"{sys.argv[1]}/{kind}*.log")):
        c = collections.Counter()
        for l in open(f, errors="replace"):
            m = re.match(r"^\S+ \S+ +(\S+) +(\S+?)\[[^\]]*\] (.*)", l)
            if not m: continue
            t = re.sub(r"0x[0-9a-f]+|[0-9A-F]{8}-[0-9A-F-]+|\d+(\.\d+)?", "#", m[3])[:170]
            c[(m[2], m[1], t)] += 1
        runs.append(c)
    return runs
bad, good = read("bad"), read("good")
print(len(bad), "bad,", len(good), "good; lines:", [sum(c.values()) for c in bad], [sum(c.values()) for c in good])
keys = set().union(*bad, *good) if bad or good else set()
rows = []
for k in keys:
    b, g = [c[k] for c in bad], [c[k] for c in good]
    if not b or not g: continue
    rows.append((sum(b) / len(b) - sum(g) / len(g), b, g, k))
rows.sort(key=lambda r: -abs(r[0]))
print("the biggest differences: times in the bad starts, in the good ones, who, kind, what")
for d, b, g, k in rows[:70]: print(b, g, *k)
print("only ever in all bad ones:")
for d, b, g, k in rows:
    if min(b) > 0 and max(g) == 0: print(b, *k)
print("only ever in all good ones:")
for d, b, g, k in rows:
    if min(g) > 0 and max(b) == 0: print(g, *k)
P
exit 0
