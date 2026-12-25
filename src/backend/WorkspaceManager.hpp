#pragma once

#include "backend/StarterTemplates.hpp"

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

namespace cviz {

class WorkspaceManager : public QObject {
    Q_OBJECT
public:
    explicit WorkspaceManager(QString workspaceDir, QString templatesDir = {}, QObject* parent = nullptr);

    QString workspaceDir() const { return workspaceDir_; }
    QString activeTarget() const { return activeTarget_; }
    QStringList listTargets() const;
    QStringList targetSourceFiles(const QString& targetPath) const;
    bool isProjectFolder(const QString& targetPath) const;
    QString displayName(const QString& targetPath) const;
    QVector<StarterTemplate> starterTemplates() const;

    bool setActiveTarget(const QString& absPath);
    QString readFileContent(const QString& absPath) const;
    bool saveFileAtomic(const QString& absPath, const QString& content, QString* errorOut = nullptr);
    bool createTargetFromTemplate(
        const QString& rawName,
        const QString& templateId,
        QString* createdPathOut,
        QString* errorOut
    );

    // Pure name validation helpers (also used live by InlineNameEditor)
    static bool validateTargetName(
        const QString& rawName,
        bool isFolder,
        const QString& fallbackExt,
        QString* normalizedOut = nullptr,
        QString* errorOut = nullptr
    );
    static bool validateProjectFileName(
        const QString& rawName,
        const QString& fallbackExt,
        QString* normalizedOut = nullptr,
        QString* errorOut = nullptr
    );

    bool validateTargetRename(
        const QString& oldTargetPath,
        const QString& newRawName,
        QString* newTargetPathOut = nullptr,
        QString* errorOut = nullptr
    ) const;
    bool validateProjectFileRename(
        const QString& projectDir,
        const QString& oldFilePath,
        const QString& newRawName,
        QString* newFilePathOut = nullptr,
        QString* errorOut = nullptr
    ) const;
    bool validateNewProjectFile(
        const QString& projectDir,
        const QString& rawName,
        QString* newFilePathOut = nullptr,
        QString* errorOut = nullptr
    ) const;

    bool canDeleteProjectFile(const QString& projectDir, const QString& filePath) const;

    // Disk-level file & project management (watcher-safe: never triggers false external conflicts)
    bool renameTarget(
        const QString& oldTargetPath,
        const QString& newRawName,
        QString* newTargetPathOut = nullptr,
        QString* errorOut = nullptr
    );
    bool deleteTarget(const QString& targetPath, QString* errorOut = nullptr);
    bool renameProjectFile(
        const QString& projectDir,
        const QString& oldFilePath,
        const QString& newRawName,
        bool updateIncludes = true,
        QString* newFilePathOut = nullptr,
        QStringList* updatedSiblingsOut = nullptr,
        QString* errorOut = nullptr
    );
    bool createProjectFile(
        const QString& projectDir,
        const QString& rawName,
        QString* createdFilePathOut = nullptr,
        QString* errorOut = nullptr
    );
    bool deleteProjectFile(
        const QString& projectDir,
        const QString& filePath,
        QString* errorOut = nullptr
    );

    void markCleanReload(const QString& absPath);

signals:
    void targetsListChanged(const QStringList& targets);
    void fileModifiedExternally(const QString& absPath, const QString& newContent);

private slots:
    void onDirectoryChanged();
    void onDebounceTimeout();

private:
    static QByteArray sha256(const QByteArray& bytes);
    static bool isSourceFileExt(const QString& extLower);
    static bool isHeaderFileExt(const QString& extLower);
    static bool renamePathCrossPlatform(const QString& oldPath, const QString& newPath, QString* errorOut);
    bool isDirectChildOf(const QString& parentDir, const QString& childPath) const;
    bool entryExistsCaseInsensitive(const QString& dirPath, const QString& fileName, const QString& ignorePath = {}) const;
    int compilableSourceCount(const QString& projectDir) const;
    QString resolveSafePath(const QString& rawName, const QString& defaultExt) const;
    void refreshWatchedPaths();

    QString workspaceDir_;
    QString templatesDir_;
    QString activeTarget_;
    QString watchedProjectDir_;
    QStringList cachedTargets_;
    QMap<QString, QByteArray> knownHashes_;
    QFileSystemWatcher watcher_;
    QTimer debounceTimer_;
};

} // namespace cviz
