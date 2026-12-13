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

    void markCleanReload(const QString& absPath);

signals:
    void targetsListChanged(const QStringList& targets);
    void fileModifiedExternally(const QString& absPath, const QString& newContent);

private slots:
    void onDirectoryChanged();
    void onDebounceTimeout();

private:
    static QByteArray sha256(const QByteArray& bytes);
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
