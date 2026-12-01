#include "LUTCustomizerDialog.h"

#include <QVBoxLayout>

using namespace Qt::StringLiterals;

LUTCustomizerDialog::LUTCustomizerDialog(QWidget *parent)
    : QDialog(parent), m_editor(new LUTCustomizerWidget(this))
{
    this->setWindowTitle(u"LUT Customizer"_s);
    this->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_editor);
    this->resize(324, 441);

    QObject::connect(m_editor, &LUTCustomizerWidget::lutUpdated, this,
                     &LUTCustomizerDialog::lutUpdated);
    // Close was the dialog's reject(): it closes (and, with WA_DeleteOnClose, goes).
    QObject::connect(m_editor, &LUTCustomizerWidget::closeRequested, this, &QDialog::reject);
}
