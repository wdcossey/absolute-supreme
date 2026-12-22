#!/bin/sh
# Starts Supreme Snowboarding under Wine with this project's DLLs (see deploy/WINE.md).
# Copy next to Supreme.exe. Arguments are passed to the game, e.g. ./supreme.sh --play village/easy
# Environment: WINEPREFIX (default ~/.wine-supreme), WINE (default wine), extra WINEDLLOVERRIDES are kept.
set -eu
cd "$(dirname "$0")"
export WINEPREFIX="${WINEPREFIX:-$HOME/.wine-supreme}"
# Wine prefers its own dinput; ours (the loader) must be used or Supreme.asi never runs.
export WINEDLLOVERRIDES="dinput=n,b${WINEDLLOVERRIDES:+;$WINEDLLOVERRIDES}"
exec "${WINE:-wine}" Supreme.exe "$@"
