#ifndef MeasurementPropertiesBlock_h
#define MeasurementPropertiesBlock_h

#include "MeasurementStyle.h"
#include "ToolParamBlock.h"

#include <QPointer>

class QCheckBox;
class QLabel;
class RegionStyleEditor;

// ---------------------------------------------------------------------------
// MeasurementPropertiesBlock (issue #964)
//
// The look of one ruler or angle, in the right Inspector's Parameters tab: colour, line width,
// line style and the size of its reading (RegionStyleEditor in its measurement form, the one
// editor of a region's and an annotation's style), then bold and halo of the reading. The
// annotation's block (AnnotationPropertiesBlock) has the same shape; a measurement has no text
// and no head, so it is a block of its own rather than a mode of that one.
//
// Edits apply as they are made (measurementEdited), so the image follows. The window keeps the
// measurement: the block holds a copy and its id.
// ---------------------------------------------------------------------------
class MeasurementPropertiesBlock : public ToolParamBlock
{
    Q_OBJECT

public:
    explicit MeasurementPropertiesBlock(QWidget *parent = nullptr);

    /// Show the measurement @p id, named @p name ("Ruler 1"), with its style. Does not emit
    /// measurementEdited.
    void showMeasurement(int id, const QString &name, const visivo::meas::MeasurementStyle &style);
    int measurementId() const { return m_id; }

signals:
    /// The user changed a style field of measurement @p id.
    void measurementEdited(int id, const visivo::meas::MeasurementStyle &style);
    /// The Close button: the window takes the block off the Inspector and deletes it.
    void closeRequested();

private:
    void emitEdited();

    int m_id{ 0 };
    bool m_filling{ false };
    QPointer<QLabel> m_name;
    QPointer<RegionStyleEditor> m_editor;
    QPointer<QCheckBox> m_bold;
    QPointer<QCheckBox> m_halo;
};

#endif   // MeasurementPropertiesBlock_h
