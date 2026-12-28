#!/bin/sh
# Start with sh ../../tools/native-env ../../tools/private-app sh tests/windows-facts.sh
set -eu
: "${ZX_NAMESPACE_ROOT:?requires private-app}"
x86_64-w64-mingw32-gcc -DZX_PORTABLE -std=gnu99 -Wall -Wextra -Werror -I../../src \
  -O2 -flto -fwhole-program tests/windows-facts.c -o "$HOME/facts.exe" -lshell32
unset TMPDIR
export WINEPREFIX="$HOME/prefix" WINEARCH=win64 WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml='
mkdir -m 700 "$WINEPREFIX"
socket=$(mktemp -d /tmp/wine-XXXXXX)
printf %s "${socket##*/}" > "$WINEPREFIX/wineserver"
chmod 400 "$WINEPREFIX/wineserver"
cleanup() {
  wineserver -k || true
  wineserver -w || true
  find "$socket" -depth -delete
}
trap cleanup EXIT
timeout 50 wineboot -i
ln -s "$HOME" "$WINEPREFIX/dosdevices/p:"
timeout 30 wine 'P:\facts.exe' --photos-comparison-phone 'two words' ''
