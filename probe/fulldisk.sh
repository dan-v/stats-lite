#!/bin/bash
# Does the week survive a full disk, and does the app? On a small volume of its own: a file that is
# there before the volume is full, one whose blocks are shared with a copy (as with the snapshots of
# Time Machine), and one that is new on a full volume.
. probe/lib.sh
clang -O2 -w -Isrc/core probe/fulldisk.c src/core/history.c src/core/format.c -o $OUT/fulldisk || exit 1
sw_vers -productVersion
V=$OUT/volume; mkdir -p $V
hdiutil create -size 40m -fs APFS -volname Full $OUT/full.dmg >/dev/null || exit 1
attach() { hdiutil attach $OUT/full.dmg -mountpoint $V -nobrowse >/dev/null; }
detach() { sync; hdiutil detach $V >/dev/null || hdiutil detach -force $V >/dev/null; }
fill="for b in 1m 64k 4k; do dd if=/dev/zero of=$V/fill.\$b bs=\$b 2>/dev/null; done; df -k $V | tail -1 | awk '{print \"  full: \" \$4 \" KB left\"}'"
empty="rm -f $V/fill.*; sync; sleep 1; df -k $V | tail -1 | awk '{print \"  emptied: \" \$4 \" KB left\"}'"
try() { # name, prepare, first, fill, empty
    echo; echo "-- $1"; attach; eval "$2"; $OUT/fulldisk $V/history "$3" "$4" "${5:-true}"; echo "  exit $?"; ls -ls $V/history; detach
    attach; $OUT/fulldisk $V/history; rm -rf $V/history* $V/fill.*; detach
}
try "the volume fills up while the app runs" true "$fill" "$empty"
try "the same, and the app is closed before there is space" true "$fill" "true"
try "a file that shares its blocks with a copy" "VALUE=0.1 $OUT/fulldisk $V/history true true >/dev/null; cp -c $V/history $V/history.copy" "$fill" "$empty"
try "a new file on a full volume" true - "$fill" "$empty"
old="VALUE=0.1 $OUT/fulldisk $V/history true true >/dev/null; sync"
try "an old file, and the app is closed before there is space" "$old" "$fill" "true"
try "the same, and it shares its blocks with a copy" "$old; cp -c $V/history $V/history.copy" "$fill" "true"
echo; log show --last 3m --predicate 'process == "kernel" AND (eventMessage CONTAINS "ENOSPC" OR eventMessage CONTAINS "fulldisk")' 2>/dev/null | tail -5 | cut -c1-200
exit 0
