#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
src=native/macos
app="$work/Wangzai.app"
bin="$app/Contents/MacOS/Wangzai"
res="$app/Contents/Resources"
sdk=$(xcrun --sdk macosx --show-sdk-path)
mkdir -p "$app/Contents/MacOS" "$res" "$work/Office.iconset" dist
cp "$src/Info.plist" "$app/Contents/"
cp native/office/office.html "$res/"
cp native/kurocat/LICENSE "$res/LICENSE-KuroCat.txt"
plutil -lint "$app/Contents/Info.plist"
# Build the quick-office mark and a non-personalized, disposable fixture for tests.
python3 "$src/fixtures.py" "$work"
echo "Running natively on $(uname -m)"
xcrun clang++ -std=c++17 -O2 "$src/PetRig.cpp" "$src/RigTest.cpp" -o "$work/rigtest"
"$work/rigtest"
iconutil --convert icns "$work/Office.iconset" -o "$res/Office.icns"
for arch in arm64 x86_64; do
    xcrun clang++ -isysroot "$sdk" -std=c++17 -arch "$arch" -mmacosx-version-min=13.0 -O2 \
        -Wall -Wextra -c "$src/PetRig.cpp" -o "$work/rig-$arch.o"
    xcrun swiftc -swift-version 5 -sdk "$sdk" -target "$arch-apple-macosx13.0" -O -whole-module-optimization \
        -import-objc-header "$src/PetRig.h" "$src"/*.swift native/kurocat/Sources/KeyMap.swift \
        "$work/rig-$arch.o" -lc++ -framework AppKit -framework Carbon -framework Security -framework WebKit \
        -o "$work/Wangzai-$arch"
done
xcrun lipo -create "$work/Wangzai-arm64" "$work/Wangzai-x86_64" -output "$bin"
xcrun lipo "$bin" -verify_arch arm64 x86_64
file "$bin"
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict --all-architectures --verbose=2 "$app"
# Report both integration checks even if one fails.
model_status=0
python3 "$src/model-test.py" "$bin" || model_status=$?
python3 - "$bin" <<'PY'
import subprocess,sys
subprocess.run([sys.argv[1],"--smoke"], check=True,timeout=45)
PY
if [ "$model_status" -ne 0 ]; then exit "$model_status"; fi
# Archive the complete, unmodified signed bundle. The fixture and personal
# role files are never part of the public archive or the signed application.
ditto -c -k --norsrc --keepParent "$app" dist/Wangzai-app.zip
# Test what Finder will unpack, including the launcher's executable bit.
mkdir -p "$work/check"
ditto -x -k dist/Wangzai-app.zip "$work/check"
unpacked="$work/check/Wangzai.app"
test -x "$unpacked/Contents/MacOS/Wangzai"
cmp "$bin" "$unpacked/Contents/MacOS/Wangzai"
codesign --verify --strict --all-architectures --verbose=2 "$unpacked"
shasum -a 256 dist/Wangzai-app.zip
