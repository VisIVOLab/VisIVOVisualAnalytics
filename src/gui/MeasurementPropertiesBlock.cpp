#include "MeasurementPropertiesBlock.h"

#include "RegionStyleEditor.h"

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>

using namespace Qt::StringLiterals;
using visivo::meas::MeasurementStyle;

MeasurementPropertiesBlock::MeasurementPropertiesBlock(QWidget *parent) : ToolParamBlock(parent)
{
    setWindowTitle(u"Measurement Properties"_s);
    // As a tool window (a window without an Inspector) the X deletes it; in the Inspector
    // nothing ever closes it but Close.
    setAttribute(Qt::WA_DeleteOnClose);

    addSection(u"Measurement"_s);
    m_name = new QLabel(this);
    addRow(u"Name"_s, m_name);

    addSection(u"Style"_s);
    m_editor = new RegionStyleEditor(false, this, RegionStyleEditor::For::Measurement);
    addWidget(m_editor);

    m_bold = new QCheckBox(u"Bold"_s, this);
    m_halo = new QCheckBox(u"Halo"_s, this);
    m_halo->setToolTip(u"A shadow behind the reading, so it reads on any image."_s);
    addRow(QString(), m_bold);
    addRow(QString(), m_halo);

    QPushButton *close = addButton(u"Close"_s);
    connect(close, &QPushButton::clicked, this, &MeasurementPropertiesBlock::closeRequested);

    connect(m_editor, &RegionStyleEditor::edited, this, &MeasurementPropertiesBlock::emitEdited);
    connect(m_bold, &QCheckBox::toggled, this, &MeasurementPropertiesBlock::emitEdited);
    connect(m_halo, &QCheckBox::toggled, this, &MeasurementPropertiesBlock::emitEdited);
}

void MeasurementPropertiesBlock::showMeasurement(int id, const QString &name,
                                                 const MeasurementStyle &style)
{
    m_filling = true;
    m_id = id;
    m_name->setText(name);
    m_editor->setStyle(style.look);
    m_bold->setChecked(style.bold);
    m_halo->setChecked(style.halo);
    m_filling = false;
}

void MeasurementPropertiesBlock::emitEdited()
{
    if (m_filling || m_id <= 0)
        return;
    MeasurementStyle s;
    s.look = m_editor->style();
    s.look.showLabel = false;
    s.bold = m_bold->isChecked();
    s.halo = m_halo->isChecked();
    emit measurementEdited(m_id, s);
}
