#include "LUTCustomizerDialog.h"

#include <QVBoxLayout>

using namespace Qt::StringLiterals;

// A tool window of the viewer it is parented to: it stays above that viewer (macOS drops a
// plain dialog behind its parent on a click there), and showing it brings up the viewer's own
// group only, not the Data Hub or another window of the application.
LUTCustomizerDialog::LUTCustomizerDialog(QWidget *parent)
    : QDialog(parent, Qt::Tool | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
      m_editor(new LUTCustomizerWidget(this))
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
