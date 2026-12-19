#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QVector>

namespace cviz {

struct StarterTemplate {
    QString id;
    QString label;
    QString defaultExt; // ".c", ".cpp", or "proj"
    QString code;
};

QVector<StarterTemplate> loadStarterTemplates(const QString& templatesDir);
QList<QPair<QString, QString>> loadMultiFileStarter(const QString& templatesDir, const QString& templateId = QStringLiteral("multi_proj"));

QVector<StarterTemplate> defaultStarterTemplates();
QList<QPair<QString, QString>> multiFileStarterFiles(const QString& templateId = QStringLiteral("multi_proj"));

} // namespace cviz
