#!/bin/bash
# Build a local, ad-hoc signed Apple Silicon app from the TV layout and Mac AVFoundation player.
# First build the streaming library with webos/tools/build-engine.sh mac.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
tv="$here/../webos"
engine="$tv/build/mac/libsbengine.dylib"
[[ -f "$engine" ]] || { echo "Run webos/tools/build-engine.sh mac first." >&2; exit 1; }
workspace="${MAC_BUILD_DIR:-$tv/build/desktop}"
mkdir -p "$workspace"
stage="$(mktemp -d "$workspace/pack.XXXXXX")"
trap 'rm -rf "$stage"' EXIT
sourceDir="$stage/source"
mkdir -p "$sourceDir/tools" "$sourceDir/build/mac" "$workspace/tp"
cp -R "$tv/src" "$sourceDir/"
cp "$tv/tools/build.sh" "$sourceDir/tools/"
ln -s "$tv/third_party" "$sourceDir/third_party"
ln -s "$workspace/tp" "$sourceDir/build/mac/tp"
(
  cd "$sourceDir"
  patch -p1 --batch < "$here/desktop.patch"
  MACSDL="${MACSDL:-/opt/homebrew/opt/sdl2}" SB_RELEASE=1 KEYS=/dev/null APPID=app.originsplus.mac \
    SB_EXTRA_CFLAGS="-ffile-prefix-map=$HOME=/src" bash tools/build.sh mac
)
app="$stage/Origins+.app"
contents="$app/Contents"
assets="$contents/Resources/assets"
mkdir -p "$contents/MacOS" "$contents/Frameworks" "$assets"
install -m755 "$sourceDir/build/mac/stremioorigin" "$contents/MacOS/Origins+"
install -m755 "$engine" "$contents/Frameworks/libsbengine.dylib"
install_name_tool -id @rpath/libsbengine.dylib "$contents/Frameworks/libsbengine.dylib"
strip -x "$contents/MacOS/Origins+"
cp "$tv"/assets/{icon.png,logo.png,splashicon.png,splashbg.jpg,cacert.pem,whatsnew.json,awards.json,icons*.json} "$assets/"
cp -R "$tv"/assets/{fonts,i18n,sounds,guide,flags} "$assets/"
cp -R "$tv/third_party/licenses" "$contents/Resources/"
cp "$tv/LICENSE" "$contents/Resources/licenses/Origins+.txt"
python3 - "$tv/pkg/appinfo.json" "$contents" <<'PY'
import json,plistlib,sys,pathlib
version=json.load(open(sys.argv[1]))['version']
dst=pathlib.Path(sys.argv[2])
info=dict(CFBundleIdentifier='app.originsplus.mac',CFBundleExecutable='Origins+',
          CFBundleName='Origins+',CFBundleDisplayName='Origins+',CFBundleIconFile='Origins.icns',
          CFBundleShortVersionString=version,CFBundleVersion=version,
          CFBundleInfoDictionaryVersion='6.0',CFBundlePackageType='APPL',
          LSApplicationCategoryType='public.app-category.entertainment',
          NSLocalNetworkUsageDescription='Origins+ uses your local network to approve profile sync and send IPTV logins to Android devices you choose.',
          NSHighResolutionCapable=True,NSPrincipalClass='NSApplication',
          LSMinimumSystemVersion='26.0', NSAppTransportSecurity={'NSAllowsArbitraryLoadsForMedia': True})
(dst/'Info.plist').write_bytes(plistlib.dumps(info))
(dst/'Resources/appinfo.json').write_text(json.dumps(dict(version=version,title='Origins+',id=info['CFBundleIdentifier'])))
PY
# Reuse the square, dark-background ORIGINS+ artwork. Only convert icon formats.
art="$here/../tizen/tizentv/launcher-icon.png"
icons="$stage/Origins.iconset"
mkdir "$icons"
for size in 16 32 128 256 512; do
  sips -z "$size" "$size" "$art" --out "$icons/icon_${size}x${size}.png" >/dev/null
  sips -z "$((size*2))" "$((size*2))" "$art" --out "$icons/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$icons" -o "$contents/Resources/Origins.icns"
if find "$app" \( -name 'xtream.json*' -o -name 'state.json*' -o -name 'profile*.json' -o -name '.env*' -o -type l \) -print | grep .; then
  echo "Unexpected app data or symlink in bundle" >&2; exit 1
fi
if LC_ALL=C grep -raFl "$HOME/" "$app"; then echo "Private build path in bundle" >&2; exit 1; fi
codesign -f -s - "$contents/Frameworks/libsbengine.dylib"
codesign -f -s - "$app"
codesign --verify --deep --strict --verbose=2 "$app"
plutil -lint "$contents/Info.plist"
dest="$workspace/Origins+.app"
if [[ -e "$dest" ]]; then
  [[ "$(plutil -extract CFBundleIdentifier raw "$dest/Contents/Info.plist")" == app.originsplus.mac ]] || exit 1
  mv "$dest" "$stage/old.app"
fi
mv "$app" "$dest"
echo "$dest"
