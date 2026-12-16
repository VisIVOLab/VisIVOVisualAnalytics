#ifndef AnnotationPropertiesBlock_h
#define AnnotationPropertiesBlock_h

#include "AnnotationStyle.h"
#include "ToolParamBlock.h"

#include <QPointer>

class QCheckBox;
class QDoubleSpinBox;
class QLineEdit;
class RegionStyleEditor;

// ---------------------------------------------------------------------------
// AnnotationPropertiesBlock (issue #949)
//
// The words and the look of one text or arrow annotation, in the right Inspector's
// Parameters tab: the text, then the style the figure and the window both draw (colour,
// font size, bold, halo, and for an arrow its width, line and head size). The colour, width,
// line and size fields are RegionStyleEditor's, the one editor of a region's style, in its
// annotation form; the block adds the text, bold, halo and head size.
//
// Edits apply as they are made (annotationEdited), so the image follows. The window keeps
// the annotation: the block holds a copy and a way to tell which one (its id).
// ---------------------------------------------------------------------------
class AnnotationPropertiesBlock : public ToolParamBlock
{
    Q_OBJECT

public:
    explicit AnnotationPropertiesBlock(QWidget *parent = nullptr);

    /// Show the annotation @p id: its text, whether it is an arrow, and its style. Does not
    /// emit annotationEdited.
    void showAnnotation(int id, bool isArrow, const QString &text,
                        const visivo::annot::AnnotationStyle &style);
    int annotationId() const { return m_id; }

signals:
    /// The user changed the text or a style field of annotation @p id.
    void annotationEdited(int id, const QString &text, const visivo::annot::AnnotationStyle &style);
    /// The Close button: the window takes the block off the Inspector and deletes it.
    void closeRequested();

private:
    void emitEdited();

    int m_id{ 0 };
    bool m_filling{ false };
    bool m_isArrow{ false };
    QString m_lastText;   ///< the last words a note had; an emptied field goes back to them
    QPointer<QLineEdit> m_text;
    QPointer<RegionStyleEditor> m_editor;
    QPointer<QCheckBox> m_bold;
    QPointer<QCheckBox> m_halo;
    QPointer<QDoubleSpinBox> m_head;
};

#endif   // AnnotationPropertiesBlock_h
