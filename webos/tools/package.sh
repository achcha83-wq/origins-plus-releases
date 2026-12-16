#!/bin/bash
# Builds the installable IPK of the native app into dist/ (tools/build.sh webos first when the binary is missing).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# Use the IPTV manifest by default. Local test builds can override the ID and title.
APPID="${APPID:-tv.stremioorigin.iptv}"
BIN="$ROOT/build/webos/stremioorigin"
APPID="$APPID" "$ROOT/tools/build.sh" webos
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/app/assets"
python3 - "$ROOT/pkg/appinfo.json" "$STAGE/app/appinfo.json" "$APPID" "${TITLE:-}" <<'PYTHON'
import json, sys
src, dst, app_id, title = sys.argv[1:]
with open(src) as f:
    info = json.load(f)
info["id"] = app_id
if title:
    info["title"] = title
with open(dst, "w") as f:
    json.dump(info, f, indent=2)
PYTHON
cp "$BIN" "$STAGE/app/stremioorigin"; chmod 755 "$STAGE/app/stremioorigin"
if [ -f "$ROOT/build/webos/libsbengine.so" ]; then cp "$ROOT/build/webos/libsbengine.so" "$STAGE/app/"; else echo "note: no build/webos/libsbengine.so (tools/build-engine.sh webos): torrents will be unavailable"; fi
if [ -f "$ROOT/build/webos/libsbdts.so" ] && ! grep -q sbd_prev_get "$ROOT/build/webos/libsbdts.so" && [ "${SBD_PREVIEW:-1}" != 0 ]; then
  echo "the converter library has no video decoders, so this package would have no seek previews: rebuild it (tools/build-ffmpeg.sh webos), or set SBD_PREVIEW=0 to package it without previews on purpose"; exit 1; fi
if [ -f "$ROOT/build/webos/libsbdts.so" ]; then cp "$ROOT/build/webos/libsbdts.so" "$STAGE/app/"; else echo "note: no build/webos/libsbdts.so (tools/build-ffmpeg.sh webos): DTS-only files will play without sound"; fi
cp "$ROOT"/assets/{icon.png,logo.png,splashicon.png,splashbg.jpg,cacert.pem,whatsnew.json,awards.json} "$ROOT"/assets/icons*.json "$STAGE/app/assets/"
cp "$ROOT"/pkg/icon.png "$ROOT"/pkg/largeIcon.png "$ROOT"/pkg/bgImage.png "$ROOT"/pkg/imageForRecents.png "$STAGE/app/" # (bgImage / imageForRecents: the launcher's enlarged and recent tiles; made by tools/launcher_art.py)
cp -R "$ROOT/assets/fonts" "$ROOT/assets/i18n" "$ROOT/assets/sounds" "$ROOT/assets/guide" "$ROOT/assets/flags" "$STAGE/app/assets/"
[ -d "$ROOT/third_party/licenses" ] && cp -R "$ROOT/third_party/licenses" "$STAGE/app/licenses" || true
# nothing personal may travel in the package (build paths are not kept: the binary is stripped)
if grep -rl -e "$HOME" -e "$(basename "$HOME")@" "$STAGE" >/dev/null 2>&1; then echo "personal path still in the package:"; grep -rl -e "$HOME" "$STAGE"; exit 1; fi
mkdir -p "$ROOT/dist"
ares-package -n -o "$ROOT/dist" "$STAGE/app"
IPK="$ROOT/dist/${APPID}_$(sed -n 's/.*"version": *"\([^"]*\)".*/\1/p' "$STAGE/app/appinfo.json")_arm.ipk"
python3 "$ROOT/tools/scrub_ipk.py" "$IPK" # the archives would record the build machine's user and group
ls -l "$IPK"
