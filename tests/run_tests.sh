#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${1:-build}"
BUILD_TYPE="${2:-Release}"
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

cd "$REPO_ROOT"

echo "[1/3] Configuring CMake ($BUILD_DIR)..."
cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DBUILD_TESTS=ON

echo "[2/3] Building smart-ssh + GoogleTest suite ($BUILD_TYPE)..."
cmake --build "$BUILD_DIR" --config "$BUILD_TYPE"

echo "[3/3] Running full test suite (GoogleTest + Python RPi Vault)..."
ctest --test-dir "$BUILD_DIR" -C "$BUILD_TYPE" --output-on-failure
echo "[+] All tests passed!"
