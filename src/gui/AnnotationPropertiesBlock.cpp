#include "AnnotationPropertiesBlock.h"

#include "RegionStyleEditor.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QPushButton>

using namespace Qt::StringLiterals;
using visivo::annot::AnnotationStyle;

AnnotationPropertiesBlock::AnnotationPropertiesBlock(QWidget *parent) : ToolParamBlock(parent)
{
    setWindowTitle(u"Annotation Properties"_s);
    // As a tool window (a window without an Inspector) the X deletes it; in the Inspector
    // nothing ever closes it but Close.
    setAttribute(Qt::WA_DeleteOnClose);

    addSection(u"Annotation"_s);
    m_text = new QLineEdit(this);
    m_text->setClearButtonEnabled(true);
    addRow(u"Text"_s, m_text);

    addSection(u"Style"_s);
    m_editor = new RegionStyleEditor(false, this, RegionStyleEditor::For::Annotation);
    addWidget(m_editor);

    m_bold = new QCheckBox(u"Bold"_s, this);
    m_halo = new QCheckBox(u"Halo"_s, this);
    m_halo->setToolTip(u"A dark or light shadow behind the text, so it reads on any image. "
                       u"The figure draws it as an outline."_s);
    m_head = new QDoubleSpinBox(this);
    m_head->setRange(0.0, visivo::annot::kMaxHeadSize);
    m_head->setDecimals(1);
    m_head->setSuffix(u" px"_s);
    m_head->setSpecialValueText(u"Default"_s);
    m_head->setKeyboardTracking(false);
    m_head->setToolTip(u"Length of the arrow's head in image pixels: it grows with the zoom, "
                       u"as the arrow does."_s);
    addRow(QString(), m_bold);
    addRow(QString(), m_halo);
    addRow(u"Head size"_s, m_head);

    QPushButton *close = addButton(u"Close"_s);
    connect(close, &QPushButton::clicked, this, &AnnotationPropertiesBlock::closeRequested);

    connect(m_text, &QLineEdit::textEdited, this, &AnnotationPropertiesBlock::emitEdited);
    // A note cannot be left with no words: the field goes back to the last ones, with a hint.
    connect(m_text, &QLineEdit::editingFinished, this, [this]() {
        if (m_filling || m_isArrow || !m_text->text().trimmed().isEmpty())
            return;
        m_text->setText(m_lastText);
        setStatus(u"A text annotation needs words: delete the annotation to remove it."_s, true);
    });
    connect(m_editor, &RegionStyleEditor::edited, this, &AnnotationPropertiesBlock::emitEdited);
    connect(m_bold, &QCheckBox::toggled, this, &AnnotationPropertiesBlock::emitEdited);
    connect(m_halo, &QCheckBox::toggled, this, &AnnotationPropertiesBlock::emitEdited);
    connect(m_head, &QDoubleSpinBox::valueChanged, this, &AnnotationPropertiesBlock::emitEdited);
}

void AnnotationPropertiesBlock::showAnnotation(int id, bool isArrow, const QString &text,
                                               const AnnotationStyle &style)
{
    m_filling = true;
    m_id = id;
    m_isArrow = isArrow;
    m_lastText = text;
    setStatus(QString());
    m_text->setText(text);
    m_editor->setStyle(style.look);
    m_bold->setChecked(style.bold);
    m_halo->setChecked(style.halo);
    m_head->setValue(style.headSize);
    // The arrow's fields mean nothing for a note.
    setRowVisible(m_head, isArrow);
    m_editor->setLineFieldsVisible(isArrow);
    m_filling = false;
}

void AnnotationPropertiesBlock::emitEdited()
{
    if (m_filling || m_id <= 0)
        return;
    AnnotationStyle s;
    s.look = m_editor->style();
    s.look.showLabel = false;
    s.bold = m_bold->isChecked();
    s.halo = m_halo->isChecked();
    s.headSize = m_head->value();
    // While the words of a note are emptied (before typing others) nothing is applied.
    const QString words = visivo::annot::acceptedText(m_isArrow, m_text->text(), m_lastText);
    if (!words.isEmpty() || m_isArrow)
        m_lastText = words;
    setStatus(QString());
    emit annotationEdited(m_id, words, s);
}
