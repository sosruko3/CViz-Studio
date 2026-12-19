#pragma once

#include "backend/ThemeManager.hpp"
#include "core/StructXRay.hpp"
#include "core/TraceModel.hpp"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>
#include <map>

namespace cviz {

class StructByteGridWidget final : public QWidget {
    Q_OBJECT
public:
    explicit StructByteGridWidget(QWidget* parent = nullptr);

    void setAnalysis(const StructXRayAnalysis& analysis);
    void setTheme(const Theme& theme);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    struct HitBox {
        QRectF rect;
        QString tooltip;
    };

    StructXRayAnalysis analysis_;
    Theme theme_;
    std::vector<HitBox> hitBoxes_;
};

class StructXRayDock final : public QWidget {
    Q_OBJECT
public:
    explicit StructXRayDock(QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);
    void setStructLayouts(const std::map<std::string, StructLayoutInfo>& layouts);
    void selectStruct(const QString& structName);

private:
    void setupUi();
    void updateTableIcon();
    void renderSelected();

    Theme theme_;
    std::map<std::string, StructLayoutInfo> layouts_;

    QComboBox* structCombo_ = nullptr;
    QLabel* summaryLbl_ = nullptr;
    QLabel* optIconLbl_ = nullptr;
    QLabel* optStatusLbl_ = nullptr;
    QPushButton* btnTable_ = nullptr;
    StructByteGridWidget* gridWidget_ = nullptr;
    QTableWidget* fieldsTable_ = nullptr;
};

} // namespace cviz
