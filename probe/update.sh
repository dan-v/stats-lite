#!/bin/bash
# From the released 0.2.0 to a newer build: does macOS still know "Open at login" and the
# permission to notify? And what happens to a copy that is opened from the Downloads folder.
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
APP="/Applications/Stats Lite.app"
curl -fsSL -o $OUT/r.zip https://github.com/dan-v/stats-lite/releases/download/v0.2.0/StatsLite.zip && ditto -x -k $OUT/r.zip $OUT/released && ls $OUT/released
OLD="$OUT/released/Stats Lite.app"
mkdir -p $OUT/new && ditto build/StatsLite.app "$OUT/new/Stats Lite.app" && NEW="$OUT/new/Stats Lite.app"
plutil -replace CFBundleShortVersionString -string 0.3.0 "$NEW/Contents/Info.plist" && codesign --force --sign - --options runtime "$NEW" 2>/dev/null
for a in "$OLD" "$NEW"; do codesign -dvvv "$a" 2>&1 | grep "^CDHash="; plutil -extract CFBundleShortVersionString raw "$a/Contents/Info.plist"; codesign -d -r- "$a" 2>&1 | grep designated; done
known() { within 20 sudo sfltool dumpbtm 2>/dev/null >$OUT/btm.txt; grep -i -B6 -A12 "statslite\|stats lite" $OUT/btm.txt | grep -v "^--" | sort -u | grep -i "name\|disposition\|identifier\|url\|type\|flags\|generation\|requirement" | sed "s,$HOME,~,g" | cut -c1-200; }
state() { ui tree $PID 9 | grep -i "login\|notif\|runs out\|system settings" | cut -c1-200; }
settings() { open "$APP"; sleep 6; open "$APP"; sleep 3; PID=$(pgrep -x StatsLite); }
allow() { NC=$(pgrep -x NotificationCenter); ui do $NC "Name:Allow" || ui do $NC "Allow"; }
gone() { pkill -x StatsLite; sleep 2; }

part "0.2.0: login and notifications on"
ditto "$OLD" "$APP"; settings
ui do $PID "Open at login"; sleep 3; ui do $PID "Memory runs out"; sleep 4; shot asks 0 0 $W 768; allow; sleep 3
shot old-settings 0 0 $W 768; state; known
defaults read dev.statslite.app | sed "s,$HOME,~,g"
part "a newer build in its place"
gone; rm -rf "$APP"; ditto "$NEW" "$APP"; settings
plutil -extract CFBundleShortVersionString raw "$APP/Contents/Info.plist"; shot new-settings 0 0 $W 768; state; known
defaults read dev.statslite.app | sed "s,$HOME,~,g"
echo "a real warning:"; within 40 sudo memory_pressure -S -l critical -s 25 >/dev/null 2>&1 & 
for i in 1 2 3 4 5 6 7 8 9 10; do sleep 3; ui windows 0 1 | grep -i "notification" && { echo "after $((i * 3)) s"; break; }; done; shot new-alert 0 0 $W 400; wait
gone
part "the login switch off and on again in the newer one"
settings; ui do $PID "Open at login"; sleep 2; state; ui do $PID "Open at login"; sleep 2; state; known; gone

part "opened from Downloads"
rm -rf "$APP"; D=~/Downloads/probe; mkdir -p $D; ditto "$OLD" "$D/Stats Lite.app"
xattr -wr com.apple.quarantine "00c1;$(printf %x $(date +%s));Safari;$(uuidgen)" "$D/Stats Lite.app"
( within 25 open "$D/Stats Lite.app"; echo "open says $?" ) & sleep 10; shot downloads 0 0 $W 768
PID=$(pgrep -x StatsLite); echo "runs as ${PID:-nothing}"; ps -o comm= -p ${PID:-1} | sed "s,$HOME,~,"
if [ -n "$PID" ]; then
    within 20 open "$D/Stats Lite.app"; sleep 3; PID=$(pgrep -x StatsLite); ui do $PID "Open at login"; sleep 3; shot downloads-settings 0 0 $W 768; state; known
    gone; echo "opened again:"; within 20 open "$D/Stats Lite.app"; sleep 5; P=$(pgrep -x StatsLite); ps -o comm= -p ${P:-1} | sed "s,$HOME,~,"; within 20 open "$D/Stats Lite.app"; sleep 3; PID=$P; state; gone
fi
rm -rf $D
part "what the log says about our updates"
within 50 log show --last 10m --style compact --predicate 'process == "WindowServer" AND eventMessage CONTAINS "Invalid window"' 2>/dev/null | wc -l
exit 0
