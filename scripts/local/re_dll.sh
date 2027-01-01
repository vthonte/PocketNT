#!/usr/bin/env bash
# Pull a Windows binary from the connected phone once (cached) and inspect it with rizin/pefile.
# Usage:
#   scripts/local/re_dll.sh <name> [rizin-cmd]
#   Example: scripts/local/re_dll.sh sihost.exe
#   Example: scripts/local/re_dll.sh CoreUIComponents.dll "iE~CoreUIServer"
#   Example: scripts/local/re_dll.sh CoreMessaging.dll "s 0x180049800; pd 20"
set -euo pipefail

APP_PKG="${POCKETNT_PKG:-com.pocketnt.app.cam}"
CACHE_DIR="${POCKETNT_RE_CACHE:-$HOME/.cache/pocketnt-re}"
mkdir -p "$CACHE_DIR"

if [[ $# -lt 1 ]]; then
  echo "Usage: $0 <dll-or-exe-name-or-relpath> [rizin-cmd]" >&2
  exit 1
fi

INPUT="$1"
CMD="${2:-}"
BASE="$(basename "$INPUT")"
DEST="$CACHE_DIR/$BASE"

if [[ ! -f "$DEST" ]]; then
  if [[ "$INPUT" == */* ]]; then
    REMOTE="files/rootfs/${INPUT#/}"
  else
    REMOTE="files/rootfs/Windows/System32/$INPUT"
  fi
  echo "[re_dll] pulling $REMOTE -> $DEST" >&2
  adb exec-out run-as "$APP_PKG" cat "$REMOTE" > "$DEST" || { rm -f "$DEST"; exit 1; }
  if [[ ! -s "$DEST" ]]; then
    rm -f "$DEST"
    echo "[re_dll] empty file: $REMOTE" >&2
    exit 1
  fi
fi

if [[ -n "$CMD" ]]; then
  exec rizin -q -e scr.color=0 -c "$CMD" "$DEST"
else
  ls -lh "$DEST"
  rizin -q -e scr.color=0 -c "iI; echo ---exports---; iE~CoreUI,ServiceMain,Start" "$DEST" | head -n 60
fi
