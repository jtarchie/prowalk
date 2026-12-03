#!/bin/sh
# package.sh VERSION [OUT]: every platform from one machine, a Mac or Linux (all build with cgo off), into OUT/{mac,windows,linux,web}, one directory per itch channel.
set -eu
v=${1:?usage: package.sh VERSION [OUT]}
out=${2:-dist}
cd "$(dirname "$0")/.."
rm -rf "$out"
mkdir -p "$out/mac" "$out/windows" "$out/linux" "$out/web"
ld="-s -w -X main.version=$v"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# macOS: one universal app for Apple Silicon and Intel, ad-hoc signed (no Apple Developer ID yet, so first launch is right-click > Open)
for a in arm64 amd64; do
  CGO_ENABLED=0 GOOS=darwin GOARCH=$a go build -trimpath -ldflags "$ld" -o "$tmp/prowalk-$a" .
done
app="$out/mac/Prowalk.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
# makefat and artgen's own icns, not lipo, sips and iconutil, so a Linux machine packages the same app; makefat pinned, as everything else here is by go.sum
go run github.com/randall77/makefat@v0.0.0-20261123224909-984af5037a54 "$app/Contents/MacOS/prowalk" "$tmp/prowalk-arm64" "$tmp/prowalk-amd64"
go run ./cmd/artgen -only icon -out "$tmp"
cp "$tmp/icon.icns" "$app/Contents/Resources/prowalk.icns"
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Prowalk</string>
  <key>CFBundleDisplayName</key><string>Prowalk</string>
  <key>CFBundleIdentifier</key><string>io.itch.jtarchie.prowalk</string>
  <key>CFBundleExecutable</key><string>prowalk</string>
  <key>CFBundleIconFile</key><string>prowalk</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>${v#v}</string>
  <key>CFBundleVersion</key><string>${v#v}</string>
  <key>LSMinimumSystemVersion</key><string>12.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>LSApplicationCategoryType</key><string>public.app-category.simulation-games</string>
</dict>
</plist>
PLIST
# Ad-hoc either way: Apple's codesign on a Mac, rcodesign (github.com/indygreg/apple-platform-rs) elsewhere
if command -v codesign >/dev/null 2>&1; then
  codesign --force --deep --sign - "$app"
else
  rcodesign sign "$app" >/dev/null
fi

# Windows: no console window behind the game
CGO_ENABLED=0 GOOS=windows GOARCH=amd64 go build -trimpath -ldflags "$ld -H windowsgui" -o "$out/windows/prowalk.exe" .

# Linux: needs the usual desktop GL, X11 and ALSA libraries at run time, loaded on demand
CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags "$ld" -o "$out/linux/prowalk" .

# Web: built so it keeps compiling; not published until it is fast enough (single-threaded WebAssembly runs ~7x slower)
GOOS=js GOARCH=wasm go build -trimpath -ldflags "$ld" -o "$out/web/prowalk.wasm" .
cp "$(go env GOROOT)/lib/wasm/wasm_exec.js" web/index.html "$out/web/"

echo "packaged $v into $out"
