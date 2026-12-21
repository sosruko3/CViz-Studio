#!/usr/bin/env bash
# Package a self-contained portable Linux tarball:
#   dist/cviz-studio-linux-<arch>.tar.gz
#
# Recommended build environment for public GitHub Releases:
#   Ubuntu 24.04 LTS (glibc 2.39) so the tarball runs across Ubuntu 24.04+,
#   Debian 13+, Fedora, and Arch Linux.
#
# Usage:
#   ./scripts/package-linux-portable.sh                     # builds Release with $ORIGIN/lib RPATH and packages
#   ./scripts/package-linux-portable.sh --binary <path>     # packages an existing cviz-studio binary (requires patchelf)
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
ARCH="$(uname -m)"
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
    -DCVIZ_PORTABLE_RPATH=ON
  )
  if command -v ninja >/dev/null 2>&1; then
    CMAKE_ARGS+=(-G Ninja)
  fi
  echo "==> Configuring portable Release build in ${BUILD_DIR}"
  cmake "${CMAKE_ARGS[@]}"
  echo "==> Building cviz-studio..."
  cmake --build "${BUILD_DIR}" --target cviz-studio -j "${JOBS}"
  BIN_SRC="${BUILD_DIR}/cviz-studio"
else
  BIN_SRC="${EXISTING_BIN}"
fi

if [[ ! -x "${BIN_SRC}" ]]; then
  echo "Error: executable not found at ${BIN_SRC}" >&2
  exit 1
fi

if ! command -v patchelf >/dev/null 2>&1; then
  echo "Warning: 'patchelf' not found in PATH." >&2
  echo "         Install patchelf so bundled lib/ and plugins/ embed \$ORIGIN RPATH cleanly." >&2
fi

PKG_NAME="cviz-studio-linux-${ARCH}"
STAGE_DIR="${OUT_DIR}/${PKG_NAME}"
rm -rf "${STAGE_DIR}"
mkdir -p "${STAGE_DIR}/lib" "${STAGE_DIR}/plugins" "${STAGE_DIR}/resources"

cp -a "${BIN_SRC}" "${STAGE_DIR}/cviz-studio"
chmod +x "${STAGE_DIR}/cviz-studio"
if command -v patchelf >/dev/null 2>&1; then
  patchelf --set-rpath '$ORIGIN/lib' "${STAGE_DIR}/cviz-studio"
fi

# Copy read-only assets
cp -a "${ROOT_DIR}/themes" "${STAGE_DIR}/themes"
cp -a "${ROOT_DIR}/resources/style.qss.in" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/resources/icons" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/resources/templates" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/resources/tracer" "${STAGE_DIR}/resources/"
cp -a "${ROOT_DIR}/resources/cviz-studio.desktop" "${STAGE_DIR}/resources/"

# Locate Qt6 plugins directory
QT_PLUGINS_DIR=""
for qpaths in qtpaths6 qtpaths-qt6 qtpaths; do
  if command -v "${qpaths}" >/dev/null 2>&1; then
    QT_PLUGINS_DIR="$("${qpaths}" --query QT_INSTALL_PLUGINS 2>/dev/null || true)"
    [[ -d "${QT_PLUGINS_DIR}" ]] && break
  fi
done
if [[ -z "${QT_PLUGINS_DIR}" ]]; then
  for cand in /usr/lib64/qt6/plugins /usr/lib/x86_64-linux-gnu/qt6/plugins /usr/lib/aarch64-linux-gnu/qt6/plugins /usr/lib/qt6/plugins; do
    if [[ -d "${cand}" ]]; then
      QT_PLUGINS_DIR="${cand}"
      break
    fi
  done
fi

if [[ -z "${QT_PLUGINS_DIR}" || ! -d "${QT_PLUGINS_DIR}" ]]; then
  echo "Error: could not locate Qt6 plugins directory." >&2
  exit 1
fi
echo "==> Using Qt6 plugins from: ${QT_PLUGINS_DIR}"

copy_plugin_group() {
  local subdir="$1"
  shift
  [[ -d "${QT_PLUGINS_DIR}/${subdir}" ]] || return 0
  mkdir -p "${STAGE_DIR}/plugins/${subdir}"
  for pattern in "$@"; do
    for f in "${QT_PLUGINS_DIR}/${subdir}"/${pattern}; do
      [[ -f "$f" ]] && cp -a "$f" "${STAGE_DIR}/plugins/${subdir}/"
    done
  done
}

copy_plugin_group platforms "libqwayland*.so" "libqxcb.so"
copy_plugin_group imageformats "libqsvg.so" "libqpng.so" "libqjpeg.so"
copy_plugin_group iconengines "libqsvgicon.so"
copy_plugin_group wayland-shell-integration "*.so"
copy_plugin_group wayland-decoration-client "*.so"
copy_plugin_group wayland-graphics-integration-client "libqt-plugin-wayland-egl.so" "libshm-emulation-server.so"
copy_plugin_group xcbglintegrations "*.so"
copy_plugin_group platforminputcontexts "libcomposeplatforminputcontextplugin.so" "libibusplatforminputcontextplugin.so"

# Core host ABI libraries that MUST come from the user's OS (never bundle!)
should_exclude_lib() {
  local base="$1"
  case "${base}" in
    ld-linux*.so*|libc.so*|libm.so*|libdl.so*|librt.so*|libpthread.so*|libresolv.so*|libutil.so*) return 0 ;;
    libstdc++.so*|libgcc_s.so*|libmvec.so*|libanl.so*|libasan.so*|libubsan.so*|liblsan.so*) return 0 ;;
    libGL.so*|libGLX.so*|libGLdispatch.so*|libEGL.so*|libOpenGL.so*|libdrm.so*|libgbm.so*|libvulkan.so*) return 0 ;;
    libwayland-client.so*|libwayland-cursor.so*|libwayland-egl.so*|libwayland-server.so*) return 0 ;;
    libX11.so*|libX11-xcb.so*|libxcb.so*|libXext.so*|libXrender.so*|libXfixes.so*|libXi.so*|libXrandr.so*|libXcursor.so*) return 0 ;;
    libfontconfig.so*|libfreetype.so*|libharfbuzz.so*|libglib-2.0.so*|libgobject-2.0.so*|libgio-2.0.so*|libdbus-1.so*|libexpat.so*|libz.so*|libuuid.so*) return 0 ;;
    libasound.so*|libpulse*.so*|libpipewire*.so*|libudev.so*|libsystemd.so*|libcap.so*|libselinux.so*) return 0 ;;
    *) return 1 ;;
  esac
}

collect_deps() {
  local target="$1"
  local line dep base
  while IFS= read -r line; do
    dep="$(awk '/=> \// {print $3}' <<< "${line}")"
    [[ -n "${dep}" && -f "${dep}" ]] || continue
    base="$(basename "${dep}")"
    if should_exclude_lib "${base}"; then
      continue
    fi
    if [[ ! -e "${STAGE_DIR}/lib/${base}" ]]; then
      cp -L "${dep}" "${STAGE_DIR}/lib/${base}"
      chmod 644 "${STAGE_DIR}/lib/${base}"
      if command -v patchelf >/dev/null 2>&1; then
        patchelf --set-rpath '$ORIGIN' "${STAGE_DIR}/lib/${base}" 2>/dev/null || true
      fi
      collect_deps "${STAGE_DIR}/lib/${base}"
    fi
  done < <(ldd "${target}" 2>/dev/null || true)
}

echo "==> Bundling Qt6 & QScintilla shared libraries..."
collect_deps "${STAGE_DIR}/cviz-studio"
while IFS= read -r -d '' plug; do
  if command -v patchelf >/dev/null 2>&1; then
    patchelf --set-rpath '$ORIGIN/../../lib' "${plug}" 2>/dev/null || true
  fi
  collect_deps "${plug}"
done < <(find "${STAGE_DIR}/plugins" -name '*.so' -print0)

cat > "${STAGE_DIR}/qt.conf" <<'EOF'
[Paths]
Prefix = .
Plugins = plugins
Libraries = lib
EOF

mkdir -p "${OUT_DIR}"
TARBALL="${OUT_DIR}/${PKG_NAME}.tar.gz"
tar -C "${OUT_DIR}" -czf "${TARBALL}" "${PKG_NAME}"

echo "==> Verifying Qt/QScintilla resolution via ldd:"
ldd "${STAGE_DIR}/cviz-studio" | grep -E "Qt6|qscintilla" || true
echo "==> Created portable bundle: ${TARBALL}"
