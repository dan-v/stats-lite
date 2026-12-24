#!/bin/bash
# Two threads build side by side: does each group of patches build and pass on its own?
for p in $GROUP; do git apply probe/$p-*.patch && echo "patch $p" || exit 1; done
sw_vers -productVersion
make 2>&1 | grep -i "warning\|error"
make -k -j4 test 2>&1 | tee $TMPDIR/all | grep -c "ok, "; grep -i "fail\|error" $TMPDIR/all | head
tests/smoke.sh build/StatsLite.app 10 2>&1 | grep "Running\|leaks"
exit 0
