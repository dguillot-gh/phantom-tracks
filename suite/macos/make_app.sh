#!/bin/bash
# Puts PhantomTracks.app together: make_app.sh <suite build folder> <packed clang folder> <out folder> <version>
# The build folder holds frontend/PhantomTracks, runtime-ph/ and runtime-st/ (build-suite-macos.yml).
set -euo pipefail
build=$1 clang=$2 out=$3 version=$4
here=$(cd "$(dirname "$0")" && pwd)
app="$out/PhantomTracks.app"
min=$(sw_vers -productVersion | cut -d. -f1).0  # (Homebrew's clang needs at least the macOS it was packed on)
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$build/frontend/PhantomTracks" "$build/runtime-ph/frontend/PhantomHourglass" \
   "$build/runtime-st/frontend/SpiritTracks" "$app/Contents/MacOS/"
cp -R "$clang" "$app/Contents/Resources/clang"

icons=$(mktemp -d)/icon.iconset
mkdir -p "$icons"
for s in 16 32 128 256 512; do
  sips -z $s $s "$here/../frontend/res/icon.png" --out "$icons/icon_${s}x${s}.png" > /dev/null
  sips -z $((s * 2)) $((s * 2)) "$here/../frontend/res/icon.png" --out "$icons/icon_${s}x${s}@2x.png" > /dev/null
done
iconutil -c icns "$icons" -o "$app/Contents/Resources/PhantomTracks.icns"

cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Phantom Tracks</string>
  <key>CFBundleDisplayName</key><string>Phantom Tracks</string>
  <key>CFBundleIdentifier</key><string>com.phantomtracks.mac</string>
  <key>CFBundleExecutable</key><string>PhantomTracks</string>
  <key>CFBundleIconFile</key><string>PhantomTracks</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$version</string>
  <key>CFBundleVersion</key><string>$version</string>
  <key>LSMinimumSystemVersion</key><string>$min</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
PLIST
plutil -lint "$app/Contents/Info.plist"

# Signed ad hoc (there is no Apple developer account): the player allows the app once in System Settings.
for p in PhantomHourglass SpiritTracks; do codesign --force --sign - "$app/Contents/MacOS/$p"; done
codesign --force --sign - "$app"
codesign --verify --deep --strict --verbose=2 "$app"
