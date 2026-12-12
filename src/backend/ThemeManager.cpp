#include "backend/ThemeManager.hpp"
#include "backend/ColorContrast.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace cviz {

ThemeManager::ThemeManager(const QString& themesDir, const QString& qssTemplatePath, QObject* parent)
    : QObject(parent) {
    QFile tplFile(qssTemplatePath);
    if (tplFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qssTemplate_ = QString::fromUtf8(tplFile.readAll());
    }

    loadThemes(themesDir);
    if (!themes_.isEmpty()) {
        if (!setTheme("studio_dark")) {
            setTheme(themes_.front().id);
        }
    }
}

void ThemeManager::loadThemes(const QString& themesDir) {
    themes_.clear();
    QDir dir(themesDir);
    const QStringList files = dir.entryList({"*.json"}, QDir::Files, QDir::Name);
    for (const QString& fn : files) {
        QFile f(dir.filePath(fn));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const auto doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject()) continue;
        const auto obj = doc.object();

        Theme t;
        t.id = obj.value("id").toString(fn.chopped(5));
        t.name = obj.value("name").toString(t.id);
        t.isDark = obj.value("isDark").toBool(true);
        const auto colorsObj = obj.value("colors").toObject();
        for (auto it = colorsObj.begin(); it != colorsObj.end(); ++it) {
            t.colors.insert(it.key(), it.value().toString());
        }

        const QString darkInk = t.isDark
            ? t.colors.value(QStringLiteral("bg0"), QStringLiteral("#0b1120"))
            : QStringLiteral("#0b1120");
        const QString lightInk = QStringLiteral("#ffffff");
        auto ensureDerived = [&](const QString& onKey, const QString& derivedHex) {
            if (!t.colors.contains(onKey)) {
                t.colors.insert(onKey, derivedHex);
            }
        };
        ensureDerived(
            QStringLiteral("onAccent"),
            pickContrastHex(t.colors.value(QStringLiteral("accent")), lightInk, darkInk)
        );
        ensureDerived(
            QStringLiteral("onAccentStrong"),
            pickContrastHex(t.colors.value(QStringLiteral("accentStrong")), lightInk, darkInk)
        );
        ensureDerived(
            QStringLiteral("onRed"),
            pickContrastHex(t.colors.value(QStringLiteral("red")), lightInk, darkInk)
        );
        ensureDerived(
            QStringLiteral("onGreen"),
            pickContrastHex(t.colors.value(QStringLiteral("green")), lightInk, darkInk)
        );
        ensureDerived(
            QStringLiteral("onPill"),
            pickContrastHexForPair(
                t.colors.value(QStringLiteral("green")),
                t.colors.value(QStringLiteral("accent")),
                lightInk,
                darkInk
            )
        );

        themes_.push_back(std::move(t));
    }
}

QString ThemeManager::buildQss(const Theme& theme) const {
    QString out = qssTemplate_;
    for (auto it = theme.colors.begin(); it != theme.colors.end(); ++it) {
        out.replace("{{" + it.key() + "}}", it.value());
    }
    return out;
}

bool ThemeManager::setTheme(const QString& id) {
    for (const auto& t : themes_) {
        if (t.id == id) {
            current_ = t;
            renderedQss_ = buildQss(current_);
            emit themeChanged(current_, renderedQss_);
            return true;
        }
    }
    return false;
}

} // namespace cviz
