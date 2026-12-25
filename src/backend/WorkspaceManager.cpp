#include "backend/WorkspaceManager.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

namespace cviz {

namespace {

bool isWindowsReservedDeviceName(const QString& name) {
    QString stem = name.section('.', 0, 0).trimmed();
    while (stem.endsWith('.') || stem.endsWith(' ')) stem.chop(1);
    const QString upper = stem.toUpper();
    if (upper == QStringLiteral("CON") || upper == QStringLiteral("PRN") ||
        upper == QStringLiteral("AUX") || upper == QStringLiteral("NUL")) {
        return true;
    }
    return upper.size() == 4 &&
           (upper.startsWith(QStringLiteral("COM")) || upper.startsWith(QStringLiteral("LPT"))) &&
           upper[3] >= QLatin1Char('1') && upper[3] <= QLatin1Char('9');
}

bool containsForbiddenNameChar(const QString& name) {
    for (const QChar ch : name) {
        const ushort u = ch.unicode();
        if (u < 0x20 || ch == '/' || ch == '\\' || ch == '<' || ch == '>' ||
            ch == ':' || ch == '"' || ch == '|' || ch == '?' || ch == '*') {
            return true;
        }
    }
    return false;
}

// Normalize hash map keys so case differences on Windows don't trigger spurious external-edit alerts.
QString hashKeyFor(const QString& path) {
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
    return clean.toLower();
#else
    return clean;
#endif
}

} // namespace

WorkspaceManager::WorkspaceManager(QString workspaceDir, QString templatesDir, QObject* parent)
    : QObject(parent)
    , workspaceDir_(QDir(workspaceDir).absolutePath())
    , templatesDir_(templatesDir.isEmpty() ? QString{} : QDir(templatesDir).absolutePath()) {
    QDir().mkpath(workspaceDir_);
    cachedTargets_ = listTargets();

    watcher_.addPath(workspaceDir_);
    debounceTimer_.setSingleShot(true);
    debounceTimer_.setInterval(120);

    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, &WorkspaceManager::onDirectoryChanged);
    connect(&debounceTimer_, &QTimer::timeout, this, &WorkspaceManager::onDebounceTimeout);
}

QByteArray WorkspaceManager::sha256(const QByteArray& bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

bool WorkspaceManager::isSourceFileExt(const QString& extLower) {
    return extLower == QLatin1String("c") || extLower == QLatin1String("cpp") ||
           extLower == QLatin1String("cc") || extLower == QLatin1String("cxx");
}

bool WorkspaceManager::isHeaderFileExt(const QString& extLower) {
    return extLower == QLatin1String("h") || extLower == QLatin1String("hpp");
}

bool WorkspaceManager::isProjectFolder(const QString& targetPath) const {
    return QFileInfo(targetPath).isDir();
}

QString WorkspaceManager::displayName(const QString& targetPath) const {
    const QFileInfo fi(targetPath);
    if (fi.isDir()) return fi.fileName() + "/ (project)";
    return fi.fileName();
}

QStringList WorkspaceManager::listTargets() const {
    QDir dir(workspaceDir_);
    QStringList out;

    // 1. Multi-file project subfolders containing at least one .c/.cpp source
    const QStringList subdirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString& sub : subdirs) {
        const QString subPath = dir.filePath(sub);
        QDir sd(subPath);
        if (!sd.entryList({"*.c", "*.cpp", "*.cc", "*.cxx"}, QDir::Files).isEmpty()) {
            out.push_back(subPath);
        }
    }

    // 2. Top-level standalone .c / .cpp files
    const QStringList files = dir.entryList({"*.c", "*.cpp", "*.cc", "*.cxx"}, QDir::Files, QDir::Name);
    for (const QString& name : files) {
        out.push_back(dir.filePath(name));
    }
    return out;
}

QStringList WorkspaceManager::targetSourceFiles(const QString& targetPath) const {
    QFileInfo fi(targetPath);
    if (!fi.exists()) return {};
    if (!fi.isDir()) return {fi.absoluteFilePath()};

    QDir dir(targetPath);
    QStringList out;
    const QStringList files = dir.entryList(
        {"*.c", "*.cpp", "*.cc", "*.cxx", "*.h", "*.hpp"},
        QDir::Files,
        QDir::Name
    );
    // Place main.c / main.cpp first if present
    QString mainFile;
    for (const QString& f : files) {
        const QString abs = dir.filePath(f);
        const QString lowerName = f.toLower();
        if (QFileInfo(f).baseName().toLower() == "main" &&
            (lowerName.endsWith(".c") || lowerName.endsWith(".cpp") || lowerName.endsWith(".cc"))) {
            mainFile = abs;
        } else {
            out.push_back(abs);
        }
    }
    if (!mainFile.isEmpty()) out.prepend(mainFile);
    return out;
}

QVector<StarterTemplate> WorkspaceManager::starterTemplates() const {
    return loadStarterTemplates(templatesDir_);
}

void WorkspaceManager::refreshWatchedPaths() {
    if (!watchedProjectDir_.isEmpty()) {
        watcher_.removePath(watchedProjectDir_);
        watchedProjectDir_.clear();
    }
    if (!activeTarget_.isEmpty() && QFileInfo(activeTarget_).isDir()) {
        watchedProjectDir_ = activeTarget_;
        watcher_.addPath(watchedProjectDir_);
    }
}

bool WorkspaceManager::setActiveTarget(const QString& absPath) {
    const QString clean = QFileInfo(absPath).absoluteFilePath();
    if (!QFileInfo::exists(clean)) return false;
    activeTarget_ = clean;
    knownHashes_.clear();
    for (const QString& sf : targetSourceFiles(clean)) {
        markCleanReload(sf);
    }
    refreshWatchedPaths();
    return true;
}

void WorkspaceManager::markCleanReload(const QString& absPath) {
    QFile f(absPath);
    if (f.open(QIODevice::ReadOnly)) {
        knownHashes_[hashKeyFor(absPath)] = sha256(f.readAll());
    }
}

QString WorkspaceManager::readFileContent(const QString& absPath) const {
    QFile f(absPath);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll());
}

bool WorkspaceManager::saveFileAtomic(const QString& absPath, const QString& content, QString* errorOut) {
    const QString clean = QFileInfo(absPath).absoluteFilePath();
    const QByteArray bytes = content.toUtf8();
    knownHashes_[hashKeyFor(clean)] = sha256(bytes);

    QSaveFile sf(clean);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    if (sf.write(bytes) != bytes.size()) {
        sf.cancelWriting();
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    if (!sf.commit()) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    return true;
}

bool WorkspaceManager::validateTargetName(
    const QString& rawName,
    bool isFolder,
    const QString& fallbackExt,
    QString* normalizedOut,
    QString* errorOut
) {
    QString name = rawName.trimmed();
    if (name.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Name cannot be empty");
        return false;
    }
    if (containsForbiddenNameChar(name)) {
        if (errorOut) *errorOut = QStringLiteral("Contains invalid filename characters");
        return false;
    }
    if (name == QLatin1String(".") || name == QLatin1String("..") || name.startsWith('.')) {
        if (errorOut) *errorOut = QStringLiteral("Name cannot start with '.'");
        return false;
    }
    if (name.endsWith('.')) {
        if (errorOut) *errorOut = QStringLiteral("Name cannot end with '.'");
        return false;
    }
    if (isWindowsReservedDeviceName(name)) {
        if (errorOut) *errorOut = QStringLiteral("Reserved OS device name");
        return false;
    }

    if (!isFolder) {
        const qsizetype dotIdx = name.lastIndexOf('.');
        if (dotIdx < 0) {
            if (!fallbackExt.isEmpty()) {
                name += fallbackExt.startsWith('.') ? fallbackExt : (QStringLiteral(".") + fallbackExt);
            } else {
                if (errorOut) *errorOut = QStringLiteral("Use .c, .cpp, .cc, or .cxx");
                return false;
            }
        } else {
            const QString stem = name.left(dotIdx);
            const QString ext = name.mid(dotIdx + 1).toLower();
            if (stem.isEmpty()) {
                if (errorOut) *errorOut = QStringLiteral("Filename cannot be empty");
                return false;
            }
            if (!isSourceFileExt(ext)) {
                if (errorOut) *errorOut = QStringLiteral("Use .c, .cpp, .cc, or .cxx");
                return false;
            }
        }
    }

    if (normalizedOut) *normalizedOut = name;
    return true;
}

bool WorkspaceManager::validateProjectFileName(
    const QString& rawName,
    const QString& fallbackExt,
    QString* normalizedOut,
    QString* errorOut
) {
    QString name = rawName.trimmed();
    if (name.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Name cannot be empty");
        return false;
    }
    if (containsForbiddenNameChar(name)) {
        if (errorOut) *errorOut = QStringLiteral("Contains invalid filename characters");
        return false;
    }
    if (name == QLatin1String(".") || name == QLatin1String("..") || name.startsWith('.')) {
        if (errorOut) *errorOut = QStringLiteral("Name cannot start with '.'");
        return false;
    }
    if (name.endsWith('.')) {
        if (errorOut) *errorOut = QStringLiteral("Name cannot end with '.'");
        return false;
    }
    if (isWindowsReservedDeviceName(name)) {
        if (errorOut) *errorOut = QStringLiteral("Reserved OS device name");
        return false;
    }

    const qsizetype dotIdx = name.lastIndexOf('.');
    if (dotIdx < 0) {
        if (!fallbackExt.isEmpty()) {
            name += fallbackExt.startsWith('.') ? fallbackExt : (QStringLiteral(".") + fallbackExt);
        } else {
            if (errorOut) *errorOut = QStringLiteral("Include extension (.c, .cpp, .h, .hpp)");
            return false;
        }
    } else {
        const QString stem = name.left(dotIdx);
        const QString ext = name.mid(dotIdx + 1).toLower();
        if (stem.isEmpty()) {
            if (errorOut) *errorOut = QStringLiteral("Filename cannot be empty");
            return false;
        }
        if (!isSourceFileExt(ext) && !isHeaderFileExt(ext)) {
            if (errorOut) *errorOut = QStringLiteral("Use .c, .cpp, .cc, .cxx, .h, or .hpp");
            return false;
        }
    }

    if (normalizedOut) *normalizedOut = name;
    return true;
}

bool WorkspaceManager::isDirectChildOf(const QString& parentDir, const QString& childPath) const {
    const QString cleanParent = QDir::cleanPath(QFileInfo(parentDir).absoluteFilePath());
    const QString cleanChild = QDir::cleanPath(QFileInfo(childPath).absoluteFilePath());
    const QString childParent = QDir::cleanPath(QFileInfo(cleanChild).absolutePath());
    return !cleanParent.isEmpty() && hashKeyFor(childParent) == hashKeyFor(cleanParent);
}

bool WorkspaceManager::entryExistsCaseInsensitive(
    const QString& dirPath,
    const QString& fileName,
    const QString& ignorePath
) const {
    const QDir dir(dirPath);
    const QString cleanIgnore = ignorePath.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(ignorePath).absoluteFilePath());
    const QStringList entries = dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QString& entry : entries) {
        if (entry.compare(fileName, Qt::CaseInsensitive) == 0) {
            const QString absEntry = QDir::cleanPath(dir.filePath(entry));
            if (!cleanIgnore.isEmpty() && absEntry == cleanIgnore) {
                continue;
            }
            return true;
        }
    }
    return false;
}

int WorkspaceManager::compilableSourceCount(const QString& projectDir) const {
    const QDir dir(projectDir);
    return static_cast<int>(dir.entryList({"*.c", "*.cpp", "*.cc", "*.cxx"}, QDir::Files).size());
}

bool WorkspaceManager::renamePathCrossPlatform(const QString& oldPath, const QString& newPath, QString* errorOut) {
    const QString cleanOld = QDir::cleanPath(QFileInfo(oldPath).absoluteFilePath());
    const QString cleanNew = QDir::cleanPath(QFileInfo(newPath).absoluteFilePath());
    if (cleanOld == cleanNew) return true;

    const bool caseOnly = (cleanOld.compare(cleanNew, Qt::CaseInsensitive) == 0);
    if (!caseOnly && QFileInfo::exists(cleanNew)) {
        if (errorOut) *errorOut = QFileInfo(cleanNew).fileName() + QStringLiteral(" already exists");
        return false;
    }

    QDir fs;
    if (caseOnly) {
        // Case-insensitive filesystems (Windows/macOS) reject direct Foo.c -> foo.c renames;
        // hop through a unique sibling temp path and roll back on failure.
        const QDir parentDir(QFileInfo(cleanOld).absolutePath());
        QString tmpPath;
        for (int attempt = 0; attempt < 64; ++attempt) {
            const QString cand = parentDir.filePath(QStringLiteral(".cviz_tmp_rename_%1").arg(attempt));
            if (!QFileInfo::exists(cand)) {
                tmpPath = cand;
                break;
            }
        }
        if (tmpPath.isEmpty() || !fs.rename(cleanOld, tmpPath)) {
            if (errorOut) *errorOut = QStringLiteral("Could not rename on disk");
            return false;
        }
        if (!fs.rename(tmpPath, cleanNew)) {
            fs.rename(tmpPath, cleanOld);
            if (errorOut) *errorOut = QStringLiteral("Could not complete case rename");
            return false;
        }
        return true;
    }

    if (!fs.rename(cleanOld, cleanNew)) {
        if (errorOut) *errorOut = QStringLiteral("Could not rename on disk");
        return false;
    }
    return true;
}

bool WorkspaceManager::validateTargetRename(
    const QString& oldTargetPath,
    const QString& newRawName,
    QString* newTargetPathOut,
    QString* errorOut
) const {
    const QString cleanOld = QDir::cleanPath(QFileInfo(oldTargetPath).absoluteFilePath());
    if (!QFileInfo::exists(cleanOld) || !isDirectChildOf(workspaceDir_, cleanOld)) {
        if (errorOut) *errorOut = QStringLiteral("Target is outside workspace");
        return false;
    }
    const bool isFolder = QFileInfo(cleanOld).isDir();
    const QString oldExt = isFolder ? QString() : QFileInfo(cleanOld).suffix();

    QString normalized;
    if (!validateTargetName(newRawName, isFolder, oldExt, &normalized, errorOut)) {
        return false;
    }
    if (entryExistsCaseInsensitive(workspaceDir_, normalized, cleanOld)) {
        if (errorOut) *errorOut = normalized + QStringLiteral(" already exists");
        return false;
    }
    if (newTargetPathOut) {
        *newTargetPathOut = QDir::cleanPath(QDir(workspaceDir_).filePath(normalized));
    }
    return true;
}

bool WorkspaceManager::validateProjectFileRename(
    const QString& projectDir,
    const QString& oldFilePath,
    const QString& newRawName,
    QString* newFilePathOut,
    QString* errorOut
) const {
    const QString cleanProj = QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());
    const QString cleanOld = QDir::cleanPath(QFileInfo(oldFilePath).absoluteFilePath());
    if (!QFileInfo(cleanProj).isDir() || !isDirectChildOf(workspaceDir_, cleanProj) ||
        !QFileInfo::exists(cleanOld) || !isDirectChildOf(cleanProj, cleanOld)) {
        if (errorOut) *errorOut = QStringLiteral("File is outside project folder");
        return false;
    }

    const QString oldExt = QFileInfo(cleanOld).suffix().toLower();
    QString normalized;
    if (!validateProjectFileName(newRawName, oldExt, &normalized, errorOut)) {
        return false;
    }

    const QString newExt = QFileInfo(normalized).suffix().toLower();
    if (isSourceFileExt(oldExt) && !isSourceFileExt(newExt) && compilableSourceCount(cleanProj) <= 1) {
        if (errorOut) *errorOut = QStringLiteral("Project needs at least one .c/.cpp file");
        return false;
    }
    if (entryExistsCaseInsensitive(cleanProj, normalized, cleanOld)) {
        if (errorOut) *errorOut = normalized + QStringLiteral(" already exists");
        return false;
    }
    if (newFilePathOut) {
        *newFilePathOut = QDir::cleanPath(QDir(cleanProj).filePath(normalized));
    }
    return true;
}

bool WorkspaceManager::validateNewProjectFile(
    const QString& projectDir,
    const QString& rawName,
    QString* newFilePathOut,
    QString* errorOut
) const {
    const QString cleanProj = QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());
    if (!QFileInfo(cleanProj).isDir() || !isDirectChildOf(workspaceDir_, cleanProj)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid project folder");
        return false;
    }

    QString normalized;
    if (!validateProjectFileName(rawName, QString(), &normalized, errorOut)) {
        return false;
    }
    if (entryExistsCaseInsensitive(cleanProj, normalized)) {
        if (errorOut) *errorOut = normalized + QStringLiteral(" already exists");
        return false;
    }
    if (newFilePathOut) {
        *newFilePathOut = QDir::cleanPath(QDir(cleanProj).filePath(normalized));
    }
    return true;
}

bool WorkspaceManager::canDeleteProjectFile(const QString& projectDir, const QString& filePath) const {
    const QString cleanProj = QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());
    const QString cleanFile = QDir::cleanPath(QFileInfo(filePath).absoluteFilePath());
    if (!QFileInfo(cleanProj).isDir() || !isDirectChildOf(cleanProj, cleanFile)) {
        return false;
    }
    const QString ext = QFileInfo(cleanFile).suffix().toLower();
    if (isSourceFileExt(ext) && compilableSourceCount(cleanProj) <= 1) {
        return false;
    }
    return true;
}

bool WorkspaceManager::renameTarget(
    const QString& oldTargetPath,
    const QString& newRawName,
    QString* newTargetPathOut,
    QString* errorOut
) {
    const QString cleanOld = QDir::cleanPath(QFileInfo(oldTargetPath).absoluteFilePath());
    QString cleanNew;
    if (!validateTargetRename(cleanOld, newRawName, &cleanNew, errorOut)) {
        return false;
    }
    if (cleanOld == cleanNew) {
        if (newTargetPathOut) *newTargetPathOut = cleanOld;
        return true;
    }

    const bool isFolder = QFileInfo(cleanOld).isDir();
    const bool wasActive = !activeTarget_.isEmpty() && hashKeyFor(activeTarget_) == hashKeyFor(cleanOld);

    // Release any directory watch handle before renaming on Windows to avoid ERROR_SHARING_VIOLATION.
    debounceTimer_.stop();
    if (isFolder && !watchedProjectDir_.isEmpty() && hashKeyFor(watchedProjectDir_) == hashKeyFor(cleanOld)) {
        watcher_.removePath(watchedProjectDir_);
        watchedProjectDir_.clear();
    }

    if (!renamePathCrossPlatform(cleanOld, cleanNew, errorOut)) {
        refreshWatchedPaths();
        return false;
    }

    if (wasActive) {
        activeTarget_ = cleanNew;
    }

    // Migrate known file hashes so queued QFileSystemWatcher events never trigger false external edits.
    if (isFolder) {
        const QString oldPrefix = hashKeyFor(cleanOld) + QLatin1Char('/');
        QMap<QString, QByteArray> nextHashes;
        for (auto it = knownHashes_.cbegin(); it != knownHashes_.cend(); ++it) {
            if (!it.key().startsWith(oldPrefix)) {
                nextHashes.insert(it.key(), it.value());
            }
        }
        knownHashes_ = std::move(nextHashes);
        for (const QString& sf : targetSourceFiles(cleanNew)) {
            markCleanReload(sf);
        }
    } else {
        const QString oldKey = hashKeyFor(cleanOld);
        if (knownHashes_.contains(oldKey)) {
            const QByteArray h = knownHashes_.take(oldKey);
            knownHashes_.insert(hashKeyFor(cleanNew), h);
        } else {
            markCleanReload(cleanNew);
        }
    }

    refreshWatchedPaths();
    cachedTargets_ = listTargets();
    emit targetsListChanged(cachedTargets_);
    if (newTargetPathOut) *newTargetPathOut = cleanNew;
    return true;
}

bool WorkspaceManager::deleteTarget(const QString& targetPath, QString* errorOut) {
    const QString cleanTarget = QDir::cleanPath(QFileInfo(targetPath).absoluteFilePath());
    if (!QFileInfo::exists(cleanTarget) || !isDirectChildOf(workspaceDir_, cleanTarget)) {
        if (errorOut) *errorOut = QStringLiteral("Target is outside workspace");
        return false;
    }

    const bool isFolder = QFileInfo(cleanTarget).isDir();
    debounceTimer_.stop();
    if (isFolder && !watchedProjectDir_.isEmpty() && hashKeyFor(watchedProjectDir_) == hashKeyFor(cleanTarget)) {
        watcher_.removePath(watchedProjectDir_);
        watchedProjectDir_.clear();
    }

    bool ok = false;
    if (isFolder) {
        ok = QDir(cleanTarget).removeRecursively();
    } else {
        ok = QFile::remove(cleanTarget);
    }
    if (!ok) {
        refreshWatchedPaths();
        if (errorOut) *errorOut = QStringLiteral("Could not delete from disk");
        return false;
    }

    if (isFolder) {
        const QString oldPrefix = hashKeyFor(cleanTarget) + QLatin1Char('/');
        for (auto it = knownHashes_.begin(); it != knownHashes_.end();) {
            if (it.key().startsWith(oldPrefix)) {
                it = knownHashes_.erase(it);
            } else {
                ++it;
            }
        }
    } else {
        knownHashes_.remove(hashKeyFor(cleanTarget));
    }

    if (!activeTarget_.isEmpty() && hashKeyFor(activeTarget_) == hashKeyFor(cleanTarget)) {
        activeTarget_.clear();
    }
    refreshWatchedPaths();
    cachedTargets_ = listTargets();
    emit targetsListChanged(cachedTargets_);
    return true;
}

bool WorkspaceManager::renameProjectFile(
    const QString& projectDir,
    const QString& oldFilePath,
    const QString& newRawName,
    bool updateIncludes,
    QString* newFilePathOut,
    QStringList* updatedSiblingsOut,
    QString* errorOut
) {
    const QString cleanProj = QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());
    const QString cleanOld = QDir::cleanPath(QFileInfo(oldFilePath).absoluteFilePath());
    QString cleanNew;
    if (!validateProjectFileRename(cleanProj, cleanOld, newRawName, &cleanNew, errorOut)) {
        return false;
    }
    if (cleanOld == cleanNew) {
        if (newFilePathOut) *newFilePathOut = cleanOld;
        return true;
    }

    debounceTimer_.stop();
    if (!renamePathCrossPlatform(cleanOld, cleanNew, errorOut)) {
        return false;
    }

    const QString oldKey = hashKeyFor(cleanOld);
    if (knownHashes_.contains(oldKey)) {
        const QByteArray h = knownHashes_.take(oldKey);
        knownHashes_.insert(hashKeyFor(cleanNew), h);
    } else {
        markCleanReload(cleanNew);
    }

    // Rewrite exact `#include "old.h"` lines in sibling project files when renaming a header.
    const QString oldName = QFileInfo(cleanOld).fileName();
    const QString newName = QFileInfo(cleanNew).fileName();
    const QString oldExt = QFileInfo(cleanOld).suffix().toLower();
    const QString newExt = QFileInfo(cleanNew).suffix().toLower();
    if (updateIncludes && isHeaderFileExt(oldExt) && isHeaderFileExt(newExt) && oldName != newName) {
        const QRegularExpression re(
            QStringLiteral(R"((^[ \t]*#[ \t]*include[ \t]*")%1("))").arg(QRegularExpression::escape(oldName)),
            QRegularExpression::MultilineOption
        );
        const QString replacement = QStringLiteral("\\1") + newName + QStringLiteral("\\2");
        for (const QString& sibling : targetSourceFiles(cleanProj)) {
            const QString cleanSib = QDir::cleanPath(QFileInfo(sibling).absoluteFilePath());
            if (cleanSib == cleanNew) continue;
            QString content = readFileContent(cleanSib);
            if (!re.match(content).hasMatch()) continue;
            content.replace(re, replacement);
            if (saveFileAtomic(cleanSib, content)) {
                if (updatedSiblingsOut) updatedSiblingsOut->push_back(cleanSib);
            }
        }
    }

    if (newFilePathOut) *newFilePathOut = cleanNew;
    return true;
}

bool WorkspaceManager::createProjectFile(
    const QString& projectDir,
    const QString& rawName,
    QString* createdFilePathOut,
    QString* errorOut
) {
    const QString cleanProj = QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());
    QString cleanNew;
    if (!validateNewProjectFile(cleanProj, rawName, &cleanNew, errorOut)) {
        return false;
    }

    const QFileInfo fi(cleanNew);
    const QString ext = fi.suffix().toLower();
    QString initialContent;
    if (isHeaderFileExt(ext)) {
        initialContent = QStringLiteral("#pragma once\n\n");
    } else if (isSourceFileExt(ext)) {
        const QDir pd(cleanProj);
        const QString stem = fi.completeBaseName();
        if (QFileInfo::exists(pd.filePath(stem + QStringLiteral(".hpp")))) {
            initialContent = QStringLiteral("#include \"%1.hpp\"\n\n").arg(stem);
        } else if (QFileInfo::exists(pd.filePath(stem + QStringLiteral(".h")))) {
            initialContent = QStringLiteral("#include \"%1.h\"\n\n").arg(stem);
        }
    }

    debounceTimer_.stop();
    if (!saveFileAtomic(cleanNew, initialContent, errorOut)) {
        return false;
    }

    if (createdFilePathOut) *createdFilePathOut = cleanNew;
    return true;
}

bool WorkspaceManager::deleteProjectFile(
    const QString& projectDir,
    const QString& filePath,
    QString* errorOut
) {
    const QString cleanProj = QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());
    const QString cleanFile = QDir::cleanPath(QFileInfo(filePath).absoluteFilePath());
    if (!canDeleteProjectFile(cleanProj, cleanFile)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot delete the last compilable source file in a project");
        return false;
    }

    debounceTimer_.stop();
    if (!QFile::remove(cleanFile)) {
        if (errorOut) *errorOut = QStringLiteral("Could not delete file from disk");
        return false;
    }
    knownHashes_.remove(hashKeyFor(cleanFile));
    return true;
}

QString WorkspaceManager::resolveSafePath(const QString& rawName, const QString& defaultExt) const {
    QString base = QFileInfo(rawName.trimmed()).fileName();
    if (defaultExt == "proj") {
        // Strip trailing dots/spaces before sanitizing so Windows-invalid names don't silently become "_".
        while (base.endsWith('.') || base.endsWith(' ')) base.chop(1);
    }
    QString safe;
    for (const QChar ch : base) {
        if (ch.isLetterOrNumber() || ch == '_' || ch == '-') {
            safe.append(ch);
        } else if (ch == '.' && defaultExt != "proj") {
            safe.append(ch);
        } else {
            safe.append('_');
        }
    }
    if (defaultExt == "proj") {
        while (safe.endsWith('.') || safe.endsWith(' ')) safe.chop(1);
        if (safe.isEmpty() || isWindowsReservedDeviceName(safe)) return {};
        return QDir(workspaceDir_).filePath(safe);
    }
    const QString lowerSafe = safe.toLower();
    if (!lowerSafe.endsWith(".c") && !lowerSafe.endsWith(".cpp") &&
        !lowerSafe.endsWith(".cc") && !lowerSafe.endsWith(".cxx")) {
        safe += defaultExt;
    }
    if (safe.isEmpty() || safe == ".c" || safe == ".cpp" || safe.startsWith('.') ||
        isWindowsReservedDeviceName(safe)) {
        return {};
    }
    return QDir(workspaceDir_).filePath(safe);
}

bool WorkspaceManager::createTargetFromTemplate(
    const QString& rawName,
    const QString& templateId,
    QString* createdPathOut,
    QString* errorOut
) {
    const auto tpls = starterTemplates();
    StarterTemplate chosen = tpls.back();
    for (const auto& t : tpls) {
        if (t.id == templateId) {
            chosen = t;
            break;
        }
    }

    const QString dest = resolveSafePath(rawName, chosen.defaultExt);
    if (dest.isEmpty()) {
        if (errorOut) *errorOut = "Invalid name.";
        return false;
    }
    if (QFileInfo::exists(dest)) {
        if (errorOut) *errorOut = QFileInfo(dest).fileName() + " already exists.";
        return false;
    }

    if (chosen.defaultExt == "proj") {
        if (!QDir().mkpath(dest)) {
            if (errorOut) *errorOut = "Could not create project folder.";
            return false;
        }
        QDir pd(dest);
        for (const auto& [fn, code] : loadMultiFileStarter(templatesDir_, chosen.id)) {
            if (!saveFileAtomic(pd.filePath(fn), code, errorOut)) {
                return false;
            }
        }
    } else {
        if (!saveFileAtomic(dest, chosen.code, errorOut)) {
            return false;
        }
    }

    setActiveTarget(dest);
    cachedTargets_ = listTargets();
    emit targetsListChanged(cachedTargets_);
    if (createdPathOut) *createdPathOut = dest;
    return true;
}

void WorkspaceManager::onDirectoryChanged() {
    debounceTimer_.start();
}

void WorkspaceManager::onDebounceTimeout() {
    const QStringList nowTargets = listTargets();
    if (nowTargets != cachedTargets_) {
        cachedTargets_ = nowTargets;
        emit targetsListChanged(cachedTargets_);
    }

    if (activeTarget_.isEmpty() || !QFileInfo::exists(activeTarget_)) return;

    for (const QString& sf : targetSourceFiles(activeTarget_)) {
        QFile f(sf);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray bytes = f.readAll();
        const QByteArray newHash = sha256(bytes);
        const QString clean = QFileInfo(sf).absoluteFilePath();
        const QString key = hashKeyFor(clean);
        if (!knownHashes_.contains(key) || knownHashes_[key] != newHash) {
            knownHashes_[key] = newHash;
            emit fileModifiedExternally(clean, QString::fromUtf8(bytes));
        }
    }
}

} // namespace cviz
