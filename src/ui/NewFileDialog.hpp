#pragma once

#include "backend/WorkspaceManager.hpp"

#include <QComboBox>
#include <QDialog>
#include <QLineEdit>

namespace cviz {

class NewFileDialog final : public QDialog {
    Q_OBJECT
public:
    explicit NewFileDialog(const QVector<StarterTemplate>& templates, QWidget* parent = nullptr);

    QString fileName() const;
    QString templateId() const;

private:
    QLineEdit* nameEdit_ = nullptr;
    QComboBox* tplCombo_ = nullptr;
};

} // namespace cviz
