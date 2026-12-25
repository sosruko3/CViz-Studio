#include "backend/WorldManager.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace cviz {

namespace {

QJsonObject serializeIslandSettings(const IslandSettings& s) {
    QJsonObject o;
    o["layoutMode"] = static_cast<int>(s.layoutMode);
    o["langStd"] = static_cast<int>(s.langStd);
    o["primaryField"] = QString::fromStdString(s.primaryField);

    QJsonArray he;
    for (const auto& e : s.hiddenEdges) he.push_back(QString::fromStdString(e));
    o["hiddenEdges"] = he;

    QJsonArray cr;
    for (const auto& r : s.colorRules) {
        QJsonObject ro;
        ro["field"] = QString::fromStdString(r.field);
        ro["op"] = QString::fromStdString(r.op);
        ro["value"] = QString::fromStdString(r.value);
        ro["color"] = QString::fromStdString(r.colorHex);
        cr.push_back(ro);
    }
    o["colorRules"] = cr;

    QJsonArray ir;
    for (const auto& l : s.indexLinkRules) {
        QJsonObject lo;
        lo["sourceArray"] = QString::fromStdString(l.sourceArray);
        lo["sourceField"] = QString::fromStdString(l.sourceField);
        lo["targetArray"] = QString::fromStdString(l.targetArray);
        lo["color"] = QString::fromStdString(l.colorHex);
        ir.push_back(lo);
    }
    o["indexLinkRules"] = ir;
    return o;
}

IslandSettings deserializeIslandSettings(const QJsonObject& o) {
    IslandSettings s;
    // Default to smart composite Auto; source directives re-apply any per-island overrides.
    s.layoutMode = LayoutMode::Auto;
    s.langStd = static_cast<LangStandard>(o.value("langStd").toInt(0));
    s.primaryField = o.value("primaryField").toString("auto").toStdString();

    for (const auto& v : o.value("hiddenEdges").toArray()) {
        s.hiddenEdges.push_back(v.toString().toStdString());
    }
    if (o.contains("colorRules")) {
        s.colorRules.clear();
        for (const auto& v : o.value("colorRules").toArray()) {
            const auto ro = v.toObject();
            s.colorRules.push_back({
                ro.value("field").toString().toStdString(),
                ro.value("op").toString("==").toStdString(),
                ro.value("value").toString().toStdString(),
                ro.value("color").toString().toStdString(),
            });
        }
    }
    for (const auto& v : o.value("indexLinkRules").toArray()) {
        const auto lo = v.toObject();
        s.indexLinkRules.push_back({
            lo.value("sourceArray").toString().toStdString(),
            lo.value("sourceField").toString().toStdString(),
            lo.value("targetArray").toString().toStdString(),
            lo.value("color").toString("#38bdf8").toStdString(),
        });
    }
    return s;
}

} // namespace

bool WorldManager::saveWorld(
    const QString& jsonPath,
    const WorldDocument& doc,
    const QString& workspaceDir,
    QString* errorOut
) {
    QJsonObject root;
    root["version"] = 2;
    root["activeIslandId"] = doc.activeIslandId;
    root["hasCamera"] = doc.hasCamera;
    if (doc.hasCamera) {
        QJsonObject cam;
        cam["x"] = doc.cameraRect.x();
        cam["y"] = doc.cameraRect.y();
        cam["w"] = doc.cameraRect.width();
        cam["h"] = doc.cameraRect.height();
        root["camera"] = cam;
    }

    const QDir wsDir(workspaceDir);
    QJsonArray arr;
    for (const auto& isl : doc.islands) {
        QJsonObject io;
        io["id"] = isl.id;
        io["title"] = isl.title;
        io["target"] = wsDir.relativeFilePath(isl.targetPath);
        io["x"] = isl.x;
        io["y"] = isl.y;
        io["frameWidth"] = isl.frameWidth;
        io["frameHeight"] = isl.frameHeight;
        io["contentZoom"] = isl.contentZoom;
        io["autoFitContent"] = isl.autoFitContent;
        io["stepIndex"] = isl.stepIndex;
        io["settings"] = serializeIslandSettings(isl.settings);
        arr.push_back(io);
    }
    root["islands"] = arr;

    QSaveFile sf(jsonPath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    sf.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!sf.commit()) {
        if (errorOut) *errorOut = sf.errorString();
        return false;
    }
    return true;
}

bool WorldManager::loadWorld(
    const QString& jsonPath,
    WorldDocument& outDoc,
    const QString& workspaceDir,
    QString* errorOut
) {
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }

    QJsonParseError jerr{};
    const auto doc = QJsonDocument::fromJson(f.readAll(), &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = jerr.errorString();
        return false;
    }

    const auto root = doc.object();
    outDoc = WorldDocument{};
    outDoc.activeIslandId = root.value("activeIslandId").toString();
    outDoc.hasCamera = root.value("hasCamera").toBool(false);
    if (outDoc.hasCamera && root.value("camera").isObject()) {
        const auto c = root.value("camera").toObject();
        outDoc.cameraRect = QRectF(
            c.value("x").toDouble(),
            c.value("y").toDouble(),
            c.value("w").toDouble(),
            c.value("h").toDouble()
        );
    }

    const QDir wsDir(workspaceDir);
    for (const auto& v : root.value("islands").toArray()) {
        const auto io = v.toObject();
        IslandRecord rec;
        rec.id = io.value("id").toString();
        rec.title = io.value("title").toString();
        const QString relOrAbs = QDir::fromNativeSeparators(io.value("target").toString());
        const QString resolved = QFileInfo(relOrAbs).isAbsolute()
                                     ? relOrAbs
                                     : QFileInfo(wsDir.filePath(relOrAbs)).absoluteFilePath();
        if (!QFileInfo::exists(resolved)) continue;
        rec.targetPath = resolved;
        rec.x = io.value("x").toDouble();
        rec.y = io.value("y").toDouble();
        rec.frameWidth = std::clamp(io.value("frameWidth").toDouble(520.0), 300.0, 1400.0);
        rec.frameHeight = std::clamp(io.value("frameHeight").toDouble(360.0), 210.0, 1000.0);
        rec.contentZoom = std::clamp(io.value("contentZoom").toDouble(1.0), 0.22, 2.0);
        rec.autoFitContent = io.value("autoFitContent").toBool(true);
        rec.stepIndex = io.value("stepIndex").toInt(0);
        rec.settings = deserializeIslandSettings(io.value("settings").toObject());
        outDoc.islands.push_back(std::move(rec));
    }

    return true;
}

} // namespace cviz
