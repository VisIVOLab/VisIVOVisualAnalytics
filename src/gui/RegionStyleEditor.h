#ifndef RegionStyleEditor_h
#define RegionStyleEditor_h

// RegionStyleEditor.h
// The fields of a region's style (#583): colour, line width, line style, label
// size and whether the label is shown. One widget for the three places that
// set a style: a single region's Properties, the Properties of a multi-
// selection, and the default style of new regions in Preferences.
//
// In the multi-selection form each field has a check box in front of it and
// only the ticked ones are changed (changes()), so regions that differ in a
// field keep what they have until the user says otherwise.

#include "RegionModel.h"

#include <QColor>
#include <QPointer>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QPushButton;
class QSpinBox;

class RegionStyleEditor : public QWidget
{
    Q_OBJECT

public:
    /// What the fields are for: a region's outline and label, or an annotation (#949), whose
    /// "line" is its arrow and whose "label size" is its font size, and which has no label
    /// to show or hide.
    ///< A ruler or an angle (#964) is like an annotation, but its "line" is the measurement's
    ///< and its "label size" is the size of its reading.
    enum class For { Region, Annotation, Measurement };

    /// @p multiple: the fields carry a check box and edit a selection.
    explicit RegionStyleEditor(bool multiple = false, QWidget *parent = nullptr,
                               For use = For::Region);

    /// Show @p style. In the multiple form no field is ticked.
    void setStyle(const visivo::regions::RegionStyle &style);
    /// What the fields say now.
    visivo::regions::RegionStyle style() const { return m_style; }
    /// The fields the user ticked (multiple form); every field otherwise.
    visivo::regions::StyleChange changes() const;

    /// Show or hide the line width and line style rows (the annotation form: a note has no
    /// arrow, so no line).
    void setLineFieldsVisible(bool visible);

    /// "red" for one of ds9's eight colours, "#rrggbb" for any other: what a
    /// region file reads back as the same colour.
    static QString colourName(const QColor &c);

signals:
    /// The user changed a field (never from setStyle).
    void edited();

private:
    void chooseColour();
    void updateColourButton();
    void read();
    bool ticked(const QCheckBox *box) const;

    bool m_multiple;
    For m_use{ For::Region };
    QColor m_defaultColour;   ///< what "Default" draws: the region cyan, the annotation yellow, the ruler orange
    bool m_filling{ false };
    visivo::regions::RegionStyle m_style;
    QPointer<QPushButton> m_colour;
    QPointer<QPushButton> m_colourDefault;
    QPointer<QDoubleSpinBox> m_width;
    QPointer<QComboBox> m_line;
    QPointer<QCheckBox> m_show;
    QPointer<QSpinBox> m_labelSize;
    QPointer<QCheckBox> m_colourTick, m_widthTick, m_lineTick, m_showTick, m_sizeTick;
};

#endif   // RegionStyleEditor_h
