#pragma once

#include <QString>

namespace cviz::AppPaths {

/**
 * Resolves the read-only asset root directory containing `themes/` and `resources/`.
 *
 * Precedence:
 *   1. Explicit override (`envOverride`, e.g. CVIZ_ASSET_DIR)
 *   2. `<appDir>` (portable bundle layout)
 *   3. `<appDir>/../share/cviz-studio` (standard CMake prefix install, e.g. /usr/local or /usr)
 *   4. `/usr/share/cviz-studio` (Linux FHS system install)
 *   5. `compiledSourceDir` (in-tree development fallback)
 */
QString resolveAssetRoot(
    const QString& appDir,
    const QString& envOverride = {},
    const QString& compiledSourceDir = {}
);

/**
 * Resolves the writable user workspace directory for C/C++ sketches and `world.json`.
 *
 * Precedence:
 *   1. Explicit CLI override (`--workspace <dir>`)
 *   2. Explicit env override (`CVIZ_WORKSPACE`)
 *   3. `<compiledSourceDir>/workspace` when running directly from a writable dev checkout
 *   4. XDG / platform user data directory (`~/.local/share/cviz-studio/workspace` on Linux)
 */
QString resolveWorkspaceDir(
    const QString& appDir,
    const QString& assetRoot,
    const QString& cliOverride = {},
    const QString& envOverride = {},
    const QString& compiledSourceDir = {}
);

/**
 * Ensures `workspaceDir` exists and, if it contains no C/C++ targets yet,
 * seeds an initial starter file (`bst_demo.c`) from `templatesDir`.
 * Returns true if a starter file was created.
 */
bool seedWorkspaceIfEmpty(const QString& workspaceDir, const QString& templatesDir);

} // namespace cviz::AppPaths
