#!/bin/sh
# Prints what CHANGELOG.md says about one version, for the notes of its release.
#
#   tools/changes.sh 0.2.0
set -eu
notes=$(awk -v version="$1" '/^## / {on = $2 == version; next} on' "$(dirname "$0")/../CHANGELOG.md")
if [ -z "$notes" ]; then
    echo "CHANGELOG.md says nothing about $1" >&2
    exit 1
fi
printf '%s\n' "$notes"
