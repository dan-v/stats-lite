# Shared by the probes. Pictures go into the log as text, because that is all that can be fetched.
set -u
OUT=$(mktemp -d)
within() { perl -e 'alarm shift; exec @ARGV or exit 1' "$@"; }  # seconds command...
osa() { within 15 osascript -e "$1" 2>&1; }
part() { echo; echo "######## $*"; }
build_tools() {
    clang -O1 -fobjc-arc -w probe/ui.m -framework AppKit -framework ApplicationServices -o $OUT/ui
    clang -O1 -fobjc-arc -w probe/item.m -framework AppKit -framework QuartzCore -o $OUT/item
    clang -O1 -w probe/tips.c -framework ApplicationServices -o $OUT/tips
    clang -O1 -w probe/fs.c -o $OUT/fs
    clang -O2 -w bench/meter.c -o $OUT/meter
    clang -O1 -fobjc-arc -w probe/proto.m -framework AppKit -framework QuartzCore -o $OUT/proto
    ui() { "$OUT/ui" "$@"; }
}
picture() { # name file
    echo "==PICTURE $1"; base64 -b 1000 -i "$2"; echo "==END"
}
shot() { # name x y w h (points): that part of the screen
    within 15 screencapture -x -R"$2,$3,$4,$5" $OUT/$1.png 2>&1 && sips -s format jpeg -s formatOptions 82 $OUT/$1.png --out $OUT/$1.jpg >/dev/null && picture $1 $OUT/$1.jpg
}

corner() { shot $1 $((W - 700 > 0 ? W - 700 : 0)) 0 700 ${2:-40}; }  # name [height]: the right end of the menu bar
glide() { for d in 60 40 24 12 6 3 1 0; do ui move $(($1 - d)) $(($2 + d / 2)); done; }  # x y: as a hand would
shopt -s nullglob  # there are no patches to apply
