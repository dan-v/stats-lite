#!/bin/bash
# The fixes that came from Codex's points, on top of the others.
F="-framework AppKit -framework QuartzCore -framework CoreText -framework IOKit -framework SystemConfiguration -framework ServiceManagement -framework CoreServices -framework IOSurface -framework UserNotifications"
settings() { clang -fobjc-arc -w -Isrc/core -Isrc/app probe/xsettings.m src/app/SettingsWindow.m src/core/*.c $F -o $TMPDIR/x && $TMPDIR/x; }
touched() { for f in src/app/StatusItem.h src/app/PanelWindow.h tools/readings.h; do echo "  $f: app $(make -n -W $f | grep -c '^clang'), tests $(make -n -W $f tests | grep -c 'clang')"; done; }
sw_vers -productVersion; make --version | head -1
echo "#### before"; settings; make >/dev/null 2>&1; make -j4 tests >/dev/null 2>&1; touched
for p in $(ls probe/[0-9]*-*.patch | sort -t/ -k2 -n); do git apply $p && echo "$(basename $p)" || exit 1; done
echo "#### after"; settings
make 2>&1 | grep -i "warning\|error"
make -k -j4 test 2>&1 | tee $TMPDIR/all | grep -c "ok, "; grep -i "fail\|error" $TMPDIR/all | head
touched
tests/smoke.sh build/StatsLite.app 10 2>&1 | grep "Running\|leaks"
[ "$(sw_vers -productVersion | cut -d. -f1)" = 26 ] && { git add -A src tests; make -k lint 2>&1 | tail -15; }
exit 0
