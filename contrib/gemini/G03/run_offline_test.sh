#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UPSTREAM_URL="https://github.com/open-dynamic-robot-initiative/master-board.git"
UPSTREAM_SHA="574fe988270aa3da948484ad3fa1f15dbf8162bf"

ODRI_REPO_DIR="${ODRI_REPO_DIR:-/tmp/odri_g03_upstream/master-board}"
BUILD_DIR="${G03_BUILD_DIR:-/tmp/odri_g03_build}"

mkdir -p "$(dirname "$ODRI_REPO_DIR")" "$BUILD_DIR"

if [ ! -d "$ODRI_REPO_DIR/.git" ]; then
  echo "[G03] Cloning upstream ODRI master-board into isolated dir: $ODRI_REPO_DIR"
  git clone --no-checkout "$UPSTREAM_URL" "$ODRI_REPO_DIR"
fi

git -C "$ODRI_REPO_DIR" fetch --depth 1 origin "$UPSTREAM_SHA" 2>/dev/null || true
git -C "$ODRI_REPO_DIR" checkout --force "$UPSTREAM_SHA"

ACTUAL_SHA="$(git -C "$ODRI_REPO_DIR" rev-parse HEAD)"
if [ "$ACTUAL_SHA" != "$UPSTREAM_SHA" ]; then
  echo "[G03] ERROR: Upstream SHA mismatch: expected $UPSTREAM_SHA, got $ACTUAL_SHA" >&2
  exit 2
fi
echo "[G03] Verified upstream ODRI SHA: $ACTUAL_SHA"

SDK_DIR="$ODRI_REPO_DIR/sdk/master_board_sdk"
BIN_PATH="$BUILD_DIR/test_odri_session"

echo "[G03] Building offline test harness against real unmodified ODRI SDK..."
g++ -std=c++17 -O2 -Wall -Wextra \
  -I"$SDK_DIR/include" \
  -I"$SCRIPT_DIR" \
  "$SDK_DIR/src/master_board_interface.cpp" \
  "$SDK_DIR/src/motor.cpp" \
  "$SDK_DIR/src/motor_driver.cpp" \
  "$SDK_DIR/src/ETHERNET_types.cpp" \
  "$SDK_DIR/src/ESPNOW_types.cpp" \
  "$SCRIPT_DIR/mock_link_manager.cpp" \
  "$SCRIPT_DIR/test_odri_session.cpp" \
  -pthread \
  -o "$BIN_PATH"

echo "[G03] Checking linked symbols (verifying zero socket/NIC syscalls)..."
FORBIDDEN_SYMS="$(nm -u "$BIN_PATH" | grep -E ' (socket|bind|sendto|recvfrom|ioctl|setsockopt)(@|$)' || true)"
if [ -n "$FORBIDDEN_SYMS" ]; then
  echo "[G03] ERROR: Forbidden socket/NIC symbols found:" >&2
  echo "$FORBIDDEN_SYMS" >&2
  exit 3
fi
echo "[G03] Verified: 0 socket/NIC symbols linked in $BIN_PATH"

echo "[G03] Running offline ODRI session test suite..."
"$BIN_PATH"
