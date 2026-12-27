#include "PvDiagramWidget.h"
#include "PlotColourBar.h"

#include "ColorMaps.h"
#include "ContourLayer.h"
#include "FileSheet.h"
#include "FlowLayout.h"
#include "PvDisplay.h"
#include "PvPathGeometry.h"
#include "qcustomplot.h"
#include "theme/VisivoTheme.h"

#include <QFileDialog>
#include <QStandardPaths>
#include <QFileInfo>
#include <QBoxLayout>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QLineEdit>
#include <QDoubleValidator>
#include <QPushButton>
#include <QSignalBlocker>
#include <QScopeGuard>
#include <QGuiApplication>
#include <QScreen>
#include <QScrollArea>
#include <QSpinBox>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <vtkFloatArray.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkSmartPointer.h>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace vc = visivo::contours;

// ── Theme accessors ───────────────────────────────────────────────────────────
// Use VisivoTheme tokens so the PV window shares the exact same surface ramp
// as ToolResultDialog (Noise / Stack / Region info dialogs). Hardcoded hex
// codes are deliberately gone — they used to drift from the global theme.
namespace {
QString tBg()         { return QString::fromLatin1(VisivoTheme::kSurface()); }
QString tHeaderBg()   { return QString::fromLatin1(VisivoTheme::kSurfaceContainerLow()); }
QString tBorder()     { return QString::fromLatin1(VisivoTheme::kOutline()); }
QString tTitle()      { return QString::fromLatin1(VisivoTheme::kOnSurface()); }
QString tKey()        { return QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()); }
QString tValue()      { return QString::fromLatin1(VisivoTheme::kOnSurface()); }
QString tGroupTitle() { return QString::fromLatin1(VisivoTheme::kPrimary()); }

/// The header band: its groups stand side by side while each has the room its text
/// needs, and one above the other when the pane is narrower (a PV pane of a
/// four-pane cube view is a quarter of the window). It asks for the width of its
/// widest group, not of all of them, so the pane can be that narrow.
class PvHeaderFrame : public QFrame
{
public:
    using QFrame::QFrame;

    void setRow(QBoxLayout *row, const QList<QWidget *> &groups)
    {
        m_row = row;
        m_groups = groups;
    }

    QSize minimumSizeHint() const override
    {
        QSize size = QFrame::minimumSizeHint();
        int widest = 0;
        for (const QWidget *g : m_groups)
            widest = std::max(widest, g->minimumSizeHint().width());
        const QMargins m = m_row ? m_row->contentsMargins() : QMargins();
        size.setWidth(widest + m.left() + m.right());
        return size;
    }

    /// Decide again whether the groups fit side by side: after a resize, and after
    /// new text in a group (which changes what it needs without a resize).
    void arrange(int forWidth = -1)
    {
        if (!m_row)
            return;
        const int available = forWidth >= 0 ? forWidth : width();
        // Measured as if side by side, whatever the row is now: stacked, the values
        // stand under their keys and ask for less, which would flip the row back and
        // forth at the edge.
        const auto setLook = [this](QBoxLayout::Direction d) {
            m_row->setDirection(d);
            for (QWidget *g : std::as_const(m_groups))
                if (auto *form = qobject_cast<QFormLayout *>(g->layout()))
                    form->setRowWrapPolicy(d == QBoxLayout::TopToBottom ? QFormLayout::WrapAllRows
                                                                        : QFormLayout::WrapLongRows);
        };
        const QBoxLayout::Direction before = m_row->direction();
        if (before != QBoxLayout::LeftToRight)
            setLook(QBoxLayout::LeftToRight);
        int need = 0;
        for (const QWidget *g : std::as_const(m_groups))
            need += g->minimumSizeHint().width() + m_row->spacing();
        const QMargins m = m_row->contentsMargins();
        need += m.left() + m.right() - m_row->spacing();
        // One above the other, each value stands under its key and has the whole
        // box to wrap in; side by side, only a value too long for its line does.
        const auto direction = available < need ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        if (direction != QBoxLayout::LeftToRight)
            setLook(direction);
        if (direction != before) {
            m_row->invalidate();
            updateGeometry();
        }
    }

    /// The height the groups need in a band @p width wide, in the arrangement that
    /// width gets: what the pane must give the header so that no line is squeezed.
    int heightFor(int width)
    {
        if (!m_row)
            return 0;
        arrange(width);
        return m_row->minimumHeightForWidth(width);
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QFrame::resizeEvent(event);
        arrange();
    }

private:
    QBoxLayout *m_row = nullptr;
    QList<QWidget *> m_groups;
};

/// A colour map of the registry as a QCustomPlot gradient, with the stretch's
/// exponent (the maps' rule: the colour at t^exponent). The one place a
/// registry map becomes a gradient, so the diagram and its bar cannot disagree.
QCPColorGradient gradientOf(const QString &name, double exponent)
{
    vtkNew<vtkLookupTable> lut;
    ColorMaps::SetColorMap(lut, name.toStdString());
    std::vector<visivo::pvdisplay::Rgb> table;
    const vtkIdType n = lut->GetNumberOfTableValues();
    table.reserve(std::size_t(n));
    for (vtkIdType i = 0; i < n; ++i) {
        double rgba[4];
        lut->GetTableValue(i, rgba);
        table.push_back({ static_cast<unsigned char>(std::lround(255.0 * rgba[0])),
                          static_cast<unsigned char>(std::lround(255.0 * rgba[1])),
                          static_cast<unsigned char>(std::lround(255.0 * rgba[2])) });
    }
    QCPColorGradient gradient;
    gradient.clearColorStops();
    for (const auto &stop : visivo::pvdisplay::gradientStops(table, exponent))
        gradient.setColorStopAt(stop.position,
                                QColor(stop.colour[0], stop.colour[1], stop.colour[2]));
    return gradient;
}

/// The least height of the diagram's own area (inside its axes), on screen and in a file
/// (its width follows the pane's, which is never as narrow as it is short).
constexpr int kMinAxisRectHeight = 80;
// Clear space kept on each side of an x tick label, so one never touches the next.
constexpr int kMinTickLabelGap = 8;
/// The size an exported image is laid out at when the window is smaller: a PV diagram
/// squeezed into a short pane must still export with readable axes.
constexpr int kMinExportWidth = 720;
constexpr int kMinExportHeight = 480;

/// A popup that holds one part of the chrome (the path details, the second strip of
/// the footer) in a pane too short to show it in the layout.
QFrame *newPopup(QWidget *owner, const QMargins &margins)
{
    auto *popup = new QFrame(owner, Qt::Popup);
    popup->setObjectName(u"pvDiagramPopup"_s);
    popup->setStyleSheet(u"QFrame#pvDiagramPopup { background: %1; border: 1px solid %2; }"_s
                                 .arg(tHeaderBg(), tBorder()));
    auto *column = new QVBoxLayout(popup);
    column->setContentsMargins(margins);
    column->setSpacing(0);
    return popup;
}

/// Show @p popup (its size already set) as wide as the pane, above or below @p anchor,
/// moved onto the screen if it would stand over its edge.
void popUpAt(QFrame *popup, const QWidget *pane, const QWidget *anchor, bool above)
{
    const QRect avail = pane->screen()->availableGeometry();
    QPoint at = above ? anchor->mapToGlobal(QPoint(0, -popup->height()))
                      : anchor->mapToGlobal(QPoint(0, anchor->height()));
    at.setX(pane->mapToGlobal(QPoint(0, 0)).x());
    at.setX(std::clamp(at.x(), avail.left(), std::max(avail.left(), avail.right() - popup->width() + 1)));
    at.setY(std::clamp(at.y(), avail.top(), std::max(avail.top(), avail.bottom() - popup->height() + 1)));
    popup->move(at);
    popup->show();
}

/// More segments than this are not drawn: a contour of noise, mostly.
constexpr std::size_t kMaxContourSegments = 1'500'000;
}

/// What the contours of the diagram need on the VTK side: the shared layer,
/// which is not on any renderer here, and the image it contours.
struct PvDiagramWidget::ContourState
{
    ContourLayer layer;
    vtkSmartPointer<vtkImageData> image;
};

// ─────────────────────────────────────────────────────────────────────────────

PvDiagramWidget::PvDiagramWidget(QWidget *parent)
    : QWidget(parent)
    , m_colourMap(QString::fromStdString(ColorMaps::DefaultColorMap))
    , m_contourState(std::make_unique<ContourState>())
    , plot(new QCustomPlot(this))
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowFlag(Qt::Window);
    this->setWindowTitle(u"PV Diagram"_s);
    this->resize(960, 700);
    this->setStyleSheet(u"PvDiagramWidget { background: %1; }"_s.arg(tBg()));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ── Compact header ────────────────────────────────────────────────────────
    buildHeaderUi();    // creates and inserts m_headerWidget into 'root'
    // (buildHeaderUi adds itself to the layout — see below)

    // Separate call so we can use 'root' cleanly.
    // The header frame is created inside buildHeaderUi and added to this widget.
    // Here we just add the plot below.
    this->plot->setObjectName(u"pvDiagramPlot"_s);
    root->addWidget(this->plot, 1);

    // ── Footer: path controls + exports ───────────────────────────────────────
    // The path is edited on the image (drag a vertex, drag the path to move it,
    // Shift-drag to rotate) and the diagram follows; width and the curve shape
    // live here, inline, so changing them never interrupts with a dialog.
    auto *footer = new QFrame(this);
    m_footer = footer;
    // By object name: a bare "QFrame" selector also styles the QLabels inside
    // (QLabel is a QFrame) and drew a border over the Width label.
    footer->setObjectName(u"pvDiagramFooter"_s);
    footer->setStyleSheet(u"QFrame#pvDiagramFooter { background: %1; border-top: 1px solid %2; }"
                          u"QCheckBox { color: %3; font-size: 11px; background: transparent; spacing: 6px; }"
                          u"QCheckBox::indicator { width: 13px; height: 13px; border: 1px solid %4;"
                          u" border-radius: 3px; background: %1; }"
                          u"QCheckBox::indicator:checked { background: %5; border-color: %5; }"_s
                                  .arg(tHeaderBg(), tBorder(), tValue(), tKey(), tGroupTitle()));
    auto *footerColumn = new QVBoxLayout(footer);
    footerColumn->setContentsMargins(12, 8, 12, 8);
    footerColumn->setSpacing(6);
    // One strip that wraps: in a quarter of the window the controls take a second
    // line rather than being cut. Items that belong together (a label and its
    // field) sit in a group, which wraps as one.
    // The main strip is always there; the rest (exports, range, regions) is a second
    // strip in a box of its own, which a short pane keeps behind "More".
    auto *footerFlow = new FlowLayout(nullptr, 10, 6);
    m_footerMainFlow = footerFlow;
    footerColumn->addLayout(footerFlow);
    // The second strip: in the footer while the pane has room, in a popup the "More"
    // button opens when it has not (a strip taking layout space would eat the diagram).
    m_footerMore = new QWidget(footer);
    m_footerMore->setObjectName(u"pvDiagramFooterMore"_s);
    auto *moreColumn = new QVBoxLayout(m_footerMore);
    moreColumn->setContentsMargins(0, 0, 0, 0);
    m_footerMoreFlow = new FlowLayout(nullptr, 10, 6);
    moreColumn->addLayout(m_footerMoreFlow);
    footerColumn->addWidget(m_footerMore);
    m_footerPopup = newPopup(this, QMargins(13, 9, 13, 9));
    const auto makeGroup = [footer](FlowLayout *flow, std::initializer_list<QWidget *> parts) {
        auto *group = new QWidget(footer);
        auto *row = new QHBoxLayout(group);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(8);
        for (QWidget *part : parts) {
            part->setParent(group);
            row->addWidget(part);
        }
        flow->addWidget(group);
        return group;
    };

    auto *widthLabel = new QLabel(u"Width"_s, footer);
    widthLabel->setStyleSheet(u"color: %1; font-size: 11px; background: transparent;"_s.arg(tKey()));
    m_widthSpin = new QSpinBox(footer);
    m_widthSpin->setRange(1, 99);
    m_widthSpin->setSuffix(u" px"_s);
    m_widthSpin->setKeyboardTracking(false);
    m_widthSpin->setToolTip(u"Width of the cut across the path, averaged (cube pixels)"_s);
    // The same width on the sky: typing it here picks the nearest whole pixel
    // width (the cut is averaged over whole sample steps).
    m_widthArcsecSpin = new QDoubleSpinBox(footer);
    m_widthArcsecSpin->setRange(0.0, 99999.0);
    m_widthArcsecSpin->setDecimals(2);
    m_widthArcsecSpin->setSuffix(u" arcsec"_s);
    m_widthArcsecSpin->setKeyboardTracking(false);
    m_widthArcsecSpin->setEnabled(false);
    m_widthArcsecSpin->setToolTip(u"The same width on the sky. Type a width in arcsec: the "
                                  u"nearest whole pixel width is used."_s);
    m_smoothCheck = new QCheckBox(u"Smooth curve"_s, footer);
    m_smoothCheck->setToolTip(u"Cut along a smooth curve through the vertices instead of straight segments"_s);
    auto *btnNew = new QPushButton(u"New path"_s, footer);
    btnNew->setToolTip(u"Discard this path and draw a new one on the image"_s);
    // Each group is as wide as its widest pane allows; the same width in arcsec is
    // an item of its own, so a narrow pane puts it on the next line.
    makeGroup(footerFlow, { widthLabel, m_widthSpin });
    footerFlow->addWidget(m_widthArcsecSpin);
    footerFlow->addWidget(m_smoothCheck);
    // The tool that drew the path goes off when the path is finished; this edits it again.
    m_editPathBtn = new QPushButton(u"Edit path"_s, footer);
    m_editPathBtn->setCheckable(true);
    m_editPathBtn->setToolTip(u"Drag a vertex or the path on the image (Shift: rotate) and the "
                              u"diagram follows. Switch off to leave the path as it is"_s);
    footerFlow->addWidget(btnNew);
    // Shown only where the pane has no room for the second strip.
    m_moreToggle = new QToolButton(footer);
    m_moreToggle->setText(u"More\u2026"_s);
    m_moreToggle->setToolTip(u"Show the export, range and region controls"_s);
    m_moreToggle->setVisible(false);
    footerFlow->addWidget(m_moreToggle);
    QObject::connect(m_moreToggle, &QToolButton::clicked, this, [this]() { showFooterPopup(); });

    auto *btnFits = new QPushButton(u"Save as FITS\u2026"_s);
    btnFits->setToolTip(u"Save the PV diagram as a 2-D FITS image with WCS (offset × spectral axis) "
                        u"in the Workspace Exports"_s);
    auto *btnSave = new QPushButton(u"Save as PNG\u2026"_s);
    btnSave->setToolTip(u"Save the PV diagram as a PNG image"_s);
    m_footerMoreFlow->addWidget(m_editPathBtn);   // with the other path controls, not on the main strip
    m_footerMoreFlow->addWidget(btnFits);
    m_footerMoreFlow->addWidget(btnSave);

    // ── Second row: the part of the band the cut covers, and the path as a region.
    auto *rangeLabel = new QLabel(u"Range"_s, footer);
    rangeLabel->setStyleSheet(u"color: %1; font-size: 11px; background: transparent;"_s.arg(tKey()));
    m_rangeMode = new QComboBox(footer);
    m_rangeMode->addItem(u"Channels"_s);
    m_rangeMode->addItem(u"Axis values"_s);
    m_rangeMode->setToolTip(u"Cut only this part of the spectral band: channels (counted from 1) "
                            u"or values of the spectral axis shown. Leave a side empty for the "
                            u"end of the band."_s);
    const auto makeBound = [&](const QString &hint) {
        auto *edit = new QLineEdit(footer);
        edit->setPlaceholderText(hint);
        edit->setMaximumWidth(90);
        auto *validator = new QDoubleValidator(edit);
        validator->setNotation(QDoubleValidator::StandardNotation);
        edit->setValidator(validator);
        return edit;
    };
    m_rangeFrom = makeBound(u"from"_s);
    m_rangeTo = makeBound(u"to"_s);
    auto *btnWhole = new QPushButton(u"Whole band"_s, footer);
    btnWhole->setToolTip(u"Clear the range: cut the whole spectral band"_s);
    auto *btnRegion = new QPushButton(u"Path as region\u2026"_s, footer);
    btnRegion->setToolTip(u"Write the path (and, if you wish, the polygon of its width) as "
                          u"regions, in a ds9 or CRTF file"_s);
    auto *btnFromRegion = new QPushButton(u"Path from region"_s, footer);
    btnFromRegion->setToolTip(u"Use the selected line (or polyline) region as the PV path"_s);
    makeGroup(m_footerMoreFlow, { rangeLabel, m_rangeMode });
    makeGroup(m_footerMoreFlow, { m_rangeFrom, new QLabel(u"\u2013"_s, footer), m_rangeTo });
    m_footerMoreFlow->addWidget(btnWhole);
    m_footerMoreFlow->addWidget(btnFromRegion);
    m_footerMoreFlow->addWidget(btnRegion);

    root->addWidget(footer);
    QObject::connect(btnWhole, &QPushButton::clicked, this, [this]() {
        m_rangeFrom->clear();
        m_rangeTo->clear();
        rangeEdited();
    });
    QObject::connect(m_rangeFrom, &QLineEdit::editingFinished, this, &PvDiagramWidget::rangeEdited);
    QObject::connect(m_rangeTo, &QLineEdit::editingFinished, this, &PvDiagramWidget::rangeEdited);
    QObject::connect(m_rangeMode, &QComboBox::activated, this, [this]() { rangeEdited(); });
    QObject::connect(btnRegion, &QPushButton::clicked, this,
                     &PvDiagramWidget::exportPathAsRegionRequested);
    QObject::connect(btnFromRegion, &QPushButton::clicked, this,
                     &PvDiagramWidget::pathFromRegionRequested);
    QObject::connect(m_widthArcsecSpin, &QDoubleSpinBox::valueChanged, this,
                     [this]() { widthArcsecEdited(); });
    // Return commits the typed width even when it rounds to the value shown
    // (valueChanged then does not fire).
    QObject::connect(m_widthArcsecSpin, &QAbstractSpinBox::editingFinished, this,
                     [this]() { widthArcsecEdited(); });
    QObject::connect(btnSave, &QPushButton::clicked, this, &PvDiagramWidget::savePng);
    QObject::connect(btnFits, &QPushButton::clicked, this, &PvDiagramWidget::saveFitsRequested);
    QObject::connect(btnNew, &QPushButton::clicked, this, &PvDiagramWidget::newPathRequested);
    QObject::connect(m_editPathBtn, &QPushButton::toggled, this,
                     &PvDiagramWidget::editPathToggled);
    QObject::connect(m_widthSpin, &QSpinBox::valueChanged, this, &PvDiagramWidget::widthChanged);
    QObject::connect(m_smoothCheck, &QCheckBox::toggled, this, &PvDiagramWidget::smoothChanged);
    updateChrome();   // the first fit, at the size the window starts with

    // ── QCustomPlot setup ─────────────────────────────────────────────────────
    this->plot->plotLayout()->insertRow(0);
    this->titleElement = new QCPTextElement(this->plot, u"PV Diagram"_s);
    QFont titleFont = this->titleElement->font();
    titleFont.setPointSize(10);
    this->titleElement->setFont(titleFont);
    this->plot->plotLayout()->addElement(0, 0, this->titleElement);

    this->colorMap = new QCPColorMap(this->plot->xAxis, this->plot->yAxis);
    this->colorMap->setInterpolate(false);
    this->plot->axisRect()->setupFullAxesBox(true);
    // The picture itself keeps a size that can be read, however short the pane: the
    // header and footer make room for it (updateChrome), never the other way round.
    this->plot->axisRect()->setMinimumSize(0, kMinAxisRectHeight);
    // The colour bar: the diagram's values have a unit (BUNIT), and a colour map
    // without its scale cannot be read. The one bar of every viewer, in a strip
    // beside the plot (never over it); the plot stays in its own layout cell.
    this->colourBar = new PlotColourBar(this->plot);
    this->colourBar->follow(this->colorMap);
    QObject::connect(this->plot, &QCustomPlot::afterLayout, this, &PvDiagramWidget::fitXTickCount);

    // Apply default dark theme.
    applyPlotTheme(true);
}

PvDiagramWidget::~PvDiagramWidget() = default;

// ─────────────────────────────────────────────────────────────────────────────
// applyPlotTheme
// ─────────────────────────────────────────────────────────────────────────────

void PvDiagramWidget::applyPlotTheme(bool dark)
{
    if (dark) {
        // Plot background follows the global surface colour so the canvas
        // visually melts into the surrounding window. Axes / labels use the
        // on-surface tokens for consistency with the rest of the app.
        this->plot->setBackground(QColor(tBg()));
        if (this->colourBar)
            this->colourBar->setBackground(QColor(tBg()));
        this->plot->axisRect()->setBackground(
                QColor(QString::fromLatin1(VisivoTheme::kBackground())));
        if (this->titleElement)
            this->titleElement->setTextColor(QColor(tTitle()));
        const QColor axisLine(tBorder());
        const QColor subTick(QString::fromLatin1(VisivoTheme::kOutlineVariant()));
        const QColor tickLbl(tValue());
        const QColor axisLbl(QString::fromLatin1(VisivoTheme::kPrimary()));
        QList<QCPAxis *> axes{ this->plot->xAxis, this->plot->xAxis2,
                               this->plot->yAxis, this->plot->yAxis2 };
        for (auto *axis : axes) {
            axis->setBasePen(QPen(axisLine));
            axis->setTickPen(QPen(axisLine));
            axis->setSubTickPen(QPen(subTick));
            axis->setTickLabelColor(tickLbl);
            axis->setLabelColor(axisLbl);
        }
    } else {
        this->plot->setBackground(Qt::white);
        if (this->colourBar)
            this->colourBar->setBackground(Qt::white);
        this->plot->axisRect()->setBackground(QColor(u"#f8f8f8"_s));
        if (this->titleElement)
            this->titleElement->setTextColor(Qt::black);
        QList<QCPAxis *> axes{ this->plot->xAxis, this->plot->xAxis2,
                               this->plot->yAxis, this->plot->yAxis2 };
        for (auto *axis : axes) {
            axis->setBasePen(QPen(Qt::black));
            axis->setTickPen(QPen(Qt::black));
            axis->setSubTickPen(QPen(QColor(u"#888888"_s)));
            axis->setTickLabelColor(Qt::black);
            axis->setLabelColor(Qt::black);
        }
    }
    this->plot->replot();
}

// ─────────────────────────────────────────────────────────────────────────────
// savePng
// ─────────────────────────────────────────────────────────────────────────────

void PvDiagramWidget::savePng()
{
    // Native standalone Save dialog. Make ourselves the key window first
    // so macOS restores focus to this PV window on close — see
    // ProfileWidget::runAppModalSaveDialog for the rationale on why every
    // other (sheet, parented) variant has issues here.
    this->raise();
    this->activateWindow();
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
    QFileDialog dlg(nullptr, u"Save PV Diagram as an image"_s);
    dlg.setAcceptMode(QFileDialog::AcceptSave);
    dlg.setFileMode(QFileDialog::AnyFile);
    dlg.setDefaultSuffix(u"png"_s);
    dlg.setNameFilters({ u"PNG image (*.png)"_s, u"PDF document (*.pdf)"_s, u"All files (*)"_s });
    // Opens where an image was last saved, not in the process working directory (#877).
    dlg.setDirectory(visivo::filesheet::startingPath(
            QString(), visivo::filesheet::lastFolder(u"png"_s), QString(),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)));
    dlg.selectFile(u"pv_diagram.png"_s);
    QObject::connect(&dlg, &QFileDialog::filterSelected, &dlg, [&dlg](const QString &filter) {
        const bool pdf = filter.contains(u"*.pdf"_s);
        dlg.setDefaultSuffix(pdf ? u"pdf"_s : u"png"_s);
        const QString file = QFileInfo(dlg.selectedFiles().value(0)).completeBaseName();
        if (!file.isEmpty())
            dlg.selectFile(file + (pdf ? u".pdf"_s : u".png"_s));
    });
    dlg.setWindowModality(Qt::ApplicationModal);
    if (dlg.exec() != QDialog::Accepted) return;
    const QString path = visivo::chosenWithoutDoubledExtension(
            this, u"Save PV Diagram as an image"_s, dlg.selectedFiles().value(0),
            dlg.nameFilters().join(u";;"_s));
    if (path.isEmpty())
        return;
    visivo::filesheet::rememberFolder(u"png"_s, path);
    exportImage(path);
}

QSize PvDiagramWidget::exportSize() const
{
    return { std::max(plot->width(), kMinExportWidth), std::max(plot->height(), kMinExportHeight) };
}

void PvDiagramWidget::setColourBarShown(bool on)
{
    this->colourBar->setShown(on);
}

bool PvDiagramWidget::exportImage(const QString &path)
{
    // The colour map and the contours are plottables of this plot, and the bar is
    // the window's own, added beside it, so either file shows what the window
    // does. A vector PDF keeps the lines sharp. Laid out at exportSize(), not at
    // the pane's: a small pane must not make a file with overlapping axes.
    const QSize size = exportSize();
    // toPainter() puts the viewport back but leaves the layout as it was for the file:
    // lay the plot out at the window's size again at once, or the mouse (which reads
    // the axes' geometry) is off until the next replot.
    const auto restore = qScopeGuard([this]() {
        this->plot->setViewport(this->plot->rect());
        this->plot->replot(QCustomPlot::rpImmediateRefresh);
    });
    if (path.endsWith(u".pdf"_s, Qt::CaseInsensitive))
        return this->colourBar->savePdf(path, size.width(), size.height(), QCP::epAllowCosmetic,
                                        u"VisIVO Visual Analytics"_s,
                                        this->titleElement ? this->titleElement->text()
                                                           : u"PV Diagram"_s);
    return this->colourBar->savePng(path, size.width(), size.height(), 2.0, 95, 300);
}

// ─────────────────────────────────────────────────────────────────────────────
// buildHeaderUi — constructs the two-column info panel and adds it to the
// widget's top-level layout (which must already exist).
// ─────────────────────────────────────────────────────────────────────────────

void PvDiagramWidget::buildHeaderUi()
{
    auto *header = new PvHeaderFrame(this);
    header->setObjectName(u"pvDiagramHeader"_s);
    // Matches ToolResultDialog's header band (header bg + bottom hairline).
    header->setStyleSheet(
            u"QFrame#pvDiagramHeader {"
            u"  background: %1;"
            u"  border-bottom: 1px solid %2;"
            u"}"_s.arg(tHeaderBg(), tBorder()));

    auto *hLayout = new QBoxLayout(QBoxLayout::LeftToRight, header);
    hLayout->setContentsMargins(14, 10, 14, 10);
    hLayout->setSpacing(12);
    QList<QWidget *> groups;

    auto makeGroup = [&](const QString &title) -> QFormLayout * {
        auto *box = new QGroupBox(title, header);
        // Same section card chrome as ToolResultDialog: rounded outline,
        // uppercase tracking, brand-blue label.
        box->setStyleSheet(
                u"QGroupBox {"
                u"  background: transparent;"
                u"  border: 1px solid %1;"
                u"  border-radius: 6px;"
                u"  margin-top: 10px;"
                u"  color: %2;"
                u"  font-weight: 700;"
                u"  font-size: 10px;"
                u"  letter-spacing: 0.10em;"
                u"}"
                u"QGroupBox::title {"
                u"  subcontrol-origin: margin;"
                u"  left: 10px;"
                u"  padding: 0 6px;"
                u"  text-transform: uppercase;"
                u"}"_s.arg(tBorder(), tGroupTitle()));

        auto *form = new QFormLayout(box);
        form->setContentsMargins(12, 14, 12, 10);
        form->setHorizontalSpacing(12);
        form->setVerticalSpacing(6);
        form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        // A value too long for the line goes under its key, on every platform (the
        // default differs: macOS never wraps), so it has the box's whole width.
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);

        hLayout->addWidget(box, 1);
        groups << box;
        return form;
    };

    auto makeRow = [&](QFormLayout *form,
                       const QString &key,
                       QLabel *&labelOut) {
        auto *keyLbl = new QLabel(key + u":"_s);
        keyLbl->setStyleSheet(
                u"color: %1; font-size: 11px; background: transparent;"_s.arg(tKey()));
        labelOut = new QLabel(u"-"_s);
        // A point reads "(x, y)  RA (J2000)=...  Dec (J2000)=...", longer than the
        // third of the window a group gets: it wraps at its spaces, not cut.
        labelOut->setWordWrap(true);
        // Mono value font + selectable, same as ToolResultDialog values.
        labelOut->setStyleSheet(
                u"color: %1; font-size: 11px; background: transparent; "
                u"font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"_s
                        .arg(tValue()));
        labelOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
        // A long value (a path's end point, the spectral axis) goes onto a second
        // line in a narrow pane rather than being cut at the box's edge.
        labelOut->setWordWrap(true);
        form->addRow(keyLbl, labelOut);
    };

    // ── Path group ────────────────────────────────────────────────────────────
    auto *pathForm = makeGroup(u"Path"_s);
    makeRow(pathForm, u"Start"_s,    m_lblStart);
    makeRow(pathForm, u"End"_s,      m_lblEnd);
    makeRow(pathForm, u"Vertices"_s, m_lblVertices);
    makeRow(pathForm, u"Length"_s,   m_lblLength);

    // ── Sampling / Axes group ─────────────────────────────────────────────────
    auto *sampForm = makeGroup(u"Sampling && Axes"_s);
    makeRow(sampForm, u"Width"_s,    m_lblWidth);
    makeRow(sampForm, u"Channels"_s, m_lblChannels);
    makeRow(sampForm, u"Spectral"_s, m_lblSpectral);
    makeRow(sampForm, u"Spatial"_s,  m_lblSpatial);
    makeRow(sampForm, u"Scale"_s,    m_lblScale);

    header->setRow(hLayout, groups);

    m_headerFrame = header;

    // The groups sit in a scroll area whose height updateChrome() sets to what their
    // text needs, so a short pane never squeezes them. In a pane too short to show them
    // beside the diagram they move to a popup (showHeaderPopup), where a screen too
    // short for them scrolls them.
    m_headerScroll = new QScrollArea(this);
    m_headerScroll->setObjectName(u"pvDiagramHeaderScroll"_s);
    m_headerScroll->setFrameShape(QFrame::NoFrame);
    m_headerScroll->setWidgetResizable(true);
    m_headerScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_headerScroll->setStyleSheet(
            u"QScrollArea#pvDiagramHeaderScroll { background: %1; border: none; }"_s.arg(tHeaderBg()));
    m_headerScroll->setWidget(header);

    // One line for a pane with no room for the groups: the path in short, and the
    // button that opens them.
    m_summaryFrame = new QFrame(this);
    m_summaryFrame->setObjectName(u"pvDiagramSummary"_s);
    m_summaryFrame->setStyleSheet(
            u"QFrame#pvDiagramSummary { background: %1; border-bottom: 1px solid %2; }"_s
                    .arg(tHeaderBg(), tBorder()));
    auto *summaryRow = new QHBoxLayout(m_summaryFrame);
    summaryRow->setContentsMargins(14, 6, 10, 6);
    summaryRow->setSpacing(8);
    m_summaryLabel = new QLabel(u"-"_s, m_summaryFrame);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setStyleSheet(
            u"color: %1; font-size: 11px; background: transparent;"_s.arg(tValue()));
    m_summaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_headerToggle = new QToolButton(m_summaryFrame);
    m_headerToggle->setText(u"Details"_s);
    m_headerToggle->setToolTip(u"Show the path and sampling details"_s);
    summaryRow->addWidget(m_summaryLabel, 1);
    summaryRow->addWidget(m_headerToggle, 0, Qt::AlignTop);
    m_summaryFrame->setVisible(false);
    m_headerPopup = newPopup(this, QMargins(1, 1, 1, 1));
    QObject::connect(m_headerToggle, &QToolButton::clicked, this, [this]() { showHeaderPopup(); });

    // Insert at the top of the widget's root layout: the summary, then the groups.
    auto *root = qobject_cast<QVBoxLayout *>(this->layout());
    root->insertWidget(0, m_summaryFrame);
    root->insertWidget(1, m_headerScroll);
}

void PvDiagramWidget::updateHeaderUi(const PvPathInfo &info)
{
    if (m_lblStart)    m_lblStart->setText(info.startPoint.isEmpty()
                                          ? u"-"_s : info.startPoint);
    if (m_lblEnd)      m_lblEnd->setText(info.endPoint.isEmpty()
                                        ? u"-"_s : info.endPoint);
    if (m_lblVertices) {
        // Numbered as on the image; the offsets say where each lies on the x axis.
        m_lblVertices->setText(info.vertexOffsetsText.isEmpty()
                                       ? QString::number(info.vertexCount)
                                       : u"%1: %2"_s.arg(info.vertexCount).arg(info.vertexOffsetsText));
        m_lblVertices->setToolTip(info.vertexOffsetsText);
    }
    if (m_lblLength)   m_lblLength->setText(
                               QString::number(info.lengthPixels, 'f', 2) + u" px"_s);

    if (m_lblWidth)    m_lblWidth->setText(pvpath::widthText(info.widthPixels, info.stepArcsec));
    if (m_lblChannels) m_lblChannels->setText(info.channelsText.isEmpty()
                                              ? u"whole band"_s : info.channelsText);
    if (m_lblSpectral) m_lblSpectral->setText(
                               info.spectralAxisLabel.isEmpty()
                               ? u"-"_s : info.spectralAxisLabel);
    if (m_lblSpatial)  m_lblSpatial->setText(
                               info.spatialUnit.isEmpty()
                               ? u"pixels"_s : info.spatialUnit);
    if (m_lblScale) {
        if (info.pixelScaleArcsecPerPixel > 0.0)
            m_lblScale->setText(
                    QString::number(info.pixelScaleArcsecPerPixel, 'g', 6)
                    + u" arcsec/px"_s);
        else
            m_lblScale->setText(u"-"_s);
    }
    if (m_summaryLabel) {
        const QString band = info.channelsText.isEmpty() ? u"whole band"_s : info.channelsText;
        m_summaryLabel->setText(u"Path: %1 \u00b7 %2 px \u00b7 width %3 \u00b7 %4"_s.arg(
                u"%1 vertices"_s.arg(QString::number(info.vertexCount)),
                QString::number(info.lengthPixels, 'f', 0),
                pvpath::widthText(info.widthPixels, info.stepArcsec), band));
    }
    if (m_headerFrame)
        static_cast<PvHeaderFrame *>(m_headerFrame)->arrange();
    updateChrome();
}

void PvDiagramWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateChrome();
}

void PvDiagramWidget::updateChrome()
{
    if (m_inChrome || !m_headerFrame || !m_headerScroll || !m_footer || !m_footerMore
        || !m_headerPopup || !m_footerPopup)
        return;
    m_inChrome = true;
    const auto done = qScopeGuard([this]() { m_inChrome = false; });
    const int w = width();
    const int h = height();
    auto *groups = static_cast<PvHeaderFrame *>(m_headerFrame);
    auto *root = static_cast<QVBoxLayout *>(layout());
    auto *footerColumn = static_cast<QVBoxLayout *>(m_footer->layout());
    auto *summaryRow = static_cast<QHBoxLayout *>(m_summaryFrame->layout());

    // A short pane has less to spare: the bands are tighter in it.
    const bool shortPane = h < 400;
    const int footerMargin = shortPane ? 4 : 8;
    if (footerColumn->contentsMargins().top() != footerMargin)
        footerColumn->setContentsMargins(12, footerMargin, 12, footerMargin);
    const int summaryMargin = shortPane ? 3 : 6;
    if (summaryRow->contentsMargins().top() != summaryMargin)
        summaryRow->setContentsMargins(14, summaryMargin, 10, summaryMargin);

    // What each part needs at this width, in its full and its reduced form. The
    // numbers do not depend on what is shown now, so the choice cannot flicker.
    const int groupsH = groups->heightFor(w);
    const int summaryH = summaryRow->minimumHeightForWidth(w);
    const QMargins fm = footerColumn->contentsMargins();
    const int inner = std::max(1, w - fm.left() - fm.right());
    const int frame = fm.top() + fm.bottom() + 1;   // + the hairline on top
    const int spacing = footerColumn->spacing();
    m_moreToggle->setVisible(false);
    const int mainFull = m_footerMainFlow->heightForWidth(inner);
    const int moreH = m_footerMoreFlow->heightForWidth(inner);
    m_moreToggle->setVisible(true);
    const int mainReduced = m_footerMainFlow->heightForWidth(inner);
    const int footerFull = frame + mainFull + spacing + moreH;
    const int footerReduced = frame + mainReduced;

    // What the diagram needs: its axes' area of kMinAxisRectHeight and what surrounds it
    // (title, ticks, labels), as the plot's last layout measured it (its own size hint
    // leaves out the margins that the axes' labels make).
    const QCPAxisRect *axes = plot->axisRect();
    const int around = axes->rect().height() > 0
            ? std::max(0, plot->plotLayout()->outerRect().height() - axes->rect().height()) : 0;
    const int plotMin = std::max(plot->plotLayout()->minimumOuterSizeHint().height(),
                                 around + kMinAxisRectHeight);

    // The diagram keeps at least half the pane, and never less than its own minimum.
    // Detail goes in two steps: the header first (its summary says the most with the
    // least), then the footer's second strip. What does not fit in the layout is in a
    // popup, which takes no room from the diagram.
    const int budget = h - std::max(h / 2, plotMin);
    const bool summarise = groupsH + footerFull > budget;
    const bool trim = summarise && summaryH + footerFull > budget;

    // Footer: the second strip in the layout, or in its popup behind "More".
    if (trim && !m_footerInPopup) {
        footerColumn->removeWidget(m_footerMore);
        m_footerPopup->layout()->addWidget(m_footerMore);
        m_footerInPopup = true;
    } else if (!trim && m_footerInPopup) {
        m_footerPopup->hide();
        m_footerPopup->layout()->removeWidget(m_footerMore);
        footerColumn->addWidget(m_footerMore);
        m_footerInPopup = false;
    }
    m_footerMore->setVisible(true);
    m_moreToggle->setVisible(trim);
    m_footer->setFixedHeight(trim ? footerReduced : footerFull);

    // Header: the groups whole above the diagram, or a one-line summary with the
    // groups in a popup behind "Details".
    if (summarise && !m_headerInPopup) {
        root->removeWidget(m_headerScroll);
        m_headerPopup->layout()->addWidget(m_headerScroll);
        m_headerInPopup = true;
    } else if (!summarise && m_headerInPopup) {
        m_headerPopup->hide();
        m_headerPopup->layout()->removeWidget(m_headerScroll);
        root->insertWidget(1, m_headerScroll);
        m_headerInPopup = false;
    }
    m_headerScroll->setVisible(true);
    m_summaryFrame->setVisible(summarise);
    if (summarise) {
        m_summaryFrame->setFixedHeight(summaryH);
    } else {
        m_headerFrame->setMinimumHeight(groupsH);
        m_headerScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_headerScroll->setFixedHeight(groupsH);
    }
}

void PvDiagramWidget::fitXTickCount()
{
    QCPAxis *axis = plot->xAxis;
    const int width = axis->axisRect()->width();
    if (width <= 0)
        return;
    // The widest label the axis can have, read from its range (not from the labels shown,
    // which depend on the count being chosen, so the choice cannot flip-flop), and a gap
    // that keeps one label clear of the next.
    const QCPRange range = axis->range();
    const QFontMetrics fm(axis->tickLabelFont());
    const int label = std::max(fm.horizontalAdvance(QString::number(range.lower, 'g', 6)),
                               fm.horizontalAdvance(QString::number(range.upper, 'g', 6)));
    const int count = std::clamp(width / (label + 2 * kMinTickLabelGap), 2, 10);
    const QSharedPointer<QCPAxisTicker> ticker = axis->ticker();
    if (ticker->tickCount() == count)
        return;
    ticker->setTickCount(count);
    // This layout's ticks are the old count's, and what is drawn next (the window's replot,
    // a file made at another size) draws right after it: lay out again here, at once. These
    // phases do not emit afterLayout, so this does not recurse.
    QCPLayout *layout = plot->plotLayout();
    layout->update(QCPLayoutElement::upPreparation);
    layout->update(QCPLayoutElement::upMargins);
    layout->update(QCPLayoutElement::upLayout);
}

void PvDiagramWidget::showHeaderPopup()
{
    if (!m_headerInPopup)
        return;
    if (m_headerPopup->isVisible()) {
        m_headerPopup->hide();
        return;
    }
    auto *groups = static_cast<PvHeaderFrame *>(m_headerFrame);
    const int inner = std::max(1, width() - 2);
    int needed = groups->heightFor(inner);
    int shown = needed;
    // A screen too short for the groups scrolls them (a bar takes some width, which
    // they then need more height for).
    const int room = std::max(80, screen()->availableGeometry().height() - 60);
    if (needed > room) {
        const int bar = style()->pixelMetric(QStyle::PM_ScrollBarExtent);
        needed = groups->heightFor(std::max(1, inner - bar));
        shown = room;
    }
    m_headerFrame->setMinimumHeight(needed);
    m_headerScroll->setVerticalScrollBarPolicy(shown < needed ? Qt::ScrollBarAlwaysOn
                                                               : Qt::ScrollBarAlwaysOff);
    m_headerScroll->setFixedHeight(shown);
    m_headerPopup->setFixedSize(width(), shown + 2);
    popUpAt(m_headerPopup, this, m_summaryFrame, false);
}

void PvDiagramWidget::showFooterPopup()
{
    if (!m_footerInPopup)
        return;
    if (m_footerPopup->isVisible()) {
        m_footerPopup->hide();
        return;
    }
    const int inner = std::max(1, width() - 26);
    m_footerPopup->setFixedSize(width(), m_footerMoreFlow->heightForWidth(inner) + 18);
    popUpAt(m_footerPopup, this, m_footer, true);
}

// ─────────────────────────────────────────────────────────────────────────────
// setPvData
// ─────────────────────────────────────────────────────────────────────────────

void PvDiagramWidget::setPvData(const QVector<double> &positions,
                                const QVector<double> &spectral,
                                const QVector<double> &intensities,
                                int nx, int ny,
                                const QString &xLabel,
                                const QString &yLabel,
                                const QString &title,
                                const PvPathInfo &info)
{
    if (!this->colorMap || nx <= 0 || ny <= 0
        || positions.size() != nx
        || spectral.size() != ny
        || intensities.size() != nx * ny) {
        return;
    }

    this->setWindowTitle(u"PV Diagram"_s);
    updateHeaderUi(info);
    m_stepArcsec = info.stepArcsec;
    if (m_widthArcsecSpin) {
        const QSignalBlocker block(m_widthArcsecSpin);
        m_widthArcsecSpin->setEnabled(m_stepArcsec > 0.0);
        // Decimals from the pixel scale: an ALMA pixel of 0.003 arcsec read
        // "0.00" with two (#520). Enough for one pixel to show, at most six.
        const int decimals = m_stepArcsec > 0.0
                ? std::clamp(int(std::ceil(-std::log10(m_stepArcsec))) + 2, 2, 6)
                : 2;
        m_widthArcsecSpin->setDecimals(decimals);
        m_widthArcsecSpin->setSingleStep(m_stepArcsec > 0.0 ? m_stepArcsec : 0.01);
        m_widthArcsecSpin->setValue(m_stepArcsec > 0.0
                                            ? pvpath::widthArcsec(info.widthPixels, m_stepArcsec) : 0.0);
    }
    this->titleElement->setText(title);
    this->plot->xAxis->setLabel(xLabel);
    this->plot->yAxis->setLabel(yLabel);

    const double xMin = positions.first();
    const double xMax = positions.last();
    const double yMin = *std::min_element(spectral.cbegin(), spectral.cend());
    const double yMax = *std::max_element(spectral.cbegin(), spectral.cend());

    // QCPColorMap spreads row 0 at yMin … row ny-1 at yMax. The rows arrive in
    // CHANNEL order, which runs downwards on a cube with CDELT3 < 0 (most HI
    // cubes): written as they come, the diagram was mirrored against its own
    // axis and emission landed at the wrong velocity.
    const pvpath::UniformRows grid = pvpath::rowsOnUniformSpectralGrid(
            std::vector<double>(intensities.cbegin(), intensities.cend()), nx, ny,
            std::vector<double>(spectral.cbegin(), spectral.cend()));
    const std::vector<double> &rows = grid.values;
    const int plotRows = grid.rows;

    this->colorMap->data()->setSize(nx, plotRows);
    this->colorMap->data()->setRange(QCPRange(xMin, xMax), QCPRange(yMin, yMax));
    m_xLo = xMin;
    m_xHi = xMax;
    m_yLo = yMin;
    m_yHi = yMax;
    m_spatialUnit = info.spatialUnit;

    double minValue = std::numeric_limits<double>::infinity();
    double maxValue = -std::numeric_limits<double>::infinity();
    for (const double value : rows) {
        if (std::isfinite(value)) {
            minValue = std::min(minValue, value);
            maxValue = std::max(maxValue, value);
        }
    }
    // applyScale() writes the cells: under Log it lifts what lies below the
    // floor, so the values are kept as they came.
    m_cells = rows;
    m_cellColumns = nx;
    m_cellRows = plotRows;

    if (!std::isfinite(minValue) || !std::isfinite(maxValue) || minValue == maxValue) {
        minValue = 0.0;
        maxValue = minValue + 1.0;
    }

    m_dataMin = minValue;
    m_dataMax = maxValue;
    // The log floor by the maps' rule (LutScale::sampledPositiveFloor): the 1st
    // percentile of the positive values, so the bar starts near the faint end
    // instead of six decades below the peak.
    std::vector<double> positives;
    positives.reserve(rows.size());
    for (const double v : rows)
        if (std::isfinite(v) && v > 0.0)
            positives.push_back(v);
    m_logFloor = LutScale::percentileFloor(std::move(positives));
    // A new cut with nothing positive cannot stay logarithmic.
    if (m_scale == LutScale::Mode::Log && !(m_logFloor > 0.0 && m_logFloor < m_dataMax)) {
        m_scale = LutScale::Mode::Linear;
        emit logScaleUnavailable();
    }
    applyScale();
    if (this->colourBar)
        this->colourBar->setTitle(info.bunit);
    // The levels are chosen when the set is first shown (setContoursVisible) and
    // are the user's after that: they are kept across cuts.
    m_bunit = info.bunit;
    // The old cut's lines must not widen the axes of the new one.
    clearContours();
    this->plot->rescaleAxes();
    rebuildContours();
    // The numbered vertices of the path on the offset axis: a dashed line and
    // its number at each, as on the image.
    for (QCPAbstractItem *item : std::as_const(m_vertexItems))
        this->plot->removeItem(item);
    m_vertexItems.clear();
    for (int i = 0; i < info.vertexOffsets.size(); ++i) {
        const double x = info.vertexOffsets[i];
        auto *line = new QCPItemLine(this->plot);
        line->start->setTypeY(QCPItemPosition::ptAxisRectRatio);
        line->end->setTypeY(QCPItemPosition::ptAxisRectRatio);
        line->start->setCoords(x, 0.0);
        line->end->setCoords(x, 1.0);
        // Visible over a bright PV map too: wider, opaque, a dash with gaps.
        QPen markPen(QColor(255, 184, 51), 1.6, Qt::CustomDashLine);
        markPen.setDashPattern({ 5.0, 3.0 });
        line->setPen(markPen);
        auto *label = new QCPItemText(this->plot);
        label->position->setTypeY(QCPItemPosition::ptAxisRectRatio);
        label->position->setCoords(x, 0.0);
        // The first and last vertex sit on the plot's edges: their numbers stay inside.
        const bool last = i == info.vertexOffsets.size() - 1;
        label->setPositionAlignment((i == 0 ? Qt::AlignLeft : last ? Qt::AlignRight : Qt::AlignHCenter)
                                    | Qt::AlignTop);
        label->setText(pvpath::vertexName(std::size_t(i)));
        label->setColor(QColor(255, 184, 51));
        label->setBrush(QBrush(QColor(0, 0, 0, 120)));
        label->setPadding(QMargins(3, 1, 3, 1));
        m_vertexItems << line << label;
    }
    this->plot->replot();
    updateChrome();   // the axes' labels changed what the plot needs
    this->show();
    this->raise();
    this->activateWindow();
}

void PvDiagramWidget::setPathControls(int widthPixels, bool smooth)
{
    const QSignalBlocker b1(m_widthSpin);
    const QSignalBlocker b2(m_smoothCheck);
    m_widthSpin->setValue(widthPixels);
    if (m_widthArcsecSpin && m_stepArcsec > 0.0) {
        const QSignalBlocker b3(m_widthArcsecSpin);
        m_widthArcsecSpin->setValue(pvpath::widthArcsec(widthPixels, m_stepArcsec));
    }
    m_smoothCheck->setChecked(smooth);
}

void PvDiagramWidget::setPathEditing(bool editing)
{
    if (!m_editPathBtn)
        return;
    const QSignalBlocker block(m_editPathBtn);
    m_editPathBtn->setChecked(editing);
}

void PvDiagramWidget::setRangeControls(const SpectralRangeInput &range, const QString &valueUnit)
{
    const QSignalBlocker b1(m_rangeMode);
    const QSignalBlocker b2(m_rangeFrom);
    const QSignalBlocker b3(m_rangeTo);
    m_rangeMode->setItemText(1, valueUnit.isEmpty() ? u"Axis values"_s
                                                    : u"Axis (%1)"_s.arg(valueUnit));
    m_rangeMode->setCurrentIndex(range.byValue ? 1 : 0);
    const auto show = [](QLineEdit *edit, double v) {
        edit->setText(std::isfinite(v) ? QString::number(v, 'g', 10) : QString());
    };
    m_lastRange = range;
    show(m_rangeFrom, range.from);
    show(m_rangeTo, range.to);
}

void PvDiagramWidget::rangeEdited()
{
    const auto read = [](const QLineEdit *edit) {
        bool ok = false;
        const double v = QLocale::c().toDouble(edit->text().trimmed(), &ok);
        return ok ? v : std::numeric_limits<double>::quiet_NaN();
    };
    const bool byValue = m_rangeMode->currentIndex() == 1;
    const double from = read(m_rangeFrom), to = read(m_rangeTo);
    // editingFinished also fires on a plain loss of focus: only a change recomputes.
    const auto same = [](double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; };
    if (byValue == m_lastRange.byValue && same(from, m_lastRange.from) && same(to, m_lastRange.to))
        return;
    m_lastRange = { byValue, from, to };
    emit spectralRangeChanged(byValue, from, to);
}

void PvDiagramWidget::widthArcsecEdited()
{
    if (!(m_stepArcsec > 0.0))
        return;
    const int px = pvpath::widthPixelsForArcsec(m_widthArcsecSpin->value(), m_stepArcsec);
    if (px == m_widthSpin->value()) {
        // The same whole width: show it as such.
        const QSignalBlocker block(m_widthArcsecSpin);
        m_widthArcsecSpin->setValue(pvpath::widthArcsec(px, m_stepArcsec));
        return;
    }
    m_widthSpin->setValue(px);   // emits widthChanged; the result re-syncs the arcsec box
    // At the spin's limit nothing changed: show the width in force.
    const QSignalBlocker block(m_widthArcsecSpin);
    m_widthArcsecSpin->setValue(pvpath::widthArcsec(m_widthSpin->value(), m_stepArcsec));
}

bool PvDiagramWidget::setScale(LutScale::Mode mode)
{
    if (mode == m_scale)
        return true;
    if (mode == LutScale::Mode::Log && !(m_logFloor > 0.0 && m_logFloor < m_dataMax)) {
        emit logScaleUnavailable();
        return false;
    }
    m_scale = mode;
    applyScale();
    if (this->plot)
        this->plot->replot();
    return true;
}

void PvDiagramWidget::applyScale()
{
    if (!this->colorMap)
        return;
    const bool log = (m_scale == LutScale::Mode::Log);
    // Under Log, what lies below the floor (noise, negatives, zero) is drawn at
    // the floor: the bottom colour, as on a map pane. QCustomPlot takes the log
    // of every cell, and the log of a non-positive value has no colour.
    for (int y = 0; y < m_cellRows; ++y) {
        for (int x = 0; x < m_cellColumns; ++x) {
            const double v = m_cells[std::size_t(y) * m_cellColumns + x];
            this->colorMap->data()->setCell(
                    x, y, (log && std::isfinite(v)) ? std::max(v, m_logFloor) : v);
        }
    }
    // The maps' stretch (LutScale::build): a value at normalised t takes the
    // colour the map holds at t^exponent. The bar keeps its linear axis, as the
    // maps' does, and shows the stretched colours along it.
    const QCPColorGradient gradient = gradientOf(
            m_colourMap, LutScale::isResampled(m_scale) ? LutScale::exponent(m_scale, 2.0) : 1.0);
    // The bar follows the map's scale type, range and gradient (PlotColourBar).
    this->colorMap->setDataScaleType(log ? QCPAxis::stLogarithmic : QCPAxis::stLinear);
    this->colorMap->setGradient(gradient);
    this->colorMap->setDataRange(log ? QCPRange(m_logFloor, m_dataMax)
                                     : QCPRange(m_dataMin, m_dataMax));
}

// ─────────────────────────────────────────────────────────────────────────────
// Colour map and contours (issue #581)
// ─────────────────────────────────────────────────────────────────────────────

bool PvDiagramWidget::setColourMap(const QString &name)
{
    const auto names = ColorMaps::GetColorMapNames();
    if (std::find(names.cbegin(), names.cend(), name.toStdString()) == names.cend())
        return false;
    if (name == m_colourMap)
        return true;
    m_colourMap = name;
    applyScale();
    if (this->plot)
        this->plot->replot();
    return true;
}

void PvDiagramWidget::setContoursVisible(bool visible)
{
    if (visible && !m_contoursStarted) {
        // The first time: the usual levels for these pixels, unless the user
        // already typed some.
        m_contoursStarted = true;
        if (!m_contourSettingsSet && hasData()) {
            m_contourSettings = visivo::pvdisplay::contourSettingsFor(m_cells, m_bunit, &m_contourNote);
            m_contourSettingsSet = true;
        }
    }
    if (visible == m_contoursOn)
        return;
    m_contoursOn = visible;
    rebuildContours();
}

void PvDiagramWidget::deleteContours()
{
    m_contoursStarted = false;
    m_contoursOn = false;
    m_contourSettingsSet = false;
    m_contourSettings = vc::Settings{};
    m_contourNote.clear();
    m_contourProblem.clear();
    // A fresh engine: the old layer's input image and cached lines are released
    // now, not when the next set is built or the diagram closes.
    m_contourState = std::make_unique<ContourState>();
    rebuildContours();
}

QString PvDiagramWidget::setContourSettings(const vc::Settings &settings)
{
    m_contourSettings = settings;
    m_contourSettingsSet = true;
    rebuildContours();
    return m_contourProblem;
}

double PvDiagramWidget::contourNoise() const
{
    return visivo::pvdisplay::noiseOf(m_cells);
}

void PvDiagramWidget::clearContours()
{
    for (QCPCurve *curve : std::as_const(m_contourCurves))
        this->plot->removePlottable(curve);
    m_contourCurves.clear();
}

void PvDiagramWidget::syncContourLayer(vc::Settings *applied)
{
    vc::Settings settings = m_contourSettings;
    // Levels in sigma need the noise: start from the diagram's own.
    if (settings.levelMode == vc::LevelMode::Sigma && !(settings.sigma > 0.0)) {
        settings.sigma = contourNoise();
        m_contourSettings.sigma = settings.sigma;
    }

    // The diagram's pixels as an image, one pixel per cell, for the shared layer.
    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetDimensions(m_cellColumns, m_cellRows, 1);
    image->SetSpacing(1.0, 1.0, 1.0);
    image->SetOrigin(0.0, 0.0, 0.0);
    vtkNew<vtkFloatArray> values;
    values->SetName("pv");
    values->SetNumberOfComponents(1);
    values->SetNumberOfTuples(vtkIdType(m_cells.size()));
    for (std::size_t i = 0; i < m_cells.size(); ++i)
        values->SetValue(vtkIdType(i), static_cast<float>(m_cells[i]));
    image->GetPointData()->SetScalars(values);

    ContourLayer &layer = m_contourState->layer;
    m_contourState->image = image;
    layer.setInputData(image);
    // A smoothing typed in arcsec is along the offset axis, when that is on the sky.
    const bool onSky = m_spatialUnit.contains(u"arcsec"_s, Qt::CaseInsensitive);
    const double arcsecPerPixel = onSky ? std::abs(m_xHi - m_xLo) / double(m_cellColumns - 1) : 0.0;
    layer.setPixelScale(1.0, arcsecPerPixel);
    m_contourProblem = layer.setSettings(settings);
    if (applied)
        *applied = settings;
}

ContourLayer *PvDiagramWidget::contourLayer()
{
    if (!m_contoursStarted || m_cellColumns < 2 || m_cellRows < 2)
        return nullptr;
    const QString problem = m_contourProblem;   // what the drawing said stays said
    syncContourLayer();
    m_contourProblem = problem;
    return &m_contourState->layer;
}

bool PvDiagramWidget::ownsContourLayer(const ContourLayer *layer) const
{
    return layer && layer == &m_contourState->layer;
}

vtkImageData *PvDiagramWidget::contourImage() const
{
    return m_contourState->image;
}

void PvDiagramWidget::rebuildContours()
{
    clearContours();
    m_contourProblem.clear();
    if (!this->plot)
        return;
    if (!m_contoursOn || m_cellColumns < 2 || m_cellRows < 2) {
        // A hidden set still says why its levels draw nothing.
        if (m_contoursStarted && m_cellColumns >= 2 && m_cellRows >= 2)
            syncContourLayer();
        this->plot->replot();
        return;
    }
    vc::Settings settings;
    syncContourLayer(&settings);
    ContourLayer &layer = m_contourState->layer;

    bool tooMany = false;
    vc::LineSource source = layer.lineSource(
            [](double x, double y) { return std::array<double, 2>{ x, y }; },
            kMaxContourSegments, &tooMany);
    if (tooMany) {
        const QString why = u"These contours have too many segments to draw: raise the lowest "
                            u"level or smooth the diagram."_s;
        m_contourProblem = m_contourProblem.isEmpty() ? why : m_contourProblem + u"\n"_s + why;
        this->plot->replot();
        return;
    }
    const auto paths = visivo::pvdisplay::contourPaths(
            vc::joinLines(source), m_cellColumns, m_cellRows, m_xLo, m_xHi, m_yLo, m_yHi);
    for (const auto &path : paths) {
        auto *curve = new QCPCurve(this->plot->xAxis, this->plot->yAxis);
        QVector<double> t, keys, vals;
        t.reserve(int(path.points.size()));
        keys.reserve(int(path.points.size()));
        vals.reserve(int(path.points.size()));
        for (std::size_t i = 0; i < path.points.size(); ++i) {
            t.push_back(double(i));
            keys.push_back(path.points[i][0]);
            vals.push_back(path.points[i][1]);
        }
        curve->setData(t, keys, vals, /*alreadySorted=*/true);
        QPen pen(QColor(path.colour), std::clamp(settings.lineWidth, 0.5, 20.0));
        pen.setStyle(path.dashed ? Qt::DashLine : Qt::SolidLine);
        curve->setPen(pen);
        curve->setBrush(Qt::NoBrush);
        curve->setSelectable(QCP::stNone);
        m_contourCurves << curve;
    }
    this->plot->replot();
}
