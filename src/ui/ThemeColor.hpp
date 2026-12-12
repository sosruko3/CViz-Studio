#pragma once

#include "backend/ColorContrast.hpp"
#include "backend/ThemeManager.hpp"

#include <QColor>

#include <algorithm>
#include <array>

namespace cviz {

inline QColor themeColor(const Theme& theme, const QString& key, const QColor& fallback = QColor("#888888")) {
    const QString h = theme.colors.value(key);
    if (h.isEmpty()) return fallback;
    const QColor c(h);
    return c.isValid() ? c : fallback;
}

inline QColor contrastForeground(
    const QColor& bg,
    const QColor& light = QColor("#ffffff"),
    const QColor& dark = QColor("#0b1120")
) {
    if (!bg.isValid()) return light;
    const std::array<int, 3> bgRgb{bg.red(), bg.green(), bg.blue()};
    const std::array<int, 3> ltRgb{light.red(), light.green(), light.blue()};
    const std::array<int, 3> dkRgb{dark.red(), dark.green(), dark.blue()};
    return (contrastRatioRgb(ltRgb, bgRgb) >= contrastRatioRgb(dkRgb, bgRgb)) ? light : dark;
}

inline QColor contrastForegroundForPair(
    const QColor& bg1,
    const QColor& bg2,
    const QColor& light = QColor("#ffffff"),
    const QColor& dark = QColor("#0b1120")
) {
    if (!bg1.isValid() || !bg2.isValid()) return light;
    const std::array<int, 3> aRgb{bg1.red(), bg1.green(), bg1.blue()};
    const std::array<int, 3> bRgb{bg2.red(), bg2.green(), bg2.blue()};
    const std::array<int, 3> ltRgb{light.red(), light.green(), light.blue()};
    const std::array<int, 3> dkRgb{dark.red(), dark.green(), dark.blue()};
    const double minLt = std::min(contrastRatioRgb(ltRgb, aRgb), contrastRatioRgb(ltRgb, bRgb));
    const double minDk = std::min(contrastRatioRgb(dkRgb, aRgb), contrastRatioRgb(dkRgb, bRgb));
    return (minLt >= minDk) ? light : dark;
}

inline QColor themeOnColor(
    const Theme& theme,
    const QString& onKey,
    const QColor& surfaceBg,
    const QColor& fallbackDark = QColor("#0b1120")
) {
    const QString h = theme.colors.value(onKey);
    if (!h.isEmpty()) {
        const QColor c(h);
        if (c.isValid()) return c;
    }
    const QColor darkInk = theme.isDark ? themeColor(theme, QStringLiteral("bg0"), fallbackDark) : fallbackDark;
    return contrastForeground(surfaceBg, QColor("#ffffff"), darkInk);
}

} // namespace cviz
