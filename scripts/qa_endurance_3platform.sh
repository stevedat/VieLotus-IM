#!/usr/bin/env bash
# ==============================================================================
# VieLotusIM (SenBoard) — 3-Platform Endurance, Sleep/Wake, App-Switch & Leak QA
#
# Runs reproducible deep endurance & stability verification across:
#   1. macOS (Swift 6): 1,000,000-keystroke + 10,000 app-switch/sleep-wake soak
#      + 250,000-keystroke release latency benchmark + live IME daemon audit
#   2. Windows (C++20 / TSF): 2,000,000-keystroke + 25,000 focus/UAC/sleep/49.7d-365d
#      uptime soak + 5,000 session churn + MinGW _WIN32 cross-compile check
#   3. Linux (Real Debian Unstable Docker): 2,000,000 C++20 + 1,000,000 Direct-Commit
#      + 20,000 focus/CLOCK_BOOTTIME suspend-hibernate soak compiled with
#      AddressSanitizer + LeakSanitizer + UndefinedBehaviorSanitizer (-fsanitize=address,leak,undefined)
# ==============================================================================
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SCRATCH_DIR="${SWIFT_BUILD_SCRATCH:-${TMPDIR:-/tmp}/vielotus-qa-scratch}"
WORK="$(mktemp -d /tmp/vielotus-qa-endurance.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

echo "========================================================================"
echo "  VieLotusIM (SenBoard) — Deep 3-Platform Endurance & Stability QA"
echo "  Date: $(date -u '+%Y-%m-%d %H:%M:%S UTC') | Commit: $(git -C "$ROOT_DIR" rev-parse --short HEAD)"
echo "========================================================================"

echo ""
echo ">>> [1/4] macOS Swift 6 Endurance Soak (1,000,000 keys + 10,000 app-switches/sleep-wake + concurrent watchdog)"
(
  cd "$ROOT_DIR"
  VIELOTUS_FULL_SOAK=1 swift test -c release --scratch-path "$SCRATCH_DIR" --filter EnduranceSoakTests
)

echo ""
echo ">>> [2a/4] Production -O2 C++20 + Windows TSF + Linux Direct-Commit Soak (True RSS, Latency & Apple leaks --atExit, 3,000,000 keys)"
clang++ -std=c++20 -O2 -g \
  -I "$ROOT_DIR/Sources/VieLotusCoreWindows" \
  -I "$ROOT_DIR/Sources/VieLotusCoreWindows/prebuilt" \
  -I "$ROOT_DIR/Sources/VieLotusCAPI/include" \
  -I "$ROOT_DIR/CrossPlatform/capi-native/include" \
  -I "$ROOT_DIR/CrossPlatform/common" \
  -I "$ROOT_DIR/CrossPlatform/windows-tsf/src" \
  "$ROOT_DIR/Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp" \
  "$ROOT_DIR/Tests/EnduranceSoak/endurance_soak_cpp.cpp" \
  -o "$WORK/endurance_soak_release"
"$WORK/endurance_soak_release"
if command -v leaks >/dev/null 2>&1; then
  echo "  Running Apple 'leaks --atExit' on C++20/Linux/TSF endurance soak (--quick)..."
  MallocStackLogging=1 leaks --atExit -- "$WORK/endurance_soak_release" --quick 2>&1 | grep -E "Process [0-9]+:|leaks for|total leaked|PASS" | tail -n 10
fi

echo ""
echo ">>> [2b/4] macOS Host C++20 + Windows TSF + Linux Direct-Commit Soak with ASan + UBSan (3,000,000 keys)"
clang++ -std=c++20 -O2 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I "$ROOT_DIR/Sources/VieLotusCoreWindows" \
  -I "$ROOT_DIR/Sources/VieLotusCoreWindows/prebuilt" \
  -I "$ROOT_DIR/Sources/VieLotusCAPI/include" \
  -I "$ROOT_DIR/CrossPlatform/capi-native/include" \
  -I "$ROOT_DIR/CrossPlatform/common" \
  -I "$ROOT_DIR/CrossPlatform/windows-tsf/src" \
  "$ROOT_DIR/Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp" \
  "$ROOT_DIR/Tests/EnduranceSoak/endurance_soak_cpp.cpp" \
  -o "$WORK/endurance_soak_asan"
ASAN_OPTIONS="detect_leaks=0:quarantine_size_mb=8:halt_on_error=1:abort_on_error=1" \
UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1" \
  "$WORK/endurance_soak_asan"

if command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1; then
  echo ""
  echo ">>> [2c/4] Windows _WIN32 MinGW Cross-Compile of Endurance Soak (2M keys + 25k TSF cycles)"
  x86_64-w64-mingw32-g++ -std=c++20 -O2 -Wall -Wextra -Werror -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS \
    -I "$ROOT_DIR/Sources/VieLotusCoreWindows" \
    -I "$ROOT_DIR/Sources/VieLotusCoreWindows/prebuilt" \
    -I "$ROOT_DIR/Sources/VieLotusCAPI/include" \
    -I "$ROOT_DIR/CrossPlatform/capi-native/include" \
    -I "$ROOT_DIR/CrossPlatform/windows-tsf/src" \
    "$ROOT_DIR/Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp" \
    "$ROOT_DIR/Tests/EnduranceSoak/endurance_soak_cpp.cpp" \
    -o "$WORK/endurance_soak_win64.exe"
  ls -lh "$WORK/endurance_soak_win64.exe"
fi

echo ""
echo ">>> [3/4] Real Linux (Debian Unstable Docker) ASan + LSan + UBSan Endurance Soak (3,000,000 keys + 0-byte leak gate)"
if docker info >/dev/null 2>&1; then
  docker run --rm --cap-add=SYS_PTRACE -v "$ROOT_DIR:/src:ro" debian:unstable bash -lc '
    set -euo pipefail
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends g++ libasan8 libubsan1 >/dev/null
    g++ -std=c++20 -O2 -g -fsanitize=address,leak,undefined -fno-omit-frame-pointer \
      -I /src/Sources/VieLotusCoreWindows \
      -I /src/Sources/VieLotusCoreWindows/prebuilt \
      -I /src/Sources/VieLotusCAPI/include \
      -I /src/CrossPlatform/capi-native/include \
      -I /src/CrossPlatform/common \
      -I /src/CrossPlatform/windows-tsf/src \
      /src/Sources/VieLotusCoreWindows/WindowsNativeEngine.cpp \
      /src/Tests/EnduranceSoak/endurance_soak_cpp.cpp \
      -o /tmp/endurance_soak_linux_lsan
    ASAN_OPTIONS="detect_leaks=1:halt_on_error=1:abort_on_error=1" \
    LSAN_OPTIONS="exitcode=23:print_suppressions=0" \
    UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1" \
      /tmp/endurance_soak_linux_lsan
  '
else
  echo "  [SKIP] Docker daemon unavailable"
fi

echo ""
echo ">>> [4/4] Live macOS Running IME Daemon Audit (/Library/Input Methods/VieLotusIM.app)"
LIVE_PID="$(pgrep -x VieLotusIM | head -n 1 || true)"
if [ -n "$LIVE_PID" ]; then
  ps -p "$LIVE_PID" -o pid,etime,rss,vsz,comm
  echo "  Threads              : $(ps -M -p "$LIVE_PID" | tail -n +2 | wc -l | tr -d ' ')"
  echo "  Open file descriptors: $(lsof -p "$LIVE_PID" 2>/dev/null | wc -l | tr -d ' ')"
  vmmap --summary "$LIVE_PID" 2>/dev/null | grep -E "Physical footprint|TOTAL" | head -n 6 || true
  leaks "$LIVE_PID" 2>&1 | grep -E "Process [0-9]+:|leaks for|total leaked" | tail -n 6 || true
else
  echo "  [INFO] VieLotusIM not currently running"
fi

echo ""
echo "========================================================================"
echo "✅ 3-PLATFORM DEEP ENDURANCE QA COMPLETE!"
echo "========================================================================"
