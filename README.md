# CViz Studio

![CI](https://github.com/sosruko3/CViz-Studio/actions/workflows/ci.yml/badge.svg)
![License: GPLv3](https://img.shields.io/badge/License-GPLv3-blue.svg)

A C/C++20 data structures visualizer and low-level debugger built with Qt 6 and QScintilla. Code runs natively under GDB or LLDB and renders live heap graphs, memory layouts, registers, and assembly on a zoomable 2D canvas.

## Features

- Infinite pan/zoom world map where each C/C++ file or multi-file project lives as an interactive island, with a minimap, auto-placement, and starter templates.
- Live pointer graphs and layouts for linked lists, trees, graphs, arrays, 2D grids, stacks, queues, hash tables, struct arrays, and C++ STL containers (`std::vector`, `std::string`, `std::array`, smart pointers), with optional `@viz` inline comments.
- Step-by-step and chapter-segmented timeline replay with scrubbing, `SIGSEGV`/crash markers, heap lifecycle tracking, and pointer-rewiring highlights.
- Call stack, native `x86-64` / `ARM64` registers, `-O0` vs `-O2` disassembly mapped to source lines, DWARF struct padding X-Ray, and live `malloc`/`new` leak tracking.
- Built-in QScintilla code editor with compile diagnostics, find/replace, JSON themes, trackpad gestures, and keyboard shortcuts.

## Install

Grab a release archive from [Releases](https://github.com/sosruko3/CViz-Studio/releases). Release builds bundle Qt 6 and QScintilla and use your host compiler and debugger on `PATH`.

| OS | Arch | Archive | Host Toolchain |
| --- | --- | --- | --- |
| ![Linux](https://img.shields.io/badge/Linux-FCC624?style=flat-square&logo=linux&logoColor=black) | `x86_64`, `ARM64` | `.tar.gz` | `clang`/`gcc`, `gdb` (Python 3), `objdump` |
| ![Windows](https://img.shields.io/badge/Windows-0078D4?style=flat-square&logo=data:image/svg%2Bxml;base64,PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0id2hpdGUiPjxyZWN0IHg9IjEiIHk9IjEiIHdpZHRoPSIxMCIgaGVpZ2h0PSIxMCIvPjxyZWN0IHg9IjEzIiB5PSIxIiB3aWR0aD0iMTAiIGhlaWdodD0iMTAiLz48cmVjdCB4PSIxIiB5PSIxMyIgd2lkdGg9IjEwIiBoZWlnaHQ9IjEwIi8+PHJlY3QgeD0iMTMiIHk9IjEzIiB3aWR0aD0iMTAiIGhlaWdodD0iMTAiLz48L3N2Zz4%3D) | `x86_64`, `ARM64` | `.zip` | [MSYS2](https://www.msys2.org/) `UCRT64` / `CLANGARM64` |
| ![macOS](https://img.shields.io/badge/macOS-000000?style=flat-square&logo=apple&logoColor=white) | `ARM64` | `.dmg` | `xcode-select --install` |

On **Linux**, extract and run `./cviz-studio` (make sure full `gdb` is installed, not `gdb-minimal`).

On **Windows**, extract and run `cviz-studio.exe`. In [MSYS2](https://www.msys2.org/), install `pacman -S --needed mingw-w64-ucrt-x86_64-{clang,llvm,gdb,python}` (or `mingw-w64-clang-aarch64-{clang,llvm,gdb,python}` on ARM64) and add `C:\msys64\ucrt64\bin` (or `C:\msys64\clangarm64\bin`) to `PATH`.

On **macOS**, run `xcode-select --install` and drag `CViz Studio.app` to `/Applications`. Releases are ad-hoc signed, so on first launch right-click and choose Open, or run `xattr -cr "/Applications/CViz Studio.app"`.

<details>
<summary>Settings & workspace paths</summary>

| OS | Settings | Default Workspace |
| --- | --- | --- |
| Linux | `~/.config/cviz-studio/cviz-studio.conf` | `~/.local/share/cviz-studio/workspace` |
| Windows | `%APPDATA%\cviz-studio\cviz-studio.ini` | `%LOCALAPPDATA%\cviz-studio\workspace` |
| macOS | `~/.config/cviz-studio/cviz-studio.ini` | `~/Library/Application Support/cviz-studio/workspace` |

Override the workspace anytime with `--workspace <dir>` or `CVIZ_WORKSPACE=<dir>`.

</details>

## Build from source

<details>
<summary>Linux (Ubuntu/Debian, Fedora, Arch)</summary>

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
<summary>Windows (MSYS2 UCRT64 / CLANGARM64)</summary>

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
<summary>macOS (Apple Silicon)</summary>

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

---

Licensed under [GPLv3](LICENSE). UI icons from [Lucide](https://lucide.dev/) (ISC, see `resources/icons/ui/LICENSE`) and syntax parsing via [Tree-sitter](https://tree-sitter.github.io/) (MIT, see `third_party/tree-sitter/`).
