#!/usr/bin/env bash
# Standalone macOS unit tests for NowPlayingMonitor (JSON parsing, snapshot reconciliation,
# pipe EOF recovery, generation isolation, and clean process teardown). No real browser needed.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CHECK_DIR="$(mktemp -d)"
trap 'rm -rf "$CHECK_DIR"' EXIT

swiftc -swift-version 5 -module-cache-path "$CHECK_DIR/cache" \
    "$ROOT/Sources/NowPlayingMonitor.swift" \
    "$ROOT/tests/now-playing/main.swift" \
    -o "$CHECK_DIR/now_playing_test" \
    -framework Foundation

"$CHECK_DIR/now_playing_test"
