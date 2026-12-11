#include "ui/NewFileDialog.hpp"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace cviz {

NewFileDialog::NewFileDialog(const QVector<StarterTemplate>& templates, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("New C / C++ File in workspace/");
    resize(420, 190);

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();

    nameEdit_ = new QLineEdit(this);
    nameEdit_->setPlaceholderText("e.g. avl_practice.c or graph_dfs.cpp");

    tplCombo_ = new QComboBox(this);
    for (const auto& t : templates) {
        tplCombo_->addItem(t.label, t.id);
    }

    form->addRow("File name:", nameEdit_);
    form->addRow("Template:", tplCombo_);
    root->addLayout(form);

    auto* hint = new QLabel("Creates a file in workspace/ that you can edit here or in an external editor.", this);
    hint->setObjectName("MutedLabel");
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(btns, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(btns);

    nameEdit_->setFocus();
}

QString NewFileDialog::fileName() const {
    return nameEdit_->text().trimmed();
}

QString NewFileDialog::templateId() const {
    return tplCombo_->currentData().toString();
}

} // namespace cviz
