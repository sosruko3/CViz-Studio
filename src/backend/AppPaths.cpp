#include "backend/AppPaths.hpp"
#include "backend/StarterTemplates.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace cviz::AppPaths {

namespace {

bool isValidAssetRoot(const QString& dirPath) {
    if (dirPath.isEmpty()) return false;
    const QDir d(dirPath);
    return d.exists("themes") && d.exists("resources");
}

bool sameCanonicalDir(const QString& a, const QString& b) {
    if (a.isEmpty() || b.isEmpty()) return false;
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    const QString ca = QFileInfo(a).canonicalFilePath();
    const QString cb = QFileInfo(b).canonicalFilePath();
    if (!ca.isEmpty() && !cb.isEmpty()) return ca.compare(cb, cs) == 0;
    const QString na = QDir::cleanPath(QDir(a).absolutePath());
    const QString nb = QDir::cleanPath(QDir(b).absolutePath());
    return na.compare(nb, cs) == 0;
}

bool workspaceHasAnyTarget(const QString& workspaceDir) {
    const QDir dir(workspaceDir);
    if (!dir.exists()) return false;
    if (!dir.entryList({"*.c", "*.cpp", "*.cc", "*.cxx"}, QDir::Files).isEmpty()) {
        return true;
    }
    const QStringList subdirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& sub : subdirs) {
        const QDir sd(dir.filePath(sub));
        if (!sd.entryList({"*.c", "*.cpp", "*.cc", "*.cxx"}, QDir::Files).isEmpty()) {
            return true;
        }
    }
    return false;
}

} // namespace

QString resolveAssetRoot(
    const QString& appDir,
    const QString& envOverride,
    const QString& compiledSourceDir
) {
    if (isValidAssetRoot(envOverride)) {
        return QDir(envOverride).absolutePath();
    }
    if (isValidAssetRoot(appDir)) {
        return QDir(appDir).absolutePath();
    }
    if (!appDir.isEmpty()) {
        // macOS .app bundle layout: <App>.app/Contents/MacOS/../Resources
        const QString macResources = QDir::cleanPath(appDir + "/../Resources");
        if (isValidAssetRoot(macResources)) {
            return QDir(macResources).absolutePath();
        }
        const QString prefixShare = QDir::cleanPath(appDir + "/../share/cviz-studio");
        if (isValidAssetRoot(prefixShare)) {
            return QDir(prefixShare).absolutePath();
        }
    }
#if defined(Q_OS_LINUX)
    const QString fhsShare = QStringLiteral("/usr/share/cviz-studio");
    if (isValidAssetRoot(fhsShare)) {
        return fhsShare;
    }
#endif
    if (isValidAssetRoot(compiledSourceDir)) {
        return QDir(compiledSourceDir).absolutePath();
    }
    if (!compiledSourceDir.isEmpty()) {
        return QDir(compiledSourceDir).absolutePath();
    }
    return QDir(appDir).absolutePath();
}

QString resolveWorkspaceDir(
    const QString& /*appDir*/,
    const QString& assetRoot,
    const QString& cliOverride,
    const QString& envOverride,
    const QString& compiledSourceDir
) {
    if (!cliOverride.trimmed().isEmpty()) {
        return QDir(cliOverride.trimmed()).absolutePath();
    }
    if (!envOverride.trimmed().isEmpty()) {
        return QDir(envOverride.trimmed()).absolutePath();
    }

    // Preserve in-repo workspace during local development runs from the build tree
    if (!compiledSourceDir.isEmpty() && sameCanonicalDir(assetRoot, compiledSourceDir)) {
        const QString devWs = QDir(compiledSourceDir).filePath("workspace");
        const QFileInfo fi(devWs);
        if (fi.exists() && fi.isDir() && fi.isWritable()) {
            return QDir(devWs).absolutePath();
        }
    }

    QString dataBase = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (dataBase.isEmpty()) {
#ifdef Q_OS_WIN
        // Avoid Unix-only "/.local/share" fallback when GenericDataLocation is unexpectedly empty.
        dataBase = qEnvironmentVariable("LOCALAPPDATA");
        if (dataBase.isEmpty()) {
            dataBase = QDir::homePath() + QStringLiteral("/AppData/Local");
        }
#elif defined(Q_OS_MACOS)
        dataBase = QDir::homePath() + QStringLiteral("/Library/Application Support");
#else
        dataBase = QDir::homePath() + QStringLiteral("/.local/share");
#endif
    }
    return QDir::cleanPath(dataBase + "/cviz-studio/workspace");
}

bool seedWorkspaceIfEmpty(const QString& workspaceDir, const QString& templatesDir) {
    if (workspaceDir.isEmpty()) return false;
    QDir().mkpath(workspaceDir);
    if (workspaceHasAnyTarget(workspaceDir)) {
        return false;
    }

    const auto tpls = loadStarterTemplates(templatesDir);
    if (tpls.isEmpty()) return false;

    const StarterTemplate* chosen = nullptr;
    for (const auto& t : tpls) {
        if (t.id == "binary") {
            chosen = &t;
            break;
        }
    }
    if (!chosen) chosen = &tpls.front();

    const QString fileName = (chosen->id == "binary")
                                 ? QStringLiteral("bst_demo.c")
                                 : (QStringLiteral("starter") + (chosen->defaultExt == "proj" ? QStringLiteral(".c") : chosen->defaultExt));
    const QString destPath = QDir(workspaceDir).filePath(fileName);
    QSaveFile sf(destPath);
    if (!sf.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray bytes = chosen->code.toUtf8();
    if (sf.write(bytes) != bytes.size()) {
        sf.cancelWriting();
        return false;
    }
    return sf.commit();
}

} // namespace cviz::AppPaths
