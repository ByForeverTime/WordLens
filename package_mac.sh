#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
case "${1:-}" in
    --help|-h) echo 'Usage: ./package_mac.sh [--offline]  (JOBS)'; exit 0 ;;
esac
mkdir -p build-release dist
build=$(mktemp -d build-release/mac.XXXXXX)
BUILD_DIR="$build" ./build_mac.sh "$@"
app="$build/WordLens.app"
bin="$app/Contents/MacOS/WordLens"
resources="$app/Contents/Resources"
test -x "$bin"
test -s "$resources/WordLens.icns"
for file in cedict.txt ecdict.csv NOTICE.md ECDICT-NOTICE.md; do
    test -s "$resources/dict/$file"
    cmp "dict/$file" "$resources/dict/$file"
done
cp LICENSE "$resources/LICENSE"
# Local distribution only: ad-hoc signing is not Developer ID notarization.
codesign --force --sign - "$app"
codesign --verify --strict "$app"
arch=$(lipo -archs "$bin")
zip="WordLens-macOS-${arch// /-}.zip"
ditto -c -k --keepParent --norsrc "$app" "$build/$zip"
unzip -tq "$build/$zip"
cp "$build/$zip" "dist/$zip"
echo "[wordlens] dist/$zip"
