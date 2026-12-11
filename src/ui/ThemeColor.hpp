#pragma once

#include "backend/ThemeManager.hpp"

#include <QColor>

namespace cviz {

inline QColor themeColor(const Theme& theme, const QString& key, const QColor& fallback = QColor("#888888")) {
    const QString h = theme.colors.value(key);
    if (h.isEmpty()) return fallback;
    const QColor c(h);
    return c.isValid() ? c : fallback;
}

} // namespace cviz
