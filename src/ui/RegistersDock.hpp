#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"

#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>
#include <string>

namespace cviz {

class RegistersDock final : public QWidget {
    Q_OBJECT
public:
    explicit RegistersDock(QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);
    void setTargetAbi(const std::string& abi);
    void renderStep(const TraceStep* step, const TraceStep* prevStep);

signals:
    void ripActivated(const QString& ripHex);

private:
    enum class DisplayFormat {
        Hex,
        Signed,
        Unsigned,
    };

    void setupUi();
    void setFormat(DisplayFormat fmt);
    void refreshTable();

    Theme theme_;
    DisplayFormat format_ = DisplayFormat::Hex;
    std::string targetAbi_;
    RegisterMap curRegs_;
    RegisterMap prevRegs_;
    QString stepStatus_;

    QPushButton* btnHex_ = nullptr;
    QPushButton* btnSigned_ = nullptr;
    QPushButton* btnUnsigned_ = nullptr;
    QLabel* metaLbl_ = nullptr;
    QTableWidget* table_ = nullptr;
};

} // namespace cviz
