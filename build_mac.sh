#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
build=${BUILD_DIR:-build-mac}
case "${1:-}" in
    --help|-h) echo 'Usage: ./build_mac.sh [--offline]  (BUILD_DIR, JOBS)'; exit 0 ;;
    --offline|'') ;;
    *) echo 'Expected --offline or --help' >&2; exit 2 ;;
esac
[[ $# -le 1 ]] || exit 2
[[ $(uname -s) == Darwin ]] || { echo 'Requires macOS' >&2; exit 1; }
for tool in cmake ctest xcrun; do
    command -v "$tool" >/dev/null || { echo "Missing tool: $tool" >&2; exit 1; }
done
xcrun --find clang++ >/dev/null
mkdir -p "$build"

# Use the same sources as tools/fetch_dict.ps1. Never replace a local dictionary.
fetch() {
    local dest="dict/$1" url=$2 minimum=$3 tmp
    if [[ -s "$dest" ]]; then return; fi
    if [[ ${offline} == yes || -e "$dest" ]]; then
        echo "Missing or empty dictionary: $dest" >&2
        exit 1
    fi
    tmp=$(mktemp "$build/$1.XXXXXX")
    curl -fsSL --retry 2 --connect-timeout 15 --max-time 300 "$url" -o "$tmp"
    [[ $(wc -c < "$tmp") -ge $minimum ]] || { echo "Incomplete download: $dest" >&2; exit 1; }
    cp -n "$tmp" "$dest"
}
offline=no
if [[ ${1:-} == --offline ]]; then offline=yes; fi
fetch cedict.txt https://raw.githubusercontent.com/rhcarvalho/cedict/master/cedict_1_0_ts_utf-8_mdbg.txt 1000000
fetch ecdict.csv https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv 10000000

cmake -S . -B "$build" -G 'Unix Makefiles' -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel "${JOBS:-4}"
(cd "$build" && ctest --output-on-failure -V)
"$build/mac_ime_probe" --self-test
echo "[wordlens] $build/WordLens.app"
