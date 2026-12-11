#pragma once

#include <QMap>
#include <QObject>
#include <QString>
#include <QVector>

namespace cviz {

struct Theme {
    QString id;
    QString name;
    bool isDark = true;
    QMap<QString, QString> colors;

    QString hex(const QString& key, const QString& fallback = QStringLiteral("#888888")) const {
        return colors.value(key, fallback);
    }
};

class ThemeManager : public QObject {
    Q_OBJECT
public:
    explicit ThemeManager(const QString& themesDir, const QString& qssTemplatePath, QObject* parent = nullptr);

    QVector<Theme> availableThemes() const { return themes_; }
    const Theme& currentTheme() const { return current_; }
    QString renderedQss() const { return renderedQss_; }

    bool setTheme(const QString& id);

signals:
    void themeChanged(const cviz::Theme& theme, const QString& qss);

private:
    void loadThemes(const QString& themesDir);
    QString buildQss(const Theme& theme) const;

    QString qssTemplate_;
    QVector<Theme> themes_;
    Theme current_;
    QString renderedQss_;
};

} // namespace cviz
