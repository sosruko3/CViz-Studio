#pragma once

#include "backend/ThemeManager.hpp"
#include "core/LayoutEngine.hpp"
#include "core/TraceModel.hpp"

#include <QGraphicsItem>
#include <QPainter>
#include <QString>
#include <QStringList>
#include <optional>
#include <set>

namespace cviz {

/**
 * Lightweight QGraphicsItem (no QObject overhead).
 * Positioned & animated centrally by DsIslandItem's single QVariantAnimation.
 */
class NodeCardItem final : public QGraphicsItem {
public:
    explicit NodeCardItem(const QString& addr, QGraphicsItem* parent = nullptr);

    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    void updateData(
        const GraphNode& node,
        const NodeSize& size,
        const AppSettings& settings,
        const Theme& theme,
        const QStringList& ptrTags,
        const std::optional<QColor>& customColor,
        bool isNew,
        bool isChanged,
        bool isDimmed,
        const std::set<std::string>& changedFields,
        bool isLeaked = false
    );

    void setSelectionState(bool isSelected, bool isSelectionDimmed);
    void setTheme(const Theme& theme) { theme_ = theme; update(); }

    const QString& address() const { return addr_; }
    QString nodeType() const { return QString::fromStdString(node_.type); }
    QSizeF cardSize() const { return size_; }

private:
    QString addr_;
    GraphNode node_;
    QSizeF size_{96.0, 64.0};
    bool compact_ = true;
    bool showAddresses_ = false;
    bool showPointerTags_ = true;
    bool isNew_ = false;
    bool isChanged_ = false;
    bool isDimmed_ = false;
    bool isSelected_ = false;
    bool isSelectionDimmed_ = false;
    bool isLeaked_ = false;
    std::set<std::string> changedFields_;
    QString primaryKey_;
    QStringList ptrTags_;
    std::optional<QColor> customColor_;
    Theme theme_;
};

} // namespace cviz
