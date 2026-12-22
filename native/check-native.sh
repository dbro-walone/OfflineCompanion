#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/kurocat"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
python3 tests/rig/reference.py --check
for test in tests/{companion,rig,skin-format,plugin-format,win-input,key-sound,asset-drop,obs-gaze,music-players,outline-color}/*.cpp; do
    echo "Testing $test"
    c++ -std=c++17 -O2 -I shared "$test" -o "$tmp/test"
    if [[ "$test" == tests/rig/* ]]; then
        "$tmp/test" tests/rig/golden.tsv
    else
        "$tmp/test"
    fi
done
