#include "backend/WorkspaceManager.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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
