#pragma once

#include "core/TraceModel.hpp"

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

namespace cviz {

struct IslandRecord {
    QString id;
    QString title;
    QString targetPath; // absolute path to file or project folder
    double x = 0.0;
    double y = 0.0;
    double frameWidth = 520.0;
    double frameHeight = 360.0;
    double contentZoom = 1.0;
    bool autoFitContent = true;
    int stepIndex = 0;
    IslandSettings settings;
};

struct WorldDocument {
    QString activeIslandId;
    bool hasCamera = false;
    QRectF cameraRect;
    QVector<IslandRecord> islands;
};

class WorldManager {
public:
    static bool saveWorld(const QString& jsonPath, const WorldDocument& doc, const QString& workspaceDir, QString* errorOut = nullptr);
    static bool loadWorld(const QString& jsonPath, WorldDocument& outDoc, const QString& workspaceDir, QString* errorOut = nullptr);
};

} // namespace cviz
