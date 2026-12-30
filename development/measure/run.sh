#!/usr/bin/env bash
# Measures scrolling, pinch zoom and drawing in an unmodified Xournal++ on a virtual screen, with a temporary profile.
# usage: run.sh XOURNALPP-BINARY FILE [SCALE]
# The virtual screen is drawn in software: numbers compare builds, they are not what a graphics chip shows.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
app=$(realpath -- "$1")
P=$(mktemp -d)
trap 'rm -rf "$P"' EXIT
# shellcheck disable=SC2046
gcc -O2 -shared -fPIC $(pkg-config --cflags gtk+-3.0) "$here/probe.c" -o "$P/probe.so" $(pkg-config --libs gtk+-3.0) -lm
mkdir "$P"/{c,ca,d,s}
cp -- "$2" "$P/"
export XDG_CONFIG_HOME=$P/c XDG_CACHE_HOME=$P/ca XDG_DATA_HOME=$P/d XDG_STATE_HOME=$P/s
export GDK_BACKEND=x11 GDK_SCALE=${3:-1} NO_AT_BRIDGE=1
timeout 200 xvfb-run -a -s "-screen 0 3200x2000x24" dbus-run-session \
    env XPP_PROBE=1 LD_PRELOAD="$P/probe.so" "$app" "$P/$(basename -- "$2")" > "$P/log" 2>&1 || tail -5 "$P/log"
grep '^RESULT' "$P/log"
