#!/bin/bash
# Once in six measurements the window server took 18% of a core while our item was there. Is that
# our doing? Many starts, a short look at each, and when it is high: what is on the screen, does it
# stop when our app is held, and does it stop when it is gone?
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
sleep 150
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $3, $6}'; }  # seconds: wake-ups a second, % of a core
high() { echo "$1" | awk -v l=${2:-3} '{exit !($2 > l)}'; }
look() { # what is going on now
    ui windows 0 1 | cut -c1-140; shot high-$1 0 0 $W 768
    sudo sample WindowServer 2 5 -file $OUT/s.txt >/dev/null 2>&1; grep -v "^ *$" $OUT/s.txt | grep -i "animation\|CA::\|update\|composite\|flush" | sed 's/  (in.*//' | sort | uniq -c | sort -rn | head -14 | cut -c1-140
}
examine() {
    look $1; P=$(pgrep -x StatsLite)
    [ -n "$P" ] && { kill -STOP $P; sleep 1; echo "  held: $(server 4)"; kill -CONT $P; sleep 1; echo "  goes on: $(server 4)"; }
}
part "starts: wake-ups a second and % of a core of the window server, without us, then with us"
for i in $(seq 1 16); do
    a=$(server 4); open "/Applications/Stats Lite.app"; sleep 5; b=$(server 8); echo "$i: without $a, with $b"
    high "$a" && { echo "  high without us"; look without-$i; }
    high "$b" && examine $i
    pkill -x StatsLite; sleep 1.5; high "$b" && echo "  gone: $(server 4)"
done
part "what is shown"
four="cpu:both,gpu:both,memory:both,disk:both"
for t in "$four 2" "cpu:number,memory:number 2" "$four 1" "$four 5" "$four 2"; do
    set -- $t; defaults write dev.statslite.app tiles "$1"; defaults write dev.statslite.app refresh -int $2
    open "/Applications/Stats Lite.app"; sleep 8; echo "$1, every $2 s: window server $(server 24), us: $($OUT/meter 5 $(pgrep -x StatsLite) | awk '{print $3, $6}')"; pkill -x StatsLite; sleep 2
done
echo "nothing: $(server 24)"
exit 0
