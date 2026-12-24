#!/bin/sh
# Compares our readings with those of Apple's own tools, in about a minute. No root.
#
#   tools/check.sh            the table; exits with 1 if a reading is wrong or missing
#   tools/check.sh --sensors  every temperature, power and fan sensor, for a report about a new chip
#
# Neither prints names of people, machines, apps or networks. The first keeps a quarter of the
# cores busy for 10 seconds and writes some 200 MB to a temporary file that it has already
# deleted, because on an idle Mac a reading that is always 0 would look right.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
CORE=
for m in sampler drives ioreg format apps processes gpuclients netclients; do CORE="$CORE src/core/$m.c"; done
# Without power.c, which check.c includes. A name of its own, to find itself among the processes.
clang -Isrc/core -Itools -arch arm64 -mmacosx-version-min=13.0 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
    tools/check.c tools/readings.c $CORE \
    -framework CoreFoundation -framework CoreServices -framework IOKit -framework SystemConfiguration -o build/stats-lite-check
exec build/stats-lite-check "$@"
