#!/bin/bash
# Notifications while macOS asks for permission. GitHub's machines have Notification Center switched off.
. probe/lib.sh
build_tools
sw_vers -productVersion
W=$(ui rights | awk '/^screen/ {split($2, a, "x"); print a[1]; exit}')
part "Notification Center"
launchctl print-disabled gui/$(id -u) | grep -i "notif\|usernote"
ls /System/Library/LaunchAgents | grep -i "notificationcenter\|usernote"
for p in /System/Library/LaunchAgents/com.apple.notificationcenterui.plist /System/Library/LaunchAgents/com.apple.usernoted.plist; do
  [ -f $p ] || continue; l=$(plutil -extract Label raw $p); echo $l
  launchctl enable gui/$(id -u)/$l; launchctl bootstrap gui/$(id -u) $p; launchctl kickstart gui/$(id -u)/$l
done
sleep 4; pgrep -lx NotificationCenter; pgrep -lx usernoted
A=$OUT/Ask.app; mkdir -p $A/Contents/MacOS
clang -O1 -fobjc-arc -w probe/ask.m -framework AppKit -framework UserNotifications -o $A/Contents/MacOS/Ask
run() { # answer
  part "$1"; ID=dev.probe.ask$RANDOM; L=$OUT/$1.log; : >$L
  cat > $A/Contents/Info.plist <<P
<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd"><plist version="1.0"><dict><key>CFBundleIdentifier</key><string>$ID</string><key>CFBundleExecutable</key><string>Ask</string><key>CFBundleName</key><string>Ask</string><key>CFBundlePackageType</key><string>APPL</string><key>LSUIElement</key><true/></dict></plist>
P
  codesign --force --sign - $A 2>/dev/null; rm -rf /Applications/Ask$1.app; ditto $A /Applications/Ask$1.app
  open -n /Applications/Ask$1.app --args $L $2; sleep 8; shot $1-asks 0 0 $W 400
  NC=$(pgrep -x NotificationCenter); ui do $NC "Name:Allow" >/dev/null; for i in 1 2 3; do sleep 1; shot $1-allowed$i 500 0 $((W - 500)) 260; done
  sleep 17; shot $1-later 500 0 $((W - 500)) 260; ui click $((W - 60)) 14; sleep 3; shot $1-list 500 0 $((W - 500)) 700; ui tree $NC 12 | grep -i "sent " | cut -c1-200; ui click 300 500
  sleep 14; cat $L
}
run one x
exit 0
