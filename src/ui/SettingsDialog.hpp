#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>

namespace cviz {

class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(
        const AppSettings& current,
        LangStandard currentLangStd,
        int currentIslandOpacityPercent,
        const QVector<Theme>& themes,
        const QStringList& discoveredEdges,
        const QStringList& discoveredFields,
        const QStringList& discoveredArrays,
        QWidget* parent = nullptr
    );

    AppSettings resultSettings() const;
    LangStandard resultLangStandard() const;
    int resultIslandOpacityPercent() const;

signals:
    void islandOpacityPreview(int percent);

private:
    void addRuleRow(const ColorRule& rule);
    void addIndexLinkRow(const IndexLinkRule& rule);

    AppSettings settings_;
    LangStandard langStd_ = LangStandard::Auto;
    QComboBox* themeCombo_ = nullptr;
    QComboBox* langStdCombo_ = nullptr;
    QComboBox* layoutCombo_ = nullptr;
    QComboBox* primaryFieldCombo_ = nullptr;
    QComboBox* scrollModeCombo_ = nullptr;
    QCheckBox* chkNulls_ = nullptr;
    QCheckBox* chkLevels_ = nullptr;
    QCheckBox* chkAddrs_ = nullptr;
    QCheckBox* chkTags_ = nullptr;
    QCheckBox* chkAllFields_ = nullptr;
    QCheckBox* chkCostPills_ = nullptr;
    QLineEdit* hiddenEdgesEdit_ = nullptr;
    QTableWidget* rulesTable_ = nullptr;
    QTableWidget* linksTable_ = nullptr;
    QSpinBox* maxStepsSpin_ = nullptr;
    QSpinBox* maxNodesSpin_ = nullptr;
    QSlider* opacitySlider_ = nullptr;
    QLabel* opacityValueLbl_ = nullptr;
    QSlider* sensitivitySlider_ = nullptr;
    QLabel* sensitivityValueLbl_ = nullptr;
};

} // namespace cviz
