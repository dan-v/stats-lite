#!/bin/bash
# The CPU page on Macs with other processors, drawn by the app's own code.
. probe/lib.sh
clang -O2 -w -Isrc/core -Itools -mmacosx-version-min=13.0 probe/cores.c tools/demo.c src/core/*.c -framework AppKit -framework QuartzCore -framework CoreText -framework IOKit \
    -framework SystemConfiguration -framework CoreServices -framework IOSurface -framework ImageIO -o $OUT/cores || exit 1
$OUT/cores $OUT
for f in $OUT/*+*.png; do n=cores-$(basename $f .png | tr '+' '-'); sips -s format jpeg -s formatOptions 75 $f --out $OUT/$n.jpg >/dev/null && picture $n $OUT/$n.jpg; done
exit 0
