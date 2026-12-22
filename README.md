# CViz Studio

Spatial World Map & Low-Level C/C++20 Data Structures Studio built with C++20, Qt 6, and QScintilla.

> **License:** GPLv3 (aligned with QScintilla for Qt 6). UI icons from [Lucide](https://lucide.dev/) (ISC license; see `resources/icons/ui/LICENSE`).

---

## Linux Support

**Officially supported:** `x86_64` and `ARM64` (`aarch64`) Linux on **Wayland** and **X11**:
- **Ubuntu 24.04 LTS+** / **Debian 12+**
- **Fedora** (current releases)
- **Arch Linux** (and derivatives)

CViz Studio uses **native architecture** disassembly and register inspection (`x86-64` Intel ASM + `rip/rsp/rbp/eflags` on x86-64; `ARM64` ASM + `pc/sp/x29/x30/cpsr` on ARM64).

### Runtime Prerequisites (Required for Both Source Builds & Portable Tarballs)

CViz Studio compiles and step-traces user C/C++ code using your host toolchain on `PATH`:
- A C/C++ compiler: **`clang` / `clang++`** or **`gcc` / `g++`**
- **`gdb`** built with **Python 3 scripting support** (do not use `gdb-minimal`)
- **`llvm-objdump`** or GNU **`objdump`** (`binutils`)

---

## Building from Source on Linux

### 1. Install Dependencies

**Ubuntu 24.04+ / Debian 12+:**
```bash
sudo apt update
sudo apt install -y \
  build-essential cmake ninja-build \
  qt6-base-dev qt6-svg-dev qt6-wayland libqscintilla2-qt6-dev \
  clang llvm gdb
```

**Fedora:**
```bash
sudo dnf install -y \
  gcc-c++ cmake ninja-build \
  qt6-qtbase-devel qt6-qtsvg-devel qt6-qtwayland qscintilla-qt6-devel \
  clang llvm gdb
```

**Arch Linux:**
```bash
sudo pacman -S --needed \
  base-devel cmake ninja \
  qt6-base qt6-svg qt6-wayland qscintilla-qt6 \
  clang llvm gdb
```

### 2. Build & Run

```bash
git clone https://github.com/sosruko3/CViz-Studio.git
cd cviz-studio
./build.sh --release
./build/cviz-studio
```

For fast local development builds with AddressSanitizer + UBSan and tests:
```bash
./build.sh --debug --test
./build-debug/cviz-studio
```

### Optional Prefix Install

```bash
cmake --install build --prefix /usr/local
cviz-studio
```

---

> **Release Note:** Build public release tarballs on **Ubuntu 24.04 LTS** (`glibc 2.39`) so they run across Ubuntu 24.04+, Debian 13+, Fedora, and Arch Linux.

### Workspace & Asset Locations

- **Development checkout runs** (`./build/cviz-studio` or `./build-debug/cviz-studio`) use `<repo>/workspace` directly.
- **Installed or portable tarball runs** store user sketches and `world.json` in **`~/.local/share/cviz-studio/workspace`** (respecting `$XDG_DATA_HOME`), seeding a starter `bst_demo.c` on first run.
- Override the workspace location anytime via `--workspace <dir>` or `CVIZ_WORKSPACE=<dir>`.

---

## Windows Support (MSYS2 UCRT64 & CLANGARM64)

CViz Studio supports **Windows `x86_64`** (via **MSYS2 UCRT64**) and **Windows `ARM64`** (via **MSYS2 CLANGARM64**), reusing the existing `GdbPythonTracer` + `gdb_tracer.py` backend with DWARF-4 debug info (`x86-64` Intel PE/COFF disassembly + Win64 ABI labels on `x86_64`; native `ARM64` disassembly + `aapcs64` registers + LLVM `libc++` STL extraction on `ARM64`).

> **Why MSYS2?** Both `UCRT64` and `CLANGARM64` ship `clang`, Python-enabled `gdb`, `llvm-objdump`, Qt 6, and QScintilla for Qt 6 without requiring an MSVC/CodeView rewrite.

### 1. Prerequisites (MSYS2)

Install [MSYS2](https://www.msys2.org/) and open the matching shell (**MSYS2 UCRT64** on `x86_64`, or **MSYS2 CLANGARM64** on `ARM64`):

**Windows `x86_64` (MSYS2 UCRT64):**
```bash
pacman -Syu
pacman -S --needed \
  mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-toolchain \
  mingw-w64-ucrt-x86_64-clang \
  mingw-w64-ucrt-x86_64-llvm \
  mingw-w64-ucrt-x86_64-gdb \
  mingw-w64-ucrt-x86_64-qt6-base \
  mingw-w64-ucrt-x86_64-qt6-svg \
  mingw-w64-ucrt-x86_64-qscintilla-qt6 \
  mingw-w64-ucrt-x86_64-python
```

**Windows `ARM64` (MSYS2 CLANGARM64):**
```bash
pacman -Syu
pacman -S --needed \
  mingw-w64-clang-aarch64-cmake \
  mingw-w64-clang-aarch64-ninja \
  mingw-w64-clang-aarch64-toolchain \
  mingw-w64-clang-aarch64-clang \
  mingw-w64-clang-aarch64-llvm \
  mingw-w64-clang-aarch64-gdb \
  mingw-w64-clang-aarch64-qt6-base \
  mingw-w64-clang-aarch64-qt6-svg \
  mingw-w64-clang-aarch64-qscintilla-qt6 \
  mingw-w64-clang-aarch64-python
```

### 2. Building from Source

From the **MSYS2 UCRT64** shell:
```bash
git clone https://github.com/sosruko3/CViz-Studio.git
cd cviz-studio
./build.sh --release
./build/cviz-studio.exe
```

To build and run tests in debug mode (sanitizers are Linux/Unix-only under MinGW):
```bash
./build.sh --debug --no-sanitizers --test
```

To build the runtime-only portable `.zip` (`dist/cviz-studio-windows-x86_64.zip` or `dist/cviz-studio-windows-arm64.zip`):
```bash
bash ./scripts/package-windows-portable.sh
```

### 3. Portable `.zip` Runtime Requirements

The release archive (`cviz-studio-windows-x86_64.zip` / `cviz-studio-windows-arm64.zip`) bundles `cviz-studio.exe`, Qt 6 / QScintilla / MinGW runtime DLLs (pure CPU rasterization — no OpenGL dependency), and read-only assets. It does **not** bundle a compiler or debugger toolchain.

To compile and step-trace user C/C++ code from the extracted `.zip`:
1. Ensure MSYS2's **`clang`/`clang++`** (or `gcc`/`g++`), **`gdb`** (Python-enabled), and **`llvm-objdump`** (or `objdump`) are installed in your matching environment (`UCRT64` or `CLANGARM64`).
2. Add **`C:\msys64\ucrt64\bin`** (on `x86_64`) or **`C:\msys64\clangarm64\bin`** (on `ARM64`) to your Windows `PATH` (User or System environment variables), then launch `cviz-studio.exe`.

> **CLI Note:** `cviz-studio.exe` is built as a GUI subsystem binary (`WIN32_EXECUTABLE ON`) so double-clicking does not pop up a console window. Redirect stdout (e.g., `cviz-studio.exe --help > out.txt`) if inspecting CLI output from `cmd.exe` or PowerShell.

### 4. Windows Settings & Workspace Locations

- **Settings (INI, zero Registry keys):** `%APPDATA%\cviz-studio\cviz-studio.ini`
- **Workspace (portable / extracted runs):** `%LOCALAPPDATA%\cviz-studio\workspace` (override anytime via `--workspace <dir>` or `CVIZ_WORKSPACE=<dir>`)

---

## macOS Support (Apple Silicon / ARM64)

CViz Studio targets **Apple Silicon Macs (`arm64`)** natively with **no Rosetta 2 required**, using the **`LldbPythonTracer`** backend (`lldb` Python API), Apple Clang with `.dSYM` disassembly, Mach-O `_symbol` handling, and native ARM64 (`aapcs64`) registers + LLVM `libc++` STL extraction.

### 1. Prerequisites

1. Install Xcode Command Line Tools (provides `clang`, `clang++`, `lldb` with Python scripting, and `objdump`):
   ```bash
   xcode-select --install
   ```
2. Install build & Qt 6 dependencies via [Homebrew](https://brew.sh/):
   ```bash
   brew install cmake ninja qtbase qtsvg qscintilla2
   ```

### 2. Building from Source

```bash
git clone https://github.com/sosruko3/CViz-Studio.git
cd CViz-Studio
CMAKE_PREFIX_PATH="$(brew --prefix qtbase);$(brew --prefix qtsvg);$(brew --prefix qscintilla2)" \
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target cviz-studio -j"$(sysctl -n hw.ncpu)"
./build/cviz-studio
```

To create a standalone `.dmg` bundle (`dist/cviz-studio-macos-arm64.dmg`):
```bash
./scripts/package-macos-dmg.sh --binary build/cviz-studio
```

### 3. First-Launch Gatekeeper Note (`.dmg` Releases)

Release `.dmg` builds are **ad-hoc signed** (`codesign --sign -`, not notarized with a paid Apple Developer ID). On first launch, macOS Gatekeeper may block the app until you allow it:
- **GUI:** Right-click **`CViz Studio.app`** in `/Applications` → **Open** → confirm **Open**.
- **Terminal:**
  ```bash
  xattr -cr "/Applications/CViz Studio.app"
  ```

### 4. macOS Settings & Workspace Locations

- **Settings (INI):** `~/.config/cviz-studio/cviz-studio.ini` (human-editable `QSettings::IniFormat`)
- **Workspace (`.app` / installed runs):** `~/Library/Application Support/cviz-studio/workspace` (override anytime via `--workspace <dir>` or `CVIZ_WORKSPACE=<dir>`)
