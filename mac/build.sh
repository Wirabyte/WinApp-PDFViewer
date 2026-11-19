#!/bin/bash
# Builds W-PDFViewer.app for macOS (universal: Apple silicon and Intel). Needs only the Xcode command line tools.
# Usage: ./build.sh            output: dist/W-PDFViewer.app
set -euo pipefail
cd "$(dirname "$0")"

APP="dist/W-PDFViewer.app"
BIN="$APP/Contents/MacOS/W-PDFViewer"
rm -rf dist build
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" build

# One binary per architecture, then joined into a universal binary.
for arch in arm64 x86_64; do
  swiftc -O -module-name WPDFViewer -target "$arch-apple-macos12.0" Sources/*.swift -o "build/W-PDFViewer-$arch"
done
lipo -create build/W-PDFViewer-arm64 build/W-PDFViewer-x86_64 -output "$BIN"

cp Info.plist "$APP/Contents/Info.plist"
cp Fonts/*.ttf "$APP/Contents/Resources/"   # Sarabun and Prompt, the same fonts as the Windows app
cp -R Office "$APP/Contents/Resources/Office"   # the W-PDF ribbon tab for Word, Excel and PowerPoint (made by tools/make_addins.py)

# App icon: every size macOS asks for, made from the 1024 px artwork.
ICONSET="build/AppIcon.iconset"
mkdir -p "$ICONSET"
for s in 16 32 128 256 512; do
  sips -z $s $s icon-1024.png --out "$ICONSET/icon_${s}x${s}.png" >/dev/null
  d=$((s * 2))
  sips -z $d $d icon-1024.png --out "$ICONSET/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/AppIcon.icns"

# Ad-hoc signature so the app runs on this Mac. Sharing it with other Macs needs a Developer ID signature and notarization.
codesign --force --deep --sign - "$APP"
echo "Built $APP"
lipo -archs "$BIN"

# Disk image for handing the app to someone: the app next to a link to the Applications folder.
STAGE="build/dmg"
rm -rf "$STAGE" dist/W-PDFViewer.dmg
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
hdiutil create -quiet -volname "W-PDFViewer" -srcfolder "$STAGE" -ov -format UDZO dist/W-PDFViewer.dmg
echo "Built dist/W-PDFViewer.dmg"
