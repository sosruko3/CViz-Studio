#include "backend/StarterTemplates.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace cviz {

namespace {

QString readTextFile(const QString& path, bool* ok = nullptr) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (ok) *ok = false;
        return {};
    }
    if (ok) *ok = true;
    return QString::fromUtf8(f.readAll());
}

QJsonArray loadManifestArray(const QString& templatesDir) {
    if (templatesDir.isEmpty()) return {};
    const QString manifestPath = QDir(templatesDir).filePath("manifest.json");
    bool ok = false;
    const QByteArray raw = [&]() -> QByteArray {
        QFile f(manifestPath);
        if (!f.open(QIODevice::ReadOnly)) return {};
        ok = true;
        return f.readAll();
    }();
    if (!ok || raw.isEmpty()) return {};

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) return {};
    return doc.array();
}

} // namespace

QVector<StarterTemplate> loadStarterTemplates(const QString& templatesDir) {
    const QJsonArray arr = loadManifestArray(templatesDir);
    if (arr.isEmpty()) return defaultStarterTemplates();

    const QDir dir(templatesDir);
    QVector<StarterTemplate> out;
    out.reserve(arr.size());

    for (const QJsonValue& val : arr) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        const QString id = obj.value("id").toString();
        const QString label = obj.value("label").toString();
        const QString ext = obj.value("defaultExt").toString();
        if (id.isEmpty() || label.isEmpty() || ext.isEmpty()) continue;

        QString code;
        const QString relFile = obj.value("file").toString();
        if (!relFile.isEmpty()) {
            bool ok = false;
            code = readTextFile(dir.filePath(relFile), &ok);
            if (!ok) continue;
        }

        out.push_back(StarterTemplate{id, label, ext, code});
    }

    return out.isEmpty() ? defaultStarterTemplates() : out;
}

QList<QPair<QString, QString>> loadMultiFileStarter(const QString& templatesDir, const QString& templateId) {
    const QJsonArray arr = loadManifestArray(templatesDir);
    if (arr.isEmpty()) return multiFileStarterFiles(templateId);

    const QDir dir(templatesDir);
    const QString wantedId = templateId.isEmpty() ? QStringLiteral("multi_proj") : templateId;
    for (const QJsonValue& val : arr) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        if (obj.value("id").toString() != wantedId) {
            continue;
        }
        const QJsonArray files = obj.value("files").toArray();
        QList<QPair<QString, QString>> out;
        for (const QJsonValue& fv : files) {
            const QString rel = fv.toString();
            if (rel.isEmpty()) continue;
            bool ok = false;
            const QString content = readTextFile(dir.filePath(rel), &ok);
            if (!ok) continue;
            out.append({QFileInfo(rel).fileName(), content});
        }
        if (!out.isEmpty()) return out;
    }

    return multiFileStarterFiles(wantedId);
}

QVector<StarterTemplate> defaultStarterTemplates() {
    return {
        {
            "blank_c",
            "Blank C Program",
            ".c",
            "#include <stdio.h>\n\nint main(void) {\n    return 0;\n}\n",
        },
        {
            "blank_cpp",
            "Blank C++ Program",
            ".cpp",
            "#include <iostream>\n\nint main() {\n    return 0;\n}\n",
        },
        {
            "multi_proj",
            "Multi-File C Project (folder)",
            "proj",
            "",
        },
        {
            "multi_proj_cpp",
            "Multi-File C++ Project (folder)",
            "proj",
            "",
        },
    };
}

QList<QPair<QString, QString>> multiFileStarterFiles(const QString& templateId) {
    if (templateId == "multi_proj_cpp") {
        return {
            {
                "main.cpp",
                "#include <iostream>\n\nint main() {\n    return 0;\n}\n",
            },
        };
    }
    return {
        {
            "main.c",
            "#include <stdio.h>\n\nint main(void) {\n    return 0;\n}\n",
        },
    };
}

} // namespace cviz
