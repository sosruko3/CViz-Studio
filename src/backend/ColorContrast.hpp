#pragma once

#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace cviz {

inline std::optional<std::array<int, 3>> parseHexRgb(const QString& hex) {
    QString s = hex.trimmed();
    if (s.startsWith('#')) s = s.mid(1);
    if (s.size() != 6) return std::nullopt;
    bool okR = false, okG = false, okB = false;
    const int r = s.mid(0, 2).toInt(&okR, 16);
    const int g = s.mid(2, 2).toInt(&okG, 16);
    const int b = s.mid(4, 2).toInt(&okB, 16);
    if (!okR || !okG || !okB) return std::nullopt;
    return std::array<int, 3>{r, g, b};
}

inline double channelToLinear(int c) {
    const double v = std::clamp(c, 0, 255) / 255.0;
    return (v <= 0.04045) ? (v / 12.92) : std::pow((v + 0.055) / 1.055, 2.4);
}

inline double relativeLuminanceRgb(int r, int g, int b) {
    return 0.2126 * channelToLinear(r) + 0.7152 * channelToLinear(g) + 0.0722 * channelToLinear(b);
}

inline double contrastRatioRgb(const std::array<int, 3>& a, const std::array<int, 3>& b) {
    const double l1 = relativeLuminanceRgb(a[0], a[1], a[2]);
    const double l2 = relativeLuminanceRgb(b[0], b[1], b[2]);
    const double hi = std::max(l1, l2);
    const double lo = std::min(l1, l2);
    return (hi + 0.05) / (lo + 0.05);
}

inline QString pickContrastHex(
    const QString& bgHex,
    const QString& lightHex = QStringLiteral("#ffffff"),
    const QString& darkHex = QStringLiteral("#0b1120")
) {
    const auto bg = parseHexRgb(bgHex);
    const auto lt = parseHexRgb(lightHex);
    const auto dk = parseHexRgb(darkHex);
    if (!bg || !lt || !dk) return lightHex;
    return (contrastRatioRgb(*lt, *bg) >= contrastRatioRgb(*dk, *bg)) ? lightHex : darkHex;
}

inline QString pickContrastHexForPair(
    const QString& bg1Hex,
    const QString& bg2Hex,
    const QString& lightHex = QStringLiteral("#ffffff"),
    const QString& darkHex = QStringLiteral("#0b1120")
) {
    const auto bg1 = parseHexRgb(bg1Hex);
    const auto bg2 = parseHexRgb(bg2Hex);
    const auto lt = parseHexRgb(lightHex);
    const auto dk = parseHexRgb(darkHex);
    if (!bg1 || !bg2 || !lt || !dk) return lightHex;
    const double minLt = std::min(contrastRatioRgb(*lt, *bg1), contrastRatioRgb(*lt, *bg2));
    const double minDk = std::min(contrastRatioRgb(*dk, *bg1), contrastRatioRgb(*dk, *bg2));
    return (minLt >= minDk) ? lightHex : darkHex;
}

} // namespace cviz
