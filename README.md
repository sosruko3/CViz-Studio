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
git clone <repo-url> cviz-studio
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
