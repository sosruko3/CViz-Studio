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
QList<QPair<QString, QString>> loadMultiFileStarter(const QString& templatesDir);

QVector<StarterTemplate> defaultStarterTemplates();
QList<QPair<QString, QString>> multiFileStarterFiles();

} // namespace cviz
