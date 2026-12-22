#!/usr/bin/env bash
# Package a runtime-only portable Windows archive (run inside MSYS2 UCRT64 or CLANGARM64 bash):
#   dist/cviz-studio-windows-x86_64.zip   (UCRT64)
#   dist/cviz-studio-windows-arm64.zip    (CLANGARM64)
#
# Bundles CViz Studio, Qt6/QScintilla/MinGW runtime DLLs, and read-only assets.
# Does NOT bundle the MSYS2 compiler/debugger toolchain; end users need MSYS2 UCRT64
# or CLANGARM64 (clang/gcc, gdb, llvm-objdump) on PATH to compile and trace user code.
#
# Usage:
#   bash ./scripts/package-windows-portable.sh                     # builds Release and packages
#   bash ./scripts/package-windows-portable.sh --binary <path>     # packages an existing cviz-studio.exe
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
OUT_DIR="${ROOT_DIR}/dist"
BUILD_DIR="${ROOT_DIR}/build-portable"
EXISTING_BIN=""
JOBS="$(nproc 2>/dev/null || echo 4)"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --binary)
      EXISTING_BIN="$2"
      shift 2
      ;;
    --out-dir)
      OUT_DIR="$2"
      shift 2
      ;;
    -j)
      JOBS="$2"
      shift 2
      ;;
    -h|--help)
      sed -n '2,12p' "$0"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

if [[ -z "${EXISTING_BIN}" ]]; then
  CMAKE_ARGS=(
    -S "${ROOT_DIR}"
    -B "${BUILD_DIR}"
    -DCMAKE_BUILD_TYPE=Release
    -DCVIZ_ENABLE_SANITIZERS=OFF
    -DCVIZ_NATIVE_OPT=OFF
  )
  if command -v ninja >/dev/null 2>&1; then
    CMAKE_ARGS+=(-G Ninja)
  fi
  echo "==> Configuring portable Release build in ${BUILD_DIR}"
  cmake "${CMAKE_ARGS[@]}"
  echo "==> Building cviz-studio..."
  cmake --build "${BUILD_DIR}" --target cviz-studio -j "${JOBS}"
  BIN_SRC="${BUILD_DIR}/cviz-studio.exe"
else
  BIN_SRC="${EXISTING_BIN}"
fi

if [[ ! -f "${BIN_SRC}" ]]; then
  echo "Error: executable not found at ${BIN_SRC}" >&2
  exit 1
fi

if ! command -v windeployqt6 >/dev/null 2>&1; then
  echo "Error: 'windeployqt6' not found in PATH." >&2
  echo "       Run this script inside MSYS2 UCRT64 or CLANGARM64 with qt6-base installed." >&2
  exit 1
fi

if ! command -v ldd >/dev/null 2>&1; then
  echo "Error: 'ldd' not found in PATH." >&2
  exit 1
fi

if ! command -v python3 >/dev/null 2>&1; then
  echo "Error: 'python3' not found in PATH (needed to create .zip without extra MSYS2 tools)." >&2
  exit 1
fi

# Resolve active MSYS2 subsystem prefix (/ucrt64 or /clangarm64) and output arch name.
MSYS_PREFIX="${MSYSTEM_PREFIX:-/ucrt64}"
MSYS_PREFIX_LOWER="$(tr '[:upper:]' '[:lower:]' <<< "${MSYS_PREFIX}")"
case "${MSYSTEM:-UCRT64}" in
  CLANGARM64) ARCH="arm64" ;;
  *) ARCH="x86_64" ;;
esac

PKG_NAME="cviz-studio-windows-${ARCH}"
STAGE_DIR="${OUT_DIR}/${PKG_NAME}"
rm -rf "${STAGE_DIR}"
mkdir -p "${STAGE_DIR}/resources"

cp "${BIN_SRC}" "${STAGE_DIR}/cviz-studio.exe"
chmod +x "${STAGE_DIR}/cviz-studio.exe"

# Copy read-only assets (skip Linux .desktop file and Windows .rc resource source).
cp -a "${ROOT_DIR}/themes" "${STAGE_DIR}/themes"
cp -a "${ROOT_DIR}/resources/style.qss.in" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/resources/icons" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/resources/templates" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/resources/tracer" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/LICENSE" "${ROOT_DIR}/README.md" "${STAGE_DIR}/"

# Pure CPU rasterization (Qt Widgets + QGraphicsView, zero OpenGL usage), so
# --no-opengl-sw drops the ~20 MB software Mesa fallback DLL safely.
# Keep windeployqt6's default flat layout so no qt.conf is required.
echo "==> Running windeployqt6..."
windeployqt6 \
  --release \
  --no-translations \
  --no-opengl-sw \
  --no-system-d3d-compiler \
  --dir "${STAGE_DIR}" \
  "${STAGE_DIR}/cviz-studio.exe"

is_windows_system_entry() {
  local entry_lower="$1"
  local base_lower
  base_lower="$(basename "${entry_lower}")"
  case "${base_lower}" in
    api-ms-win-*|ext-ms-win-*) return 0 ;;
  esac
  case "${entry_lower}" in
    /c/windows/*|/[a-z]/windows/*) return 0 ;;
  esac
  return 1
}

# windeployqt6 only deploys Qt's own graph and often misses MSYS2 transitive DLLs
# (qscintilla2_qt6.dll, libgcc_s_seh-1.dll/libstdc++-6.dll or libc++.dll/libunwind.dll, libicu*, etc.).
declare -A VISITED_BIN=()

copy_msys_deps() {
  local target="$1"
  local target_key
  target_key="$(tr '[:upper:]' '[:lower:]' <<< "${target}")"
  if [[ -n "${VISITED_BIN[${target_key}]:-}" ]]; then
    return 0
  fi
  VISITED_BIN["${target_key}"]=1

  local line dll_name dep_path lower_dep base_name
  while IFS= read -r line; do
    if [[ "${line}" =~ ^[[:space:]]*([^[:space:]].*)[[:space:]]+=\>[[:space:]]+(.+)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
      dep_path="${BASH_REMATCH[2]}"
      lower_dep="$(tr '[:upper:]' '[:lower:]' <<< "${dep_path}")"
      if is_windows_system_entry "${lower_dep}"; then
        continue
      fi
      [[ "${lower_dep}" == "${MSYS_PREFIX_LOWER}"/* ]] || continue
      [[ -f "${dep_path}" ]] || continue
      base_name="$(basename "${dep_path}")"
      if [[ ! -e "${STAGE_DIR}/${base_name}" ]]; then
        cp -L "${dep_path}" "${STAGE_DIR}/${base_name}"
        chmod 644 "${STAGE_DIR}/${base_name}"
      fi
      copy_msys_deps "${STAGE_DIR}/${base_name}"
    elif [[ "${line}" =~ ^[[:space:]]*([^[:space:]].*)[[:space:]]+=\>[[:space:]]+not[[:space:]]+found$ ]]; then
      dll_name="${BASH_REMATCH[1]}"
      lower_dep="$(tr '[:upper:]' '[:lower:]' <<< "${dll_name}")"
      if is_windows_system_entry "${lower_dep}"; then
        continue
      fi
      echo "Error: unresolved DLL '${dll_name}' while scanning ${target}" >&2
      return 1
    fi
  done < <(ldd "${target}" 2>/dev/null || true)
}

echo "==> Copying recursive ${MSYS_PREFIX}/ DLL closure..."
copy_msys_deps "${STAGE_DIR}/cviz-studio.exe"
while IFS= read -r -d '' dll; do
  copy_msys_deps "${dll}"
done < <(find "${STAGE_DIR}" -mindepth 2 -name '*.dll' -print0)

# Verify zero unresolved or MSYS-prefix-leaked dependencies when ${MSYS_PREFIX}/bin is removed from PATH.
# Keep /usr/bin on PATH so MSYS2's ldd executable itself can still launch.
echo "==> Verifying staged DLL closure without ${MSYS_PREFIX}/bin on PATH..."
VERIFY_PATH="${STAGE_DIR}:/c/Windows/System32:/c/Windows:/usr/bin"
VERIFY_FAILED=0

verify_target() {
  local target="$1"
  local line dll_name dep_path lower_dep
  while IFS= read -r line; do
    if [[ "${line}" =~ ^[[:space:]]*([^[:space:]].*)[[:space:]]+=\>[[:space:]]+not[[:space:]]+found$ ]]; then
      dll_name="${BASH_REMATCH[1]}"
      lower_dep="$(tr '[:upper:]' '[:lower:]' <<< "${dll_name}")"
      if is_windows_system_entry "${lower_dep}"; then
        continue
      fi
      echo "Error: missing DLL '${dll_name}' required by ${target}" >&2
      VERIFY_FAILED=1
    elif [[ "${line}" =~ ^[[:space:]]*([^[:space:]].*)[[:space:]]+=\>[[:space:]]+(.+)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
      dll_name="${BASH_REMATCH[1]}"
      dep_path="${BASH_REMATCH[2]}"
      lower_dep="$(tr '[:upper:]' '[:lower:]' <<< "${dep_path}")"
      if is_windows_system_entry "${lower_dep}"; then
        continue
      fi
      if [[ "${lower_dep}" == "${MSYS_PREFIX_LOWER}"/* ]]; then
        echo "Error: '${dll_name}' required by ${target} still resolved to ${dep_path} instead of ${STAGE_DIR}" >&2
        VERIFY_FAILED=1
      fi
    fi
  done < <(PATH="${VERIFY_PATH}" ldd "${target}" 2>/dev/null || true)
}

verify_target "${STAGE_DIR}/cviz-studio.exe"
while IFS= read -r -d '' dll; do
  verify_target "${dll}"
done < <(find "${STAGE_DIR}" -mindepth 2 -name '*.dll' -print0)

if [[ "${VERIFY_FAILED}" -ne 0 ]]; then
  echo "Error: DLL closure verification failed for ${STAGE_DIR}" >&2
  exit 1
fi

mkdir -p "${OUT_DIR}"
ZIP_PATH="${OUT_DIR}/${PKG_NAME}.zip"
rm -f "${ZIP_PATH}"

# MSYS2's mingw-w64-ucrt-x86_64-python is native Windows Python, so convert POSIX
# paths with cygpath -m (forward-slash drive paths) when available.
PY_STAGE_DIR="${STAGE_DIR}"
PY_ZIP_PATH="${ZIP_PATH}"
if command -v cygpath >/dev/null 2>&1; then
  PY_STAGE_DIR="$(cygpath -m "${STAGE_DIR}")"
  PY_ZIP_PATH="$(cygpath -m "${ZIP_PATH}")"
fi

echo "==> Archiving into ${ZIP_PATH}..."
python3 - "${PY_STAGE_DIR}" "${PY_ZIP_PATH}" <<'PYEOF'
import pathlib
import sys
import zipfile

stage = pathlib.Path(sys.argv[1]).resolve()
zip_path = pathlib.Path(sys.argv[2]).resolve()
parent = stage.parent

with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
    for item in sorted(stage.rglob("*")):
        if item.is_file():
            zf.write(item, item.relative_to(parent).as_posix())
PYEOF

echo "==> Created portable bundle: ${ZIP_PATH}"
