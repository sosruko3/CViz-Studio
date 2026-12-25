#include "ui/IslandEdgeRenderer.hpp"
#include "ui/ThemeColor.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsSimpleTextItem>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPen>
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace cviz {

namespace {

void addArrowHead(QPainterPath& path, const QPointF& tip, const QPointF& fromDirPt, qreal size = 8.0) {
    QPointF d = tip - fromDirPt;
    const qreal len = std::hypot(d.x(), d.y());
    if (len < 1e-4) return;
    d /= len;
    const QPointF perp(-d.y(), d.x());
    const QPointF base = tip - d * size;
    path.moveTo(tip);
    path.lineTo(base + perp * (size * 0.45));
    path.lineTo(base - perp * (size * 0.45));
    path.closeSubpath();
}

} // namespace

void IslandEdgeRenderer::rebuildStaticDecorations(
    QGraphicsItem* parent,
    const LayoutResult& layout,
    const AppSettings& settings,
    const Theme& theme,
    std::vector<QGraphicsItem*>& levelItems
) {
    for (auto* it : levelItems) delete it;
    levelItems.clear();

    QFont secFont("JetBrains Mono", 9, QFont::Bold);
    const QColor accent = themeColor(theme, "accent", QColor("#38bdf8"));
    for (const auto& sl : layout.sectionLabels) {
        auto* txt = new QGraphicsSimpleTextItem(QString::fromStdString(sl.text), parent);
        txt->setFont(secFont);
        txt->setBrush(accent);
        txt->setPos(sl.x, sl.y);
        txt->setZValue(2.0);
        levelItems.push_back(txt);
    }

    if (!settings.showLevels || layout.isComposite) return;
    if (layout.effectiveMode == LayoutMode::Array ||
        layout.effectiveMode == LayoutMode::Stack ||
        layout.effectiveMode == LayoutMode::Queue ||
        layout.effectiveMode == LayoutMode::HashTable ||
        layout.effectiveMode == LayoutMode::Grid2D ||
        layout.effectiveMode == LayoutMode::MultiArray) {
        return;
    }
    if (layout.effectiveMode == LayoutMode::Graph &&
        layout.levels.size() > 6 &&
        layout.bounds.height < 140.0) {
        return;
    }

    const qreal minX = layout.bounds.minX - 96.0;
    const qreal width = std::max(420.0, layout.bounds.width + 192.0);
    QColor guideColor = themeColor(theme, "text2", QColor("#94a3b8"));
    guideColor.setAlpha(60);

    QPen dashedPen(guideColor, 1.0, Qt::DashLine);
    QFont pillFont("JetBrains Mono", 8, QFont::Bold);

    for (const auto& lvl : layout.levels) {
        auto* line = new QGraphicsLineItem(minX, lvl.y, minX + width, lvl.y, parent);
        line->setPen(dashedPen);
        line->setZValue(1.0);
        levelItems.push_back(line);

        auto* pillBg = new QGraphicsRectItem(minX, lvl.y - 10.0, 28.0, 18.0, parent);
        pillBg->setBrush(themeColor(theme, "bg1", QColor("#111827")));
        pillBg->setPen(QPen(guideColor, 1.0));
        pillBg->setZValue(2.0);
        levelItems.push_back(pillBg);

        auto* txt = new QGraphicsSimpleTextItem(QString("L%1").arg(lvl.level), pillBg);
        txt->setFont(pillFont);
        txt->setBrush(themeColor(theme, "text2", QColor("#94a3b8")));
        const QRectF br = txt->boundingRect();
        txt->setPos(minX + (28.0 - br.width()) / 2.0, lvl.y - 10.0 + (18.0 - br.height()) / 2.0);
    }
}

void IslandEdgeRenderer::rebuildEdgesAndNulls(
    QGraphicsItem* parent,
    const LayoutResult& layout,
    const GraphData& graph,
    const std::map<std::string, QRectF>& nodeRects,
    const AppSettings& settings,
    const Theme& theme,
    std::vector<QGraphicsItem*>& edgeItems,
    std::vector<QGraphicsItem*>& nullItems,
    std::vector<RenderedEdgeHit>* edgeHitsOut,
    const SelectionHighlight* highlight,
    const EdgeKey* hoveredEdge
) {
    for (auto* it : edgeItems) delete it;
    for (auto* it : nullItems) delete it;
    edgeItems.clear();
    nullItems.clear();
    if (edgeHitsOut) edgeHitsOut->clear();

    if (nodeRects.empty()) return;

    const bool selectionActive = (highlight != nullptr && highlight->presentInCurrentStep);
    QPainterPathStroker hitStroker;
    hitStroker.setWidth(12.0);
    hitStroker.setCapStyle(Qt::RoundCap);
    hitStroker.setJoinStyle(Qt::RoundJoin);

    std::unordered_set<std::string> hiddenSet;
    for (const auto& h : settings.hiddenEdges) {
        if (!h.empty()) hiddenSet.insert(h);
    }

    std::map<std::string, int> pairCounts;
    for (const auto& e : layout.edges) {
        const std::string k = e.from < e.to ? (e.from + "|" + e.to) : (e.to + "|" + e.from);
        pairCounts[k]++;
    }

    const QColor fwdColor = themeColor(theme, "edgeForward", QColor("#60a5fa"));
    const QColor backColor = themeColor(theme, "edgeBack", QColor("#c084fc"));
    const QColor nullColor = themeColor(theme, "nullColor", QColor("#64748b"));
    const QColor bgPill = themeColor(theme, "bg0", QColor("#0b0f17"));
    const QColor accentCol = themeColor(theme, "accent", QColor("#38bdf8"));
    const QColor amberCol = themeColor(theme, "amber", QColor("#fbbf24"));

    QFont lblFont("JetBrains Mono", 8, QFont::Bold);
    const QFontMetricsF fm(lblFont);

    int linkIdx = 0;
    for (const auto& e : layout.edges) {
        auto it1 = nodeRects.find(e.from);
        auto it2 = nodeRects.find(e.to);
        if (it1 == nodeRects.end() || it2 == nodeRects.end()) continue;

        const QRectF& p1 = it1->second;
        const QRectF& p2 = it2->second;

        const std::string pairKey = e.from < e.to ? (e.from + "|" + e.to) : (e.to + "|" + e.from);
        const bool isParallel = pairCounts[pairKey] > 1;

        QPainterPath path;
        QPointF tip;
        QPointF tangentFrom;
        QPointF labelPos;

        if (e.isIndexLink) {
            if (std::abs(p1.top() - p2.top()) < 16.0) {
                const qreal arc = 36.0 + (linkIdx % 3) * 14.0;
                const QPointF s(p1.center().x(), p1.bottom());
                const QPointF endPt(p2.center().x(), p2.bottom());
                const QPointF c2(endPt.x(), endPt.y() + arc);
                path.moveTo(s);
                path.cubicTo(QPointF(s.x(), s.y() + arc), c2, endPt);
                tip = endPt;
                tangentFrom = c2;
                labelPos = QPointF((s.x() + endPt.x()) / 2.0, std::max(s.y(), endPt.y()) + arc * 0.72);
            } else {
                const bool down = p2.top() > p1.top();
                const QPointF s(p1.center().x(), down ? p1.bottom() : p1.top());
                const QPointF endPt(p2.center().x(), down ? p2.top() : p2.bottom());
                const qreal dy = std::max(26.0, std::abs(endPt.y() - s.y()) * 0.45);
                const qreal xShift = down ? -18.0 : 18.0;
                const QPointF c1(s.x() + xShift, s.y() + (down ? dy : -dy));
                const QPointF c2(endPt.x() + xShift, endPt.y() + (down ? -dy : dy));
                path.moveTo(s);
                path.cubicTo(c1, c2, endPt);
                tip = endPt;
                tangentFrom = c2;
                labelPos = QPointF((s.x() + endPt.x()) / 2.0 + xShift, (s.y() + endPt.y()) / 2.0);
            }
            ++linkIdx;
        } else if (e.isSelfLoop) {
            const QPointF s(p1.right(), p1.top() + p1.height() * 0.35);
            const QPointF endPt(p1.right(), p1.top() + p1.height() * 0.72);
            const QPointF c1(s.x() + 58.0, s.y() - 32.0);
            const QPointF c2(endPt.x() + 58.0, endPt.y() + 32.0);
            path.moveTo(s);
            path.cubicTo(c1, c2, endPt);
            tip = endPt;
            tangentFrom = c2;
            labelPos = QPointF(s.x() + 48.0, (s.y() + endPt.y()) / 2.0);
        } else if ((layout.effectiveMode == LayoutMode::Graph ||
                    layout.effectiveMode == LayoutMode::HashTable) &&
                   std::abs(p1.center().y() - p2.center().y()) < 16.0) {
            const bool forward = p2.left() >= p1.left();
            if (forward && !e.isBackEdge) {
                const QPointF s(p1.right(), p1.center().y());
                const QPointF endPt(p2.left(), p2.center().y());
                const qreal midX = (s.x() + endPt.x()) / 2.0;
                const QPointF c2(midX, endPt.y());
                path.moveTo(s);
                path.cubicTo(QPointF(midX, s.y()), c2, endPt);
                tip = endPt;
                tangentFrom = c2;
                labelPos = QPointF(midX, s.y() - 12.0);
            } else {
                const QPointF s(p1.center().x(), p1.bottom());
                const QPointF endPt(p2.center().x(), p2.bottom());
                const qreal arc = 42.0 + std::min(80.0, std::abs(endPt.x() - s.x()) * 0.14);
                const QPointF c2(endPt.x(), endPt.y() + arc);
                path.moveTo(s);
                path.cubicTo(QPointF(s.x(), s.y() + arc), c2, endPt);
                tip = endPt;
                tangentFrom = c2;
                labelPos = QPointF((s.x() + endPt.x()) / 2.0, std::max(s.y(), endPt.y()) + arc * 0.72);
            }
        } else if (e.isBackEdge) {
            const QPointF s(p1.center().x(), p1.top() + 4.0);
            const QPointF endPt(p2.center().x(), p2.bottom() - 4.0);
            const qreal dir = (s.x() <= endPt.x()) ? -1.0 : 1.0;
            const qreal offset = (isParallel ? 46.0 : 34.0) * dir;
            const QPointF c1(s.x() + offset, s.y() - 24.0);
            const QPointF c2(endPt.x() + offset, endPt.y() + 24.0);
            path.moveTo(s);
            path.cubicTo(c1, c2, endPt);
            tip = endPt;
            tangentFrom = c2;
            labelPos = QPointF((s.x() + endPt.x()) / 2.0 + offset * 0.72, (s.y() + endPt.y()) / 2.0);
        } else {
            const QPointF s(p1.center().x(), p1.bottom());
            const QPointF endPt(p2.center().x(), p2.top());
            const qreal dy = std::max(24.0, (endPt.y() - s.y()) * 0.48);
            const QPointF c2(endPt.x(), endPt.y() - dy);
            path.moveTo(s);
            path.cubicTo(QPointF(s.x(), s.y() + dy), c2, endPt);
            tip = endPt;
            tangentFrom = c2;
            const qreal dxShift = (endPt.x() < s.x()) ? -14.0 : (endPt.x() > s.x() ? 14.0 : 0.0);
            labelPos = QPointF((s.x() + endPt.x()) / 2.0 + dxShift, (s.y() + endPt.y()) / 2.0);
        }

        QColor col = e.isBackEdge ? backColor : fwdColor;
        if (!e.customColorHex.empty()) {
            QColor custom(QString::fromStdString(e.customColorHex));
            if (custom.isValid()) col = custom;
        }

        const bool isHovered = hoveredEdge &&
                               hoveredEdge->from == e.from &&
                               hoveredEdge->label == e.label &&
                               hoveredEdge->to == e.to;
        const std::string eKey = TraceHistoryAnalyzer::edgeKeyString(e.from, e.label, e.to);
        const bool isPathEdge = selectionActive && highlight->pathEdgeKeys.contains(eKey);
        const bool isDirectEdge = selectionActive && highlight->directEdgeKeys.contains(eKey);
        const bool isPrimaryEdge = selectionActive && highlight->primaryEdge.has_value() &&
                                   highlight->primaryEdge->from == e.from &&
                                   highlight->primaryEdge->label == e.label &&
                                   highlight->primaryEdge->to == e.to;

        qreal penWidth = (e.isBackEdge && !e.isIndexLink) ? 1.6 : 2.0;
        qreal zBase = 4.0;
        qreal edgeOpacity = 1.0;

        if (isHovered || isPrimaryEdge) {
            col = amberCol;
            penWidth = 3.0;
            zBase = 7.0;
        } else if (isPathEdge) {
            col = accentCol;
            penWidth = 2.8;
            zBase = 6.5;
        } else if (isDirectEdge) {
            penWidth = 2.4;
            zBase = 6.0;
        } else if (selectionActive) {
            edgeOpacity = 0.22;
        }

        QPen edgePen(col, penWidth);
        if (e.isBackEdge && !e.isIndexLink) edgePen.setStyle(Qt::DashLine);

        auto* pathItem = new QGraphicsPathItem(path, parent);
        pathItem->setPen(edgePen);
        pathItem->setZValue(zBase);
        pathItem->setOpacity(edgeOpacity);
        edgeItems.push_back(pathItem);

        QPainterPath arrowPath;
        addArrowHead(arrowPath, tip, tangentFrom, (isHovered || isPrimaryEdge || isPathEdge) ? 9.5 : 8.0);
        auto* arrowItem = new QGraphicsPathItem(arrowPath, parent);
        arrowItem->setPen(Qt::NoPen);
        arrowItem->setBrush(col);
        arrowItem->setZValue(zBase + 0.5);
        arrowItem->setOpacity(edgeOpacity);
        edgeItems.push_back(arrowItem);

        QPainterPath hitArea = hitStroker.createStroke(path);
        if (!e.label.empty()) {
            const QString lbl = QString::fromStdString(e.label);
            const qreal pw = fm.horizontalAdvance(lbl) + 10.0;
            const qreal ph = 15.0;
            const QRectF pillRect(labelPos.x() - pw / 2.0, labelPos.y() - ph / 2.0, pw, ph);
            hitArea.addRect(pillRect.adjusted(-2.0, -2.0, 2.0, 2.0));

            auto* pill = new QGraphicsRectItem(pillRect, parent);
            pill->setBrush(bgPill);
            QColor border = col;
            border.setAlpha(isHovered || isPrimaryEdge ? 220 : 130);
            pill->setPen(QPen(border, (isHovered || isPrimaryEdge) ? 1.4 : 1.0));
            pill->setZValue(zBase + 1.0);
            pill->setOpacity(edgeOpacity);
            edgeItems.push_back(pill);

            auto* txt = new QGraphicsSimpleTextItem(lbl, pill);
            txt->setFont(lblFont);
            txt->setBrush(col);
            const QRectF br = txt->boundingRect();
            txt->setPos(labelPos.x() - br.width() / 2.0, labelPos.y() - br.height() / 2.0);
        }

        if (edgeHitsOut) {
            edgeHitsOut->push_back({e.from, e.to, e.label, std::move(hitArea)});
        }
    }

    if (settings.showNulls &&
        (layout.effectiveMode == LayoutMode::Binary ||
         layout.effectiveMode == LayoutMode::Nary ||
         layout.effectiveMode == LayoutMode::Graph ||
         layout.effectiveMode == LayoutMode::Heap)) {
        QPen nullLinePen(nullColor, 1.2, Qt::DashLine);
        QFont nullFont("JetBrains Mono", 7, QFont::Bold);
        for (const auto& [addr, node] : graph.nodes) {
            auto nit = nodeRects.find(addr);
            if (nit == nodeRects.end()) continue;
            std::vector<std::string> visibleNulls;
            for (const auto& nl : node.nullEdges) {
                if (!hiddenSet.contains(nl)) visibleNulls.push_back(nl);
            }
            if (visibleNulls.empty()) continue;

            const qreal nullOpacity = (selectionActive && !highlight->brightNodes.contains(addr)) ? 0.22 : 1.0;
            const QRectF& p = nit->second;
            const int count = static_cast<int>(visibleNulls.size());
            const qreal spread = std::min(56.0, std::max(28.0, p.width() / (count + 1)));

            for (int i = 0; i < count; ++i) {
                const qreal offset = (i - (count - 1) / 2.0) * spread;
                const qreal sx = p.center().x() + offset * 0.45;
                const qreal sy = p.bottom();
                const qreal tx = p.center().x() + offset;
                const qreal ty = p.bottom() + 26.0;

                auto* ln = new QGraphicsLineItem(sx, sy, tx, ty, parent);
                ln->setPen(nullLinePen);
                ln->setZValue(3.0);
                ln->setOpacity(nullOpacity);
                nullItems.push_back(ln);

                const QString nLbl = QString::fromStdString(visibleNulls[static_cast<size_t>(i)] + ":∅");
                const qreal bw = std::max(34.0, static_cast<qreal>(nLbl.size()) * 5.6 + 8.0);
                auto* box = new QGraphicsRectItem(tx - bw / 2.0, ty, bw, 14.0, parent);
                box->setBrush(themeColor(theme, "bg1", QColor("#111827")));
                box->setPen(QPen(nullColor, 1.0));
                box->setZValue(3.0);
                box->setOpacity(nullOpacity);
                nullItems.push_back(box);

                auto* txt = new QGraphicsSimpleTextItem(nLbl, box);
                txt->setFont(nullFont);
                txt->setBrush(nullColor);
                const QRectF br = txt->boundingRect();
                txt->setPos(tx - br.width() / 2.0, ty + (14.0 - br.height()) / 2.0);
            }
        }
    }
}

} // namespace cviz
