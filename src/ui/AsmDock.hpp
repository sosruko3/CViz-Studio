#pragma once

#include "backend/ThemeManager.hpp"
#include "core/TraceModel.hpp"

#include <QButtonGroup>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QWidget>

namespace cviz {

class AsmDock final : public QWidget {
    Q_OBJECT
public:
    explicit AsmDock(QWidget* parent = nullptr);

    void applyTheme(const Theme& theme);
    void setTraceAsm(const QString& sourceHash, const AsmUnit& asmO0, const AsmUnit* cachedO2);
    void setO2Asm(const QString& sourceHash, const AsmUnit& asmO2);
    void renderStep(const TraceStep* step);
    void highlightEditorLine(const QString& absFile, int line);
    void focusAddress(const QString& ripHex);

signals:
    void o2AsmRequested(const QString& sourceHash);
    void jumpToSourceRequested(const QString& absFile, int line);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    enum class ViewMode {
        Opt0,
        Opt2,
        Diff,
    };

    void setupUi();
    void setViewMode(ViewMode mode);
    QTableWidget* activeSingleTable() const;
    void populateSingleTable(QTableWidget* table, const AsmUnit& unit, const QString& funcFilter, bool isO0);
    void populateDualColumnTable(QTableWidget* table, const AsmUnit& unit, const QString& funcFilter, bool isO0);
    void updateArchHeaders(const std::string& arch);
    void refreshTables();
    void updateHighlights();

    Theme theme_;
    ViewMode mode_ = ViewMode::Opt0;
    bool narrowFlat_ = true;
    bool useDualColumns_ = false;
    QString sourceHash_;
    AsmUnit asmO0_;
    AsmUnit asmO2_;
    bool waitingO2_ = false;

    QString activeFile_;
    int activeLine_ = 0;
    QString activeRip_;
    int editorLine_ = 0;
    QString editorFile_;

    QPushButton* btnO0_ = nullptr;
    QPushButton* btnO2_ = nullptr;
    QPushButton* btnDiff_ = nullptr;
    QComboBox* funcCombo_ = nullptr;
    QLabel* metaLbl_ = nullptr;

    QStackedWidget* stack_ = nullptr;
    QLabel* emptyLbl_ = nullptr;
    QTableWidget* singleFlatTable_ = nullptr;
    QTableWidget* singleDualTable_ = nullptr;
    QSplitter* diffSplit_ = nullptr;
    QTableWidget* diffLeftTable_ = nullptr;
    QTableWidget* diffRightTable_ = nullptr;
    QLabel* diffLeftHdr_ = nullptr;
    QLabel* diffRightHdr_ = nullptr;
};

} // namespace cviz
