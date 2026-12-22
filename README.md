# CViz Studio

![CI](https://github.com/sosruko3/CViz-Studio/actions/workflows/ci.yml/badge.svg)
![License: GPLv3](https://img.shields.io/badge/License-GPLv3-blue.svg)

Spatial world map and low-level C/C++20 data structures visualizer built with C++20, Qt 6, and QScintilla.

## Supported Platforms

| OS | Arch | Download | Host Toolchain (on `PATH`) |
| --- | --- | --- | --- |
| ![Linux](https://img.shields.io/badge/Linux-FCC624?style=flat-square&logo=linux&logoColor=black) | `x86_64`, `ARM64` | `.tar.gz` | `clang`/`gcc`, `gdb` (Python 3), `llvm-objdump`/`objdump` |
| ![Windows](https://img.shields.io/badge/Windows-0078D4?style=flat-square&logo=data:image/svg%2Bxml;base64,PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0id2hpdGUiPjxyZWN0IHg9IjEiIHk9IjEiIHdpZHRoPSIxMCIgaGVpZ2h0PSIxMCIvPjxyZWN0IHg9IjEzIiB5PSIxIiB3aWR0aD0iMTAiIGhlaWdodD0iMTAiLz48cmVjdCB4PSIxIiB5PSIxMyIgd2lkdGg9IjEwIiBoZWlnaHQ9IjEwIi8+PHJlY3QgeD0iMTMiIHk9IjEzIiB3aWR0aD0iMTAiIGhlaWdodD0iMTAiLz48L3N2Zz4%3D) | `x86_64`, `ARM64` | `.zip` | [MSYS2](https://www.msys2.org/) `UCRT64` / `CLANGARM64` (`clang`, `gdb`, `llvm-objdump`) |
| ![macOS](https://img.shields.io/badge/macOS-000000?style=flat-square&logo=apple&logoColor=white) | `ARM64` | `.dmg` | Xcode Command Line Tools (`clang`, `lldb`, `objdump`) |

## Installation

Grab the archive for your OS and architecture from [Releases](https://github.com/sosruko3/CViz-Studio/releases):

- **Linux (`.tar.gz`):** Extract and run `./cviz-studio`. Make sure `clang`/`gcc`, `gdb` (not `gdb-minimal`), and `llvm-objdump`/`objdump` are installed.
- **Windows (`.zip`):** Extract and run `cviz-studio.exe`. Install [MSYS2](https://www.msys2.org/), run `pacman -S --needed mingw-w64-ucrt-x86_64-{clang,llvm,gdb,python}` (`UCRT64`) or `mingw-w64-clang-aarch64-{clang,llvm,gdb,python}` (`CLANGARM64`), and add `C:\msys64\ucrt64\bin` or `C:\msys64\clangarm64\bin` to `PATH`.
- **macOS (`.dmg`):** Run `xcode-select --install`, drag **CViz Studio.app** to `/Applications`. First launch on ad-hoc builds: Right-Click → **Open**, or run `xattr -cr "/Applications/CViz Studio.app"`.

## Settings & Workspace

| OS | Settings (INI) | Default Workspace |
| --- | --- | --- |
| Linux | `~/.config/cviz-studio/cviz-studio.conf` | `~/.local/share/cviz-studio/workspace` |
| Windows | `%APPDATA%\cviz-studio\cviz-studio.ini` | `%LOCALAPPDATA%\cviz-studio\workspace` |
| macOS | `~/.config/cviz-studio/cviz-studio.ini` | `~/Library/Application Support/cviz-studio/workspace` |

Override the workspace directory anytime with `--workspace <dir>` or `CVIZ_WORKSPACE=<dir>`.

## Building from Source

<details>
<summary><b>Linux</b> (Ubuntu 24.04+ / Debian 12+, Fedora, Arch)</summary>

```bash
# Ubuntu / Debian
sudo apt update && sudo apt install -y build-essential cmake ninja-build qt6-base-dev qt6-svg-dev qt6-wayland libqscintilla2-qt6-dev clang llvm gdb

# Fedora
sudo dnf install -y gcc-c++ cmake ninja-build qt6-qtbase-devel qt6-qtsvg-devel qt6-qtwayland qscintilla-qt6-devel clang llvm gdb

# Arch
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-svg qt6-wayland qscintilla-qt6 clang llvm gdb
```

```bash
git clone https://github.com/sosruko3/CViz-Studio.git && cd CViz-Studio
./build.sh --release && ./build/cviz-studio
```

Debug + tests: `./build.sh --debug --test` · Install: `cmake --install build --prefix /usr/local`
</details>

<details>
<summary><b>Windows</b> (MSYS2 UCRT64 / CLANGARM64)</summary>

```bash
# UCRT64 (x86_64)
pacman -Syu && pacman -S --needed mingw-w64-ucrt-x86_64-{cmake,ninja,toolchain,clang,llvm,gdb,qt6-base,qt6-svg,qscintilla-qt6,python}

# CLANGARM64 (ARM64)
pacman -Syu && pacman -S --needed mingw-w64-clang-aarch64-{cmake,ninja,toolchain,clang,llvm,gdb,qt6-base,qt6-svg,qscintilla-qt6,python}
```

```bash
git clone https://github.com/sosruko3/CViz-Studio.git && cd CViz-Studio
./build.sh --release && ./build/cviz-studio.exe
```

Debug + tests: `./build.sh --debug --no-sanitizers --test` · Package: `bash ./scripts/package-windows-portable.sh`
</details>

<details>
<summary><b>macOS</b> (Apple Silicon)</summary>

```bash
xcode-select --install
brew install cmake ninja qtbase qtsvg qscintilla2
```

```bash
git clone https://github.com/sosruko3/CViz-Studio.git && cd CViz-Studio
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix)"
cmake --build build --target cviz-studio -j"$(sysctl -n hw.ncpu)" && ./build/cviz-studio
```

Package: `./scripts/package-macos-dmg.sh --binary build/cviz-studio`
</details>

## License

GPLv3 — see [LICENSE](LICENSE). UI icons from [Lucide](https://lucide.dev/) (ISC, see `resources/icons/ui/LICENSE`).
