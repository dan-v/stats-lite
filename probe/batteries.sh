#!/bin/bash
# The test of the battery patch, many times over: it once lost a race against its own stand-in.
sw_vers -productVersion
make build/tests/test_batteries.ok 2>&1 | tail -2
n=0; for i in $(seq 1 500); do build/tests/test_batteries >/dev/null 2>&1 || n=$((n + 1)); done
echo "500 more runs, $n failed"
make -k -j4 test 2>&1 | grep -c "ok, "; make -k -j4 test 2>&1 | grep -i "fail" | head
exit 0
