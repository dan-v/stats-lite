#!/bin/sh
# Starts the built app for a while and asks macOS what it leaked.
#
#   tests/smoke.sh build/StatsLite.app [seconds]
#
# Runs a copy under a bundle ID of its own, so an installed one and its settings are left
# alone, and with the entitlement `leaks` needs to look inside.
set -eu
app=$1 seconds=${2:-20} pid=
work=$(mktemp -d)
trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null || :; rm -rf "$work" "$HOME/Library/Application Support/dev.statslite.smoke"' EXIT

ditto "$app" "$work/Smoke.app"
plutil -replace CFBundleIdentifier -string dev.statslite.smoke "$work/Smoke.app/Contents/Info.plist"
plutil -create xml1 "$work/debug.plist"
/usr/libexec/PlistBuddy -c 'Add :com.apple.security.get-task-allow bool true' "$work/debug.plist"
codesign --force --sign - --options runtime --entitlements "$work/debug.plist" "$work/Smoke.app"

echo "macOS $(sw_vers -productVersion), $seconds s"
MallocStackLogging=1 "$work/Smoke.app/Contents/MacOS/StatsLite" >"$work/log" 2>&1 &
pid=$!
sleep "$seconds"
if ! kill -0 "$pid" 2>/dev/null; then
    code=0; wait "$pid" || code=$?
    pid=
    cat "$work/log"
    echo "The app ended by itself, with $code"
    exit 1
fi
ps -o rss=,time= -p "$pid" | awk '{print "Running, " int($1 / 1024) " MB resident, " $2 " of CPU time"}'
# macOS 26 drops connections of its own when its shortcuts service is not running, as in CI.
if ! leaks --exclude='-[LNProcessInstanceRegistryClient makeXPCConnection]' "$pid" >"$work/leaks" 2>&1; then
    cat "$work/leaks"
    exit 1
fi
grep 'leaks for' "$work/leaks"
