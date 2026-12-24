#!/bin/bash
# Small programs never had it, our app after half of its starts: is it because ours is an app that
# is opened, and not a program that is run? The same small programs as apps, and our app run as a
# program.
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
sleep 40; echo "nothing: $(server 5)"
try() { # name program command...
    n=$1 p=$2; shift 2; echo -n "$n:"
    for i in 1 2 3 4 5 6; do "$@" >/dev/null 2>&1 & sleep 4; echo -n " $(server 3)/$(count)"; pkill -x $p; wait 2>/dev/null; sleep 1; done; echo
}
if [ "${PART:-a}" = a ]; then
    try "our app, opened" StatsLite open "/Applications/Stats Lite.app"
    try "our app, run as a program" StatsLite "/Applications/Stats Lite.app/Contents/MacOS/StatsLite"
    try "a small app with a layer that changes" Kinds open /Applications/Kinds.app --args 4 60
else
    try "a small app with a text that stays" Kinds open /Applications/Kinds.app --args 0 60
    try "a small app with a layer that changes" Kinds open /Applications/Kinds.app --args 4 60
    try "our app, opened" StatsLite open "/Applications/Stats Lite.app"
fi
exit 0
