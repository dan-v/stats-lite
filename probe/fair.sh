#!/bin/bash
# Every kind of item under the same conditions: away for 6 seconds, then running for 14, and never a
# picture of the screen. Taking one puts a dot into the menu bar for some seconds, and while that
# comes and goes a new item is shown at once. That is why the starts in kinds.sh and variants.sh,
# each a few seconds after a picture, never had the trouble, not even with our own app.
. probe/lib.sh
build_tools
for t in seen kinds; do clang -O1 -fobjc-arc -w probe/$t.m -framework AppKit -framework QuartzCore -framework IOSurface -o $OUT/$t || exit 1; done
sw_vers -productVersion
osa 'tell application "Finder" to activate' >/dev/null
ditto build/StatsLite.app "/Applications/Stats Lite.app"
app() { # name id: the small program as an app
    mkdir -p "/Applications/$1.app/Contents/MacOS"; cp $OUT/kinds "/Applications/$1.app/Contents/MacOS/$1"
    cat >"/Applications/$1.app/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>CFBundleExecutable</key><string>$1</string><key>CFBundleIdentifier</key><string>$2</string>
<key>CFBundleName</key><string>$1</string><key>CFBundlePackageType</key><string>APPL</string><key>CFBundleShortVersionString</key><string>1.0</string><key>CFBundleVersion</key><string>1</string>
<key>LSMinimumSystemVersion</key><string>13.0</string><key>LSUIElement</key><true/></dict></plist>
P
    codesign -f -s - "/Applications/$1.app" 2>/dev/null
}
app Kinds com.example.kinds
WS=$(pgrep -x WindowServer)
server() { sudo $OUT/meter $1 $WS 2>/dev/null | awk '{print $6}'; }
count() { rm -f $OUT/a.png; within 15 screencapture -x $OUT/a.png; N=$($OUT/seen $OUT/a.png 520 1); echo -n "$N"; }
sleep 60; echo "nothing: $(server 5)"
echo "% of a core of the window server from second 4 to 8 after the start, from 8 to 12"
try() { # name program command...
    n=$1 p=$2; shift 2
    sleep 6; "$@" >/dev/null 2>&1 & sleep 4; s=$(server 4); t=$(server 4); echo "$n: $s $t"; sleep 1; pkill -x $p; wait 2>/dev/null
}
for round in 1 2 3 4 5 6; do
    try "our app, opened" StatsLite open "/Applications/Stats Lite.app"
    try "a small app with a text that stays, opened" Kinds open /Applications/Kinds.app --args 0 60
    try "a small app with a layer that changes, opened" Kinds open /Applications/Kinds.app --args 4 60
done
exit 0
