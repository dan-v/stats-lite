#!/bin/sh
# Throwaway programs that run the new core without the app. They are to become the unit
# tests, bench/bench.c and tools/snapshot.c, and then this folder goes.
#
#   tools/scratch/build.sh [name...]     builds into build/scratch; run the programs there
#
#   g1    cost of single drawing operations
#   st1   the menu bar tiles as PNGs, and the cost of an update
#   p1    the six panel pages as PNGs, dark and light, and the cost of a redraw
#   s1    every source read once on this Mac, with its cost
#   a1    apps by CPU, memory and so on, sweep costs        a2   steady cost of the ranking
#   n1    the network and GPU clients
#   e1    the whole engine in real time, state by state (takes about 100 s)
#   row, stack   join PNGs side by side or on top of each other: row out.png a.png b.png
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/scratch
for p in ${@:-g1 st1 p1 s1 a1 a2 n1 e1 row stack}; do
    case $p in
    row|stack) clang -O2 -w -fobjc-arc tools/scratch/$p.m -framework AppKit -o build/scratch/$p ;;
    *) clang ${OPT:--O3 -flto} -w -mmacosx-version-min=13.0 -Isrc/core -Itools -Itools/scratch tools/scratch/$p.c src/core/*.c tools/demo.c \
        -framework CoreText -framework CoreGraphics -framework CoreFoundation -framework CoreServices -framework IOSurface \
        -framework ImageIO -framework IOKit -framework SystemConfiguration -o build/scratch/$p ;;
    esac
    echo "built $p"
done
