#include "RegionStyleEditor.h"

#include "AnnotationStyle.h"
#include "MeasurementStyle.h"

#include <QCheckBox>
#include <QColor>
#include "ColourSheet.h"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

using namespace Qt::StringLiterals;
using namespace visivo::regions;

namespace {

/// The cyan the drawing tools use for a region with no colour of its own
/// (RegionListOverlay::colour).
const QColor kDefaultColour(51, 230, 255);

/// ds9's colours that Qt and matplotlib read the same way, written as their
/// names so a ds9 file stays readable. Not "green": ds9 means #00ff00 by it,
/// Qt and matplotlib #008000, so a picked #00ff00 is written as hex.
struct Ds9Colour
{
    const char *name;
    int r, g, b;
};
constexpr Ds9Colour kDs9Colours[] = { { "white", 255, 255, 255 }, { "black", 0, 0, 0 },
                                      { "red", 255, 0, 0 },       { "blue", 0, 0, 255 },
                                      { "cyan", 0, 255, 255 },    { "magenta", 255, 0, 255 },
                                      { "yellow", 255, 255, 0 } };

}   // namespace

QString RegionStyleEditor::colourName(const QColor &c)
{
    for (const Ds9Colour &d : kDs9Colours)
        if (c.red() == d.r && c.green() == d.g && c.blue() == d.b)
            return QString::fromLatin1(d.name);
    return c.name(QColor::HexRgb);
}

RegionStyleEditor::RegionStyleEditor(bool multiple, QWidget *parent, For use)
    : QWidget(parent), m_multiple(multiple)
{
    const bool note = use == For::Annotation;
    const bool meas = use == For::Measurement;
    const bool own = note || meas;   // not a region: no label to show or hide
    m_use = use;
    m_defaultColour = note ? QColor(visivo::annot::kDefaultColourName)
                           : meas ? QColor(visivo::meas::kDefaultLineColourName) : kDefaultColour;
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    // A row too wide for "label | field" drops its field under the label, whole,
    // rather than being cut at the edge: the editor sits in the 320 px Inspector
    // as well as in Preferences.
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    // A row label: plain, or the check box that says the field is to change.
    const auto rowLabel = [&](const QString &text, QPointer<QCheckBox> &tick,
                              const QList<QWidget *> &fields) -> QWidget * {
        if (!m_multiple)
            return new QLabel(text, this);
        tick = new QCheckBox(text, this);
        for (QWidget *f : fields)
            f->setEnabled(false);
        connect(tick, &QCheckBox::toggled, this, [this, fields](bool on) {
            for (QWidget *f : fields)
                f->setEnabled(on);
            if (!m_filling)
                emit edited();
        });
        return tick;
    };

    auto *colourRow = new QWidget(this);
    auto *cl = new QHBoxLayout(colourRow);
    cl->setContentsMargins(0, 0, 0, 0);
    m_colour = new QPushButton(colourRow);
    m_colour->setToolTip(note ? u"Colour of the text and the arrow."_s
                              : meas ? u"Colour of the line and of its reading."_s
                              : u"Colour of the outline and the label. Written to ds9 and CRTF "
                                u"files as color=."_s);
    m_colourDefault = new QPushButton(u"Default"_s, colourRow);
    m_colourDefault->setToolTip(u"Draw with the viewer's own colour."_s);
    cl->addWidget(m_colour, 1);
    cl->addWidget(m_colourDefault);
    form->addRow(rowLabel(u"Colour"_s, m_colourTick, { colourRow }), colourRow);

    m_width = new QDoubleSpinBox(this);
    m_width->setRange(0.0, kMaxLineWidth);
    m_width->setDecimals(1);
    m_width->setSingleStep(0.5);
    m_width->setSuffix(u" px"_s);
    m_width->setSpecialValueText(u"Default"_s);
    m_width->setKeyboardTracking(false);
    m_width->setToolTip(note ? u"Width of the arrow's line in screen pixels."_s
                             : meas ? u"Width of the line in screen pixels."_s
                             : u"Width of the outline in screen pixels (ds9 width=, CRTF "
                               u"linewidth=). The selected region is drawn a little wider."_s);
    form->addRow(rowLabel(note ? u"Arrow width"_s : u"Line width"_s, m_widthTick, { m_width }),
                 m_width);

    m_line = new QComboBox(this);
    for (LineStyle s : { LineStyle::Solid, LineStyle::Dashed, LineStyle::Dotted }) {
        QString name = lineStyleName(s);
        name[0] = name[0].toUpper();
        m_line->addItem(name, static_cast<int>(s));
    }
    m_line->setToolTip(note ? u"Solid, dashed or dotted arrow."_s
                            : meas ? u"Solid, dashed or dotted line."_s
                            : u"Solid, dashed or dotted (ds9 dash= and dashlist=, CRTF "
                              u"linestyle=)."_s);
    form->addRow(rowLabel(note ? u"Arrow line"_s : u"Line style"_s, m_lineTick, { m_line }),
                 m_line);

    m_show = new QCheckBox(u"Show the name"_s, this);
    m_show->setToolTip(u"Draws the region's name above it (its label in ds9 and CRTF files) on the views "
                       u"and in the publication figure."_s);
    // An annotation is its own text: there is no label to show. The box stays (read() and
    // setStyle() touch it) but is not in the form.
    if (own)
        m_show->hide();
    else
        form->addRow(rowLabel(u"Label"_s, m_showTick, { m_show }), m_show);

    m_labelSize = new QSpinBox(this);
    m_labelSize->setRange(0, kMaxLabelSize);
    // The window draws an annotation's text in screen pixels; a label is in points.
    m_labelSize->setSuffix(own ? u" px"_s : u" pt"_s);
    m_labelSize->setSpecialValueText(u"Default"_s);
    m_labelSize->setKeyboardTracking(false);
    m_labelSize->setToolTip(note ? u"Size of the text in screen pixels. The figure draws it in points at print "
                                   u"size."_s
                                 : meas ? u"Size of the reading (the distance or the angle) in screen pixels."_s
                                 : u"Size of the label (ds9 font=, CRTF fontsize=)."_s);
    form->addRow(rowLabel(note ? u"Font size"_s : u"Label size"_s, m_sizeTick, { m_labelSize }),
                 m_labelSize);

    connect(m_colour, &QPushButton::clicked, this, &RegionStyleEditor::chooseColour);
    connect(m_colourDefault, &QPushButton::clicked, this, [this]() {
        m_style.color.clear();
        updateColourButton();
        emit edited();
    });
    connect(m_width, &QDoubleSpinBox::valueChanged, this, &RegionStyleEditor::read);
    connect(m_line, &QComboBox::currentIndexChanged, this, &RegionStyleEditor::read);
    connect(m_show, &QCheckBox::toggled, this, &RegionStyleEditor::read);
    connect(m_labelSize, &QSpinBox::valueChanged, this, &RegionStyleEditor::read);
    setStyle(RegionStyle());
}

void RegionStyleEditor::setStyle(const RegionStyle &style)
{
    m_filling = true;
    m_style = style;
    m_width->setValue(style.lineWidth);
    const int i = m_line->findData(static_cast<int>(style.lineStyle));
    m_line->setCurrentIndex(i >= 0 ? i : 0);
    m_show->setChecked(style.showLabel);
    m_labelSize->setValue(style.labelSize);
    updateColourButton();
    if (m_multiple)
        for (QCheckBox *t : { m_colourTick.data(), m_widthTick.data(), m_lineTick.data(),
                              m_showTick.data(), m_sizeTick.data() })
            if (t)
                t->setChecked(false);
    m_filling = false;
}

void RegionStyleEditor::setLineFieldsVisible(bool visible)
{
    if (auto *form = qobject_cast<QFormLayout *>(layout()))
        for (QWidget *field : { static_cast<QWidget *>(m_width.data()),
                                static_cast<QWidget *>(m_line.data()) })
            form->setRowVisible(field, visible);
}

void RegionStyleEditor::read()
{
    if (m_filling)
        return;
    m_style.lineWidth = m_width->value();
    m_style.lineStyle = static_cast<LineStyle>(m_line->currentData().toInt());
    m_style.showLabel = m_show->isChecked();
    m_style.labelSize = m_labelSize->value();
    emit edited();
}

bool RegionStyleEditor::ticked(const QCheckBox *box) const
{
    return !m_multiple || (box && box->isChecked());
}

StyleChange RegionStyleEditor::changes() const
{
    StyleChange c;
    if (ticked(m_colourTick))
        c.color = m_style.color;
    if (ticked(m_widthTick))
        c.lineWidth = m_style.lineWidth;
    if (ticked(m_lineTick))
        c.lineStyle = m_style.lineStyle;
    if (ticked(m_showTick))
        c.showLabel = m_style.showLabel;
    if (ticked(m_sizeTick))
        c.labelSize = m_style.labelSize;
    return c;
}

void RegionStyleEditor::chooseColour()
{
    const QColor start = QColor(m_style.color).isValid() ? QColor(m_style.color) : m_defaultColour;
    const QColor c = visivo::runColourSheet(this, start,
                                                 m_use == For::Annotation ? u"Annotation colour"_s
                                                 : m_use == For::Measurement ? u"Measurement colour"_s
                                                                             : u"Region colour"_s);
    if (!c.isValid())
        return;
    m_style.color = colourName(c);
    updateColourButton();
    if (m_multiple && m_colourTick)
        m_colourTick->setChecked(true);
    emit edited();
}

void RegionStyleEditor::updateColourButton()
{
    const QColor c(m_style.color);
    const bool own = !m_style.color.isEmpty() && c.isValid();
    QPixmap swatch(16, 16);
    swatch.fill(own ? c : m_defaultColour);
    m_colour->setIcon(QIcon(swatch));
    m_colour->setText(own ? m_style.color : u"Default"_s);
}
