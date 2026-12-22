#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

BUILD_TYPE="Release"
BUILD_DIR_NAME="build"
SANITIZERS="AUTO"
ENABLE_LTO="ON"
NATIVE_OPT="OFF"
CLEAN=0
RUN_TESTS=0
RUN_APP=0
JOBS=""

usage() {
  cat <<'EOF'
Usage: ./build.sh [mode] [options]

Modes (mutually exclusive, default: --release):
  --release             Build Release (-O3, LTO, dead-code strip) into build/
  --debug               Build Debug (-O0, -g3, ASan+UBSan by default) into build-debug/
  --relwithdebinfo      Build RelWithDebInfo (-O2, -g) into build-relwithdebinfo/
  --reldeb              Alias for --relwithdebinfo

Options:
  --sanitizers, --asan  Force ASan + UBSan ON (works in any mode)
  --no-sanitizers       Force ASan + UBSan OFF (e.g. Debug under GDB/Valgrind)
  --no-lto              Disable Link-Time Optimization in Release
  --native              Enable -march=native in Release (local CPU only)
  --clean               Remove the selected build directory before configuring
  -t, --test            Run ctest after building
  -r, --run             Launch cviz-studio after building
  -j <N>                Number of parallel build jobs
  -h, --help            Show this help message

Examples:
  ./build.sh --release
  ./build.sh --debug --test
  ./build.sh --debug --no-sanitizers --run
  ./build.sh --relwithdebinfo --sanitizers --test
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --release)
      BUILD_TYPE="Release"
      BUILD_DIR_NAME="build"
      ;;
    --debug)
      BUILD_TYPE="Debug"
      BUILD_DIR_NAME="build-debug"
      ;;
    --relwithdebinfo|--reldeb)
      BUILD_TYPE="RelWithDebInfo"
      BUILD_DIR_NAME="build-relwithdebinfo"
      ;;
    --sanitizers|--asan)
      SANITIZERS="ON"
      ;;
    --no-sanitizers)
      SANITIZERS="OFF"
      ;;
    --lto)
      ENABLE_LTO="ON"
      ;;
    --no-lto)
      ENABLE_LTO="OFF"
      ;;
    --native)
      NATIVE_OPT="ON"
      ;;
    --clean)
      CLEAN=1
      ;;
    -t|--test)
      RUN_TESTS=1
      ;;
    -r|--run)
      RUN_APP=1
      ;;
    -j)
      if [[ $# -lt 2 ]]; then
        echo "Error: -j requires a number" >&2
        exit 1
      fi
      JOBS="$2"
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      echo "Run './build.sh --help' for usage." >&2
      exit 1
      ;;
  esac
  shift
done

BUILD_DIR="${SCRIPT_DIR}/${BUILD_DIR_NAME}"

if [[ ${CLEAN} -eq 1 ]]; then
  echo "==> Cleaning ${BUILD_DIR}"
  rm -rf "${BUILD_DIR}"
fi

CMAKE_ARGS=(
  -S "${SCRIPT_DIR}"
  -B "${BUILD_DIR}"
  -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
  -DCVIZ_ENABLE_SANITIZERS="${SANITIZERS}"
  -DCVIZ_ENABLE_LTO="${ENABLE_LTO}"
  -DCVIZ_NATIVE_OPT="${NATIVE_OPT}"
)

if command -v ninja >/dev/null 2>&1; then
  CMAKE_ARGS+=(-G Ninja)
fi

echo "==> Configuring (${BUILD_TYPE}, sanitizers=${SANITIZERS}, lto=${ENABLE_LTO}, native=${NATIVE_OPT}) -> ${BUILD_DIR_NAME}/"
cmake "${CMAKE_ARGS[@]}"

if [[ -f "${BUILD_DIR}/compile_commands.json" ]]; then
  ln -sfn "${BUILD_DIR_NAME}/compile_commands.json" "${SCRIPT_DIR}/compile_commands.json"
fi

BUILD_ARGS=(--build "${BUILD_DIR}")
if [[ -n "${JOBS}" ]]; then
  BUILD_ARGS+=(-j "${JOBS}")
fi

echo "==> Building..."
cmake "${BUILD_ARGS[@]}"

if [[ ${RUN_TESTS} -eq 1 ]]; then
  echo "==> Running tests..."
  ctest --test-dir "${BUILD_DIR}" --output-on-failure
fi

APP_BIN="cviz-studio"
case "$(uname -s)" in
  MINGW*|MSYS*)
    APP_BIN="cviz-studio.exe"
    ;;
esac

echo "==> Done: ${BUILD_DIR}/${APP_BIN}"

if [[ ${RUN_APP} -eq 1 ]]; then
  echo "==> Launching ${APP_BIN}..."
  if [[ "${SANITIZERS}" == "ON" || ( "${SANITIZERS}" == "AUTO" && "${BUILD_TYPE}" == "Debug" ) ]]; then
    # Qt/fontconfig/Mesa libs can trigger LSan noise on shutdown; keep ASan+UBSan active.
    export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}"
  fi
  exec "${BUILD_DIR}/${APP_BIN}"
fi
