#!/bin/bash
# How many sets of tiles does the app hold when a display comes and goes? And who stays when copies
# are started from a shell, where AppKit knows no date?
. probe/lib.sh
build_tools
clang -O1 -fobjc-arc -w probe/second.m -framework AppKit -o $OUT/second || exit 1
sw_vers -productVersion
cat > $OUT/e.plist <<P
<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd"><plist version="1.0"><dict><key>com.apple.security.get-task-allow</key><true/></dict></plist>
P
A="/Applications/Stats Lite.app"; B=$OUT/"Stats Lite.app"
for a in "$A" "$B"; do rm -rf "$a"; ditto build/StatsLite.app "$a"; codesign --force --sign - --entitlements $OUT/e.plist "$a" 2>/dev/null; done
sets() { heap $PID 2>/dev/null | awk '$NF ~ /StatsLite/ && / Tiles /' ; echo "  windows: $(ui windows $PID | wc -l)"; }
part "a display comes and goes"
open "$A"; sleep 8; PID=$(pgrep -x StatsLite); echo "one display:"; sets
for i in 1 2 3; do
  $OUT/second 1440 900 2 5000 0 >/dev/null 2>&1 & S=$!; sleep 8; echo "$i, plugged in:"; sets
  kill $S; wait $S 2>/dev/null; sleep 6; echo "$i, unplugged:"; sets
done
echo "$($OUT/meter 8 $PID)"; leaks $PID 2>/dev/null | grep "leaks for"; pkill -x StatsLite; sleep 2
part "copies started from a shell"
bin() { "$1/Contents/MacOS/StatsLite" >/dev/null 2>&1 & }
who() { sleep 5; for p in $(pgrep -x StatsLite); do ps -o comm= -p $p | sed "s,^/Applications.*,  the first one,; s,^/var.*,  the second one,"; done; pkill -x StatsLite; sleep 2; }
echo "first from a shell, second opened:"; bin "$A"; sleep 3; open "$B"; who
echo "first opened, second from a shell:"; open "$A"; sleep 3; bin "$B"; who
echo "both from a shell:"; bin "$A"; sleep 3; bin "$B"; who
for i in 1 2 3 4 5 6; do echo "together, $i:"; bin "$A"; bin "$B"; who; done
part "make"
make --version | head -1; make >/dev/null 2>&1; make -j4 tests >/dev/null 2>&1
echo "nothing changed: $(make -n | grep -c '^clang') $(make -n tests | grep -c clang)"
for f in src/app/StatusItem.h src/app/Look.h src/core/engine.h tools/readings.c tools/demo.h tests/test.h; do echo "  $f: app $(make -n -W $f | grep -c '^clang'), tests $(make -n -W $f tests | grep -c 'clang')"; done
exit 0
