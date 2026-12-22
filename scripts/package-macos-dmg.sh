#!/usr/bin/env bash
set -euo pipefail

# Packages a compiled cviz-studio executable into a standalone macOS Apple Silicon
# .app bundle and compressed .dmg using macdeployqt + ad-hoc codesign.
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

BINARY="$REPO_ROOT/build-portable/cviz-studio"
OUT_DIR="$REPO_ROOT/dist"
VERSION=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --binary)
      BINARY="$2"
      shift 2
      ;;
    --out-dir)
      OUT_DIR="$2"
      shift 2
      ;;
    --version)
      VERSION="$2"
      shift 2
      ;;
    -h|--help)
      echo "Usage: $0 [--binary <path>] [--out-dir <dir>] [--version <ver>]"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

if [[ -z "$VERSION" ]]; then
  VERSION="$(sed -nE 's/^project\(cviz-studio VERSION ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' "$REPO_ROOT/CMakeLists.txt")"
  if [[ -z "$VERSION" ]]; then
    echo "Error: failed to read project VERSION from $REPO_ROOT/CMakeLists.txt" >&2
    exit 1
  fi
fi

if [[ ! -f "$BINARY" ]]; then
  echo "Error: binary not found: $BINARY" >&2
  exit 1
fi

MACDEPLOYQT="$(command -v macdeployqt || true)"
if [[ -z "$MACDEPLOYQT" ]] && command -v brew >/dev/null 2>&1; then
  for formula in qtbase qt; do
    prefix="$(brew --prefix "$formula" 2>/dev/null || true)"
    if [[ -n "$prefix" && -x "$prefix/bin/macdeployqt" ]]; then
      MACDEPLOYQT="$prefix/bin/macdeployqt"
      break
    fi
  done
fi
if [[ -z "$MACDEPLOYQT" ]]; then
  echo "Error: macdeployqt not found. Install Homebrew Qt 6 ('brew install qtbase')." >&2
  exit 1
fi

ARCH="$(uname -m)"
if [[ "$ARCH" == "aarch64" ]]; then
  ARCH="arm64"
fi

WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/cviz_macos_pkg_XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

APP_NAME="CViz Studio.app"
APP_DIR="$WORK_DIR/dmg/$APP_NAME"
CONTENTS="$APP_DIR/Contents"
MACOS_DIR="$CONTENTS/MacOS"
RES_DIR="$CONTENTS/Resources"

mkdir -p "$MACOS_DIR" "$RES_DIR" "$OUT_DIR"

cp "$BINARY" "$MACOS_DIR/cviz-studio"
chmod +x "$MACOS_DIR/cviz-studio"

# Render Info.plist from template
sed "s/@VERSION@/$VERSION/g" "$REPO_ROOT/resources/macos/Info.plist.in" > "$CONTENTS/Info.plist"

# Build .icns from resources/icons/cviz-studio.png using macOS sips + iconutil
ICON_SRC="$REPO_ROOT/resources/icons/cviz-studio.png"
if [[ -f "$ICON_SRC" ]] && command -v sips >/dev/null 2>&1 && command -v iconutil >/dev/null 2>&1; then
  ICONSET="$WORK_DIR/cviz-studio.iconset"
  mkdir -p "$ICONSET"
  for sz in 16 32 128 256 512; do
    sips -z "$sz" "$sz" "$ICON_SRC" --out "$ICONSET/icon_${sz}x${sz}.png" >/dev/null
    sz2=$((sz * 2))
    sips -z "$sz2" "$sz2" "$ICON_SRC" --out "$ICONSET/icon_${sz}x${sz}@2x.png" >/dev/null
  done
  iconutil -c icns "$ICONSET" -o "$RES_DIR/cviz-studio.icns"
fi

# Stage runtime themes and resources (excluding Python bytecode caches)
cp -R "$REPO_ROOT/themes" "$RES_DIR/themes"
mkdir -p "$RES_DIR/resources"
cp "$REPO_ROOT/resources/style.qss.in" "$RES_DIR/resources/style.qss.in"
cp -R "$REPO_ROOT/resources/icons" "$RES_DIR/resources/icons"
cp -R "$REPO_ROOT/resources/templates" "$RES_DIR/resources/templates"
cp -R "$REPO_ROOT/resources/tracer" "$RES_DIR/resources/tracer"
find "$RES_DIR/resources/tracer" -name "__pycache__" -type d -exec rm -rf {} + 2>/dev/null || true
find "$RES_DIR/resources/tracer" -name "*.pyc" -type f -delete 2>/dev/null || true

# Bundle Qt frameworks, QScintilla dylib, and plugins into Contents/Frameworks & Contents/PlugIns
"$MACDEPLOYQT" "$APP_DIR" -verbose=1

# Verify zero absolute Homebrew or /usr/local LC_LOAD_DYLIB leaks remain in the bundle.
# Rewrite any leftover self LC_ID_DYLIB entries (line 2 of otool -L) before checking imports.
echo "Checking bundled Mach-O install names with otool -L..."
LEAKS=0
while IFS= read -r -d '' bin_file; do
  if [[ "$bin_file" == "$MACOS_DIR/cviz-studio" ]]; then
    deps="$(otool -L "$bin_file" 2>/dev/null | tail -n +2 || true)"
  else
    self_id="$(otool -L "$bin_file" 2>/dev/null | sed -n '2p' | awk '{print $1}' || true)"
    if [[ "$self_id" == /opt/homebrew/* || "$self_id" == /usr/local/* ]]; then
      chmod u+w "$bin_file"
      install_name_tool -id "@rpath/$(basename "$bin_file")" "$bin_file"
    fi
    deps="$(otool -L "$bin_file" 2>/dev/null | tail -n +3 || true)"
  fi
  if printf '%s\n' "$deps" | grep -E '^\s+(/opt/homebrew/|/usr/local/)' >/dev/null; then
    echo "LEAKED DYLIB in $bin_file:" >&2
    printf '%s\n' "$deps" | grep -E '^\s+(/opt/homebrew/|/usr/local/)' >&2
    LEAKS=1
  fi
done < <(find "$CONTENTS" -type f \( -path "$MACOS_DIR/cviz-studio" -o -name "*.dylib" -o -path "*.framework/Versions/*/*" \) -print0)
if [[ "$LEAKS" -ne 0 ]]; then
  echo "Error: found unbundled Homebrew/usr-local dylib references." >&2
  exit 1
fi

# Ad-hoc sign the app bundle (Apple Silicon requires valid signatures to launch binaries).
codesign --force --deep --sign - "$APP_DIR"

# Create compressed .dmg with drag-to-Applications symlink
ln -s /Applications "$WORK_DIR/dmg/Applications"
DMG_PATH="$OUT_DIR/cviz-studio-macos-${ARCH}.dmg"
rm -f "$DMG_PATH"
hdiutil create \
  -volname "CViz Studio" \
  -srcfolder "$WORK_DIR/dmg" \
  -ov \
  -format UDZO \
  "$DMG_PATH"

echo "Created: $DMG_PATH"
