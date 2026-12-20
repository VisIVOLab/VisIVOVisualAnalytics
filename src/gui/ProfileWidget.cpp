#include "ProfileWidget.h"
#include "ProfileSaveWording.h"
#include "FitsSpectrumTable.h"
#include "SpectrumStatsText.h"
#include "ui_ProfileWidget.h"

#include "vtkInteractorStyleProfile.h"
#include "theme/VisivoTheme.h"

#include <vtkImageData.h>

#include "AnalysisParamStore.h"
#include "FileSheet.h"
#include "SpectralUnitConvert.h"
#include "ResultPlotRow.h"
#include "SpectrumRowModel.h"

#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleValidator>
#include <QDynamicPropertyChangeEvent>
#include <QFormLayout>
#include <QLineEdit>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QSet>
#include <QTimer>
#include <QWheelEvent>
#include <QCoreApplication>
#include <QStandardPaths>
#include <QTextStream>
#include <QToolButton>
#include <QToolTip>
#include <QHelpEvent>
#include <QMenu>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <QFutureWatcher>

#include "app/BackendClient.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

using namespace Qt::StringLiterals;

// ── Theme accessors ──────────────────────────────────────────────────────────
// Use VisivoTheme tokens so the profile window shares the exact same surface
// ramp as ToolResultDialog (Noise) and PvDiagramWidget. Hardcoded hex codes
// used to drift away from the global theme — these stay in sync forever.
namespace {
QString tBg()         { return QString::fromLatin1(VisivoTheme::kSurface()); }
QString tHeaderBg()   { return QString::fromLatin1(VisivoTheme::kSurfaceContainerLow()); }
QString tBorder()     { return QString::fromLatin1(VisivoTheme::kOutline()); }
QString tTitle()      { return QString::fromLatin1(VisivoTheme::kOnSurface()); }
QString tKey()        { return QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()); }
QString tValue()      { return QString::fromLatin1(VisivoTheme::kOnSurface()); }
QString tPrimary()    { return QString::fromLatin1(VisivoTheme::kPrimary()); }
QString tWarn()       { return QStringLiteral("#E8A840"); }   // freeze badge
QString tLive()       { return QStringLiteral("#5DA87A"); }   // live badge
}

/// Build the save footer bar (PNG buttons + CSV button) using the same
/// pattern as ToolResultDialog: a QDialogButtonBox with ActionRole buttons
/// lets the platform style size the buttons correctly without any manual
/// width calculation.
///
/// The footer is appended to @p widget's existing QVBoxLayout (installed by
/// setupUi), and the plot rows are given stretch=1 so the footer stays compact.
static void buildSaveFooter(QWidget *widget, QPushButton *&btn1Out,
                            QPushButton *&btn2Out, QPushButton *&btnCsvOut,
                            QPushButton *&btnFitsOut, QFrame *&footerOut)
{
    auto *footer = new QFrame(widget);
    footerOut = footer;
    footer->setObjectName(u"profileFooter"_s);
    footer->setStyleSheet(
            u"QFrame#profileFooter {"
            u"  background: %1;"
            u"  border-top: 1px solid %2;"
            u"}"_s.arg(tHeaderBg(), tBorder()));

    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(12, 8, 12, 8);

    auto *buttonBox = new QDialogButtonBox(footer);
    btn1Out   = new QPushButton(u"Save plot 1 as PNG…"_s);
    btn2Out   = new QPushButton(u"Save plot 2 as PNG…"_s);
    btnCsvOut = new QPushButton(u"Save spectrum as CSV…"_s);
    btnFitsOut = new QPushButton(visivo::profileSaveWording(false).fitsButton);
    buttonBox->addButton(btn1Out,   QDialogButtonBox::ActionRole);
    buttonBox->addButton(btn2Out,   QDialogButtonBox::ActionRole);
    buttonBox->addButton(btnFitsOut, QDialogButtonBox::ActionRole);
    buttonBox->addButton(btnCsvOut, QDialogButtonBox::ActionRole);
    // Hidden by default; setupSpectrumPlot() shows it. Image-profile mode
    // doesn't have a single spectrum to export.
    btnCsvOut->hide();
    btnFitsOut->hide();
    footerLayout->addWidget(buttonBox);

    // Attach to the outer VBoxLayout installed by setupUi.
    // Layout indices coming out of .ui: [0]=checkLive, [1]=plot1, [2]=plot2.
    auto *vLayout = qobject_cast<QVBoxLayout *>(widget->layout());
    vLayout->setContentsMargins(0, 0, 0, 0);
    vLayout->setSpacing(0);
    vLayout->setStretch(1, 1);  // plot1 — expand
    vLayout->setStretch(2, 1);  // plot2 — expand (0-height when hidden)
    vLayout->addWidget(footer);
}

ProfileWidget::ProfileWidget(vtkInteractorStyleProfile *style, vtkImageData *dataset,
                             const std::string &filepath, QWidget *parent)
    : QWidget(parent),
      ui(new Ui::ProfileWidget),
      dataset(dataset),
      astro(std::make_unique<AstroUtils>(filepath)),
      interactor(style)
{
    ui->setupUi(this);
    ui->plot1->installEventFilter(this);   // a short plot restyles itself (applyShortPlotStyle)
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowFlag(Qt::Window);
    this->setStyleSheet(u"ProfileWidget { background: %1; }"_s.arg(tBg()));

    buildSaveFooter(this, m_btnSavePlot1, m_btnSavePlot2, m_btnSaveCsv, m_btnSaveFits, m_specFooter);
    QObject::connect(m_btnSavePlot1, &QPushButton::clicked, this, &ProfileWidget::savePlot1Png);
    QObject::connect(m_btnSavePlot2, &QPushButton::clicked, this, &ProfileWidget::savePlot2Png);
    QObject::connect(m_btnSaveCsv,   &QPushButton::clicked, this, &ProfileWidget::saveSpectrumCsv);
    QObject::connect(m_btnSaveFits,  &QPushButton::clicked, this, &ProfileWidget::saveSpectrumFits);

    // The .ui-defined "Live Update" checkbox is hidden in every mode: the
    // freeze state is now driven by the cube viewer (click on slice to
    // toggle) and visualised via the Pin button in the spectrum header,
    // not via this checkbox. Kept in the .ui only to avoid invalidating
    // any saved layout state.
    ui->checkLive->hide();

    // Get info from dataset
    this->ScalarPointer = static_cast<float *>(this->dataset->GetScalarPointer());
    this->dataset->GetIncrements(this->Increments);
    this->dataset->GetDimensions(this->Dimensions);

    // Setup Interactor
    this->interactor->SetLengths(this->Dimensions[0] - 1, this->Dimensions[1] - 1);
}

ProfileWidget::ProfileWidget(QWidget *parent)
    : QWidget(parent),
      ui(new Ui::ProfileWidget),
      dataset(nullptr),
      astro(nullptr),
      ScalarPointer(nullptr),
      Dimensions{ 0, 0, 0 },
      Increments{ 0, 0, 0 },
      interactor(nullptr),
      refLineX(nullptr),
      refLineY(nullptr)
{
    ui->setupUi(this);
    ui->plot1->installEventFilter(this);   // a short plot restyles itself (applyShortPlotStyle)
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowFlag(Qt::Window);
    this->setStyleSheet(u"ProfileWidget { background: %1; }"_s.arg(tBg()));

    buildSaveFooter(this, m_btnSavePlot1, m_btnSavePlot2, m_btnSaveCsv, m_btnSaveFits, m_specFooter);
    QObject::connect(m_btnSavePlot1, &QPushButton::clicked, this, &ProfileWidget::savePlot1Png);
    QObject::connect(m_btnSavePlot2, &QPushButton::clicked, this, &ProfileWidget::savePlot2Png);
    QObject::connect(m_btnSaveCsv,   &QPushButton::clicked, this, &ProfileWidget::saveSpectrumCsv);
    QObject::connect(m_btnSaveFits,  &QPushButton::clicked, this, &ProfileWidget::saveSpectrumFits);

    // See note in the other constructor.
    ui->checkLive->hide();
}

ProfileWidget::~ProfileWidget()
{
    delete ui;
}

void ProfileWidget::setUsageMode(UsageMode mode, const QString &windowTitle)
{
    if (m_dialogInProgress) return;   // setWindowTitle would dismiss the sheet
    this->usageMode = mode;
    this->applyUsageModeUi(windowTitle);
}

void ProfileWidget::applyUsageModeUi(const QString &windowTitle)
{
    // The Live Update checkbox stays hidden in every mode now (replaced by
    // the Pin button in the spectrum header). Keep its underlying state false
    // for any remaining listeners.
    ui->checkLive->hide();
    if (this->interactor) {
        this->interactor->SetLiveMode(false);
    }

    if (!windowTitle.isEmpty()) {
        this->setWindowTitle(windowTitle);
    } else {
        const bool liveMode = this->usageMode == UsageMode::ProbeLive;
        this->setWindowTitle(liveMode ? u"Spectral Profile"_s : u"Region Spectral Profile"_s);
    }
}

void ProfileWidget::setupImagePlots()
{
    this->applyUsageModeUi();
    if (!this->interactor || !this->astro) {
        return;
    }
    this->interactor->SetCallback(
            [this](double x, double y, bool live) { this->plotProfile(x, y, live); });

    const std::string unit = this->astro->getPhysicalUnit();
    const QString yLabel = unit.empty() ? u"Intensity"_s : QString::fromStdString(unit);

    ui->plot1->addGraph();
    ui->plot1->setInteractions(QCP::iRangeDrag);
    ui->plot1->axisRect()->setRangeDrag(Qt::Horizontal);
    ui->plot1->plotLayout()->insertRow(0);
    ui->plot1->plotLayout()->addElement(0, 0, new QCPTextElement(ui->plot1, u"X Profile"_s));
    ui->plot1->xAxis->setLabel(u"X Coordinate"_s);
    ui->plot1->yAxis->setLabel(yLabel);
    this->refLineX = new QCPItemLine(ui->plot1);
    this->refLineX->setPen({ Qt::red });

    ui->plot2->addGraph();
    ui->plot2->setInteractions(QCP::iRangeDrag);
    ui->plot2->axisRect()->setRangeDrag(Qt::Horizontal);
    ui->plot2->plotLayout()->insertRow(0);
    ui->plot2->plotLayout()->addElement(0, 0, new QCPTextElement(ui->plot2, u"Y Profile"_s));
    this->refLineY = new QCPItemLine(ui->plot2);
    this->refLineY->setPen({ Qt::red });
    ui->plot2->xAxis->setLabel(u"Y Coordinate"_s);
    ui->plot2->yAxis->setLabel(yLabel);
}

void ProfileWidget::setValueAxisLabel(const QString &label)
{
    ui->plot1->yAxis->setLabel(label);
    ui->plot2->yAxis->setLabel(label);
    ui->plot1->replot();
    ui->plot2->replot();
}

void ProfileWidget::setupImagePlots(const QString &xLabel, const QString &yLabel)
{
    this->applyUsageModeUi();
    ui->plot1->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->plot2->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    this->clearFitOverlay();   // drop fit refs before clearGraphs() frees them
    ui->plot1->clearGraphs();
    m_pinnedGraphs.clear();
    m_overlayGraphs.clear();
    ui->plot2->clearGraphs();
    ui->plot1->addGraph();
    ui->plot2->addGraph();
    ui->plot1->setInteractions(QCP::iRangeDrag);
    ui->plot1->axisRect()->setRangeDrag(Qt::Horizontal);
    ui->plot2->setInteractions(QCP::iRangeDrag);
    ui->plot2->axisRect()->setRangeDrag(Qt::Horizontal);
    if (!ui->plot1->plotLayout()->element(0, 0)) {
        ui->plot1->plotLayout()->insertRow(0);
        ui->plot1->plotLayout()->addElement(0, 0, new QCPTextElement(ui->plot1, u"X Profile"_s));
    }
    if (!ui->plot2->plotLayout()->element(0, 0)) {
        ui->plot2->plotLayout()->insertRow(0);
        ui->plot2->plotLayout()->addElement(0, 0, new QCPTextElement(ui->plot2, u"Y Profile"_s));
    }
    ui->plot1->xAxis->setLabel(u"X Coordinate"_s);
    ui->plot1->yAxis->setLabel(yLabel);
    ui->plot2->xAxis->setLabel(u"Y Coordinate"_s);
    ui->plot2->yAxis->setLabel(yLabel);
    if (!this->refLineX) {
        this->refLineX = new QCPItemLine(ui->plot1);
        this->refLineX->setPen({ Qt::red });
    }
    if (!this->refLineY) {
        this->refLineY = new QCPItemLine(ui->plot2);
        this->refLineY->setPen({ Qt::red });
    }
    Q_UNUSED(xLabel);
}

void ProfileWidget::setupSpectrumPlot()
{
    this->setSavesProfile(false);
    this->applyUsageModeUi();
    if (!this->astro || !this->interactor) {
        return;
    }
    ui->plot2->hide();
    this->buildSpectrumHeader();

    this->interactor->SetCallback(
            [this](double x, double y, bool live) { this->plotSpectrum(x, y, live); });

    const std::string unit = this->astro->getPhysicalUnit();
    const QString yLabel = unit.empty() ? u"Intensity"_s : QString::fromStdString(unit);

    const std::string spectralUnit = this->astro->getAxisUnit(2);
    const QString xLabel = spectralUnit.empty() ? u"Spectral axis"_s
                                                : QString::fromStdString(spectralUnit);

    ui->plot1->addGraph();
    ui->plot1->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    ui->plot1->axisRect()->setRangeDrag(Qt::Horizontal | Qt::Vertical);
    ui->plot1->axisRect()->setRangeZoom(Qt::Horizontal | Qt::Vertical);
    ui->plot1->plotLayout()->insertRow(0);
    ui->plot1->plotLayout()->addElement(0, 0,
            new QCPTextElement(ui->plot1, u"Spectral Profile"_s));
    ui->plot1->xAxis->setLabel(xLabel);
    ui->plot1->yAxis->setLabel(yLabel);
    m_xLabelText = xLabel;
    m_yLabelText = yLabel;
}

void ProfileWidget::setupSpectrumPlot(const QString &xLabel, const QString &yLabel)
{
    this->applyUsageModeUi();
    ui->plot2->hide();
    if (m_btnSavePlot2) m_btnSavePlot2->hide();
    this->setSavesProfile(false);   // setSpatialProfileTitle() says otherwise, after this
    if (m_btnSaveCsv)
        m_btnSaveCsv->show();
    if (m_btnSaveFits)
        m_btnSaveFits->show();
    // Remember the axis labels for the CSV header (so columns aren't just
    // "x" / "y" — they say e.g. "velocity (m/s)" / "intensity (K)").
    m_lastSpectrumXLabel = xLabel.isEmpty() ? u"spectral_axis"_s : xLabel;
    m_lastSpectrumYLabel = yLabel.isEmpty() ? u"intensity"_s     : yLabel;

    this->buildSpectrumHeader();

    ui->plot1->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    this->clearFitOverlay();   // drop fit refs before clearGraphs() frees them
    ui->plot1->clearGraphs();
    m_pinnedGraphs.clear();    // clearGraphs() just freed the pinned graph pointers
    m_overlayGraphs.clear();
    refreshPinButtons();
    ui->plot1->addGraph();
    this->setLegendShown(false);
    // Allow both axes to drag/zoom — astronomers regularly need to zoom
    // into a faint line tail without losing the rest of the spectrum.
    ui->plot1->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    ui->plot1->axisRect()->setRangeDrag(Qt::Horizontal | Qt::Vertical);
    ui->plot1->axisRect()->setRangeZoom(Qt::Horizontal | Qt::Vertical);
    ui->plot1->plotLayout()->insertRow(0);
    auto *titleEl = new QCPTextElement(ui->plot1, u"Spectral Profile"_s);
    ui->plot1->plotLayout()->addElement(0, 0, titleEl);
    m_xLabelText = xLabel.isEmpty() ? u"Spectral axis"_s : xLabel;
    m_yLabelText = yLabel.isEmpty() ? u"Intensity"_s : yLabel;
    this->applyAxisTitles();
}

// ─────────────────────────────────────────────────────────────────────────────
// Spectrum header & stats bar (built lazily on first setupSpectrumPlot)
// ─────────────────────────────────────────────────────────────────────────────

void ProfileWidget::buildSpectrumHeader()
{
    if (m_specHeader) return;   // already built

    // ── HEADER BAND ─────────────────────────────────────────────────────────
    // Two-row layout: bold title left + Pin button right (row 1), meta info
    // + status badge (row 2). Matches the ToolResultDialog header pattern.
    m_specHeader = new QFrame(this);
    m_specHeader->setObjectName(u"profileSpecHeader"_s);
    m_specHeader->setStyleSheet(
            u"QFrame#profileSpecHeader {"
            u"  background: %1;"
            u"  border-bottom: 1px solid %2;"
            u"}"_s.arg(tHeaderBg(), tBorder()));

    auto *col = new QVBoxLayout(m_specHeader);
    m_specHeaderLayout = col;
    col->setContentsMargins(14, 10, 14, 10);
    col->setSpacing(4);
    m_specHeader->installEventFilter(this);   // the tooltip of a compact header

    // Row 1: title + status badge (live / pinned). The Pin button is
    // intentionally GONE: the freeze toggle is owned by the click on the
    // 2D slice (first click pins at that pixel, second click unpins and
    // resumes live updates). A read-only badge reflects the current state.
    auto *row1 = new QHBoxLayout();
    row1->setContentsMargins(0, 0, 0, 0);
    row1->setSpacing(8);

    m_specTitleLabel = new QLabel(u"Spectral Profile"_s);
    m_specTitleLabel->setStyleSheet(
            u"font-size: 14px; font-weight: bold; color: %1; background: transparent;"_s
                    .arg(tTitle()));
    row1->addWidget(m_specTitleLabel, /*stretch=*/1);

    m_specStatusLabel = new QLabel();
    m_specStatusLabel->setStyleSheet(
            u"font-size: 11px; font-weight: 600; background: transparent; "
            u"padding: 3px 8px; border-radius: 4px;"_s);
    m_specStatusLabel->setMinimumWidth(70);
    m_specStatusLabel->setAlignment(Qt::AlignCenter);
    row1->addWidget(m_specStatusLabel);
    col->addLayout(row1);
    m_compactHidden << m_specTitleLabel << m_specStatusLabel;

    // Row 2: meta info — filename, pixel coords, optional WCS, hint about
    // the click-to-pin interaction so users discover it without docs.
    m_specMetaLabel = new QLabel(u"-"_s);
    m_specMetaLabel->setStyleSheet(
            u"font-size: 11px; color: %1; background: transparent; "
            u"font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"_s.arg(tKey()));
    m_specMetaLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_specMetaLabel->setWordWrap(true);
    col->addWidget(m_specMetaLabel);
    m_compactHidden << m_specMetaLabel;

    // The Pin button is no longer used — keep the pointer null so the
    // refresh helper skips it (cheaper than null-checking everywhere).
    m_specPinBtn = nullptr;

    // Row 3: smoothing + line ID controls on a single compact row.
    // Keeps the header height minimal while giving access to both features.
    auto *toolRow = new QHBoxLayout();
    toolRow->setContentsMargins(0, 2, 0, 0);
    toolRow->setSpacing(8);

    // Smoothing combo — label embedded as first item so it reads naturally
    // as "Smooth: [Hanning ▼]". No maxWidth: let the dropdown size itself
    // from its longest item so nothing is clipped.
    auto *smoothLabel = new QLabel(u"Smooth:"_s);
    smoothLabel->setStyleSheet(
            u"font-size: 11px; color: %1; background: transparent;"_s
                    .arg(tKey()));
    toolRow->addWidget(smoothLabel);
    m_compactHidden << smoothLabel;
    m_smoothCombo = new QComboBox();
    m_smoothCombo->addItem(u"None"_s,        0);
    m_smoothCombo->addItem(u"Hanning"_s,     1);
    m_smoothCombo->addItem(u"Boxcar 3"_s,    3);
    m_smoothCombo->addItem(u"Boxcar 5"_s,    5);
    m_smoothCombo->addItem(u"Boxcar 7"_s,    7);
    m_smoothCombo->addItem(u"Gaussian σ=1"_s, 10);
    m_smoothCombo->addItem(u"Gaussian σ=2"_s, 20);
    m_smoothCombo->setToolTip(
            u"Apply a spectral smoothing kernel for display only.\n"
            u"CSV export always saves the raw (unsmoothed) data."_s);
    m_smoothCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    toolRow->addWidget(m_smoothCombo);

    // Separator + Line ID buttons — small pill-style, matching the header
    // chrome so they don't look like out-of-place default buttons.
    const QString pillCss = QStringLiteral(
            "QPushButton { padding: 3px 10px; font-size: 10px;"
            " border: 1px solid %1; border-radius: 4px;"
            " background: transparent; color: %2; }"
            "QPushButton:hover { background: %3; }")
            .arg(tBorder(), tValue(),
                 QString::fromLatin1(VisivoTheme::kSurfaceContainerHigh()));
    toolRow->addStretch(1);
    auto *loadLinesBtn = new QPushButton(u"Load Lines…"_s);
    m_btnLoadLines = loadLinesBtn;
    loadLinesBtn->setStyleSheet(pillCss);
    loadLinesBtn->setCursor(Qt::PointingHandCursor);
    loadLinesBtn->setToolTip(
            u"Load a CSV file of spectral lines (columns: frequency, label).\n"
            u"Draws vertical annotated markers on the plot at each frequency.\n"
            u"Frequencies must be in the same unit as the X axis."_s);
    auto *clearLinesBtn = new QPushButton(u"Clear Lines"_s);
    m_btnClearLines = clearLinesBtn;
    clearLinesBtn->setStyleSheet(pillCss);
    clearLinesBtn->setCursor(Qt::PointingHandCursor);
    m_btnFit = new QPushButton(u"Fit Gaussian"_s);
    m_btnFit->setStyleSheet(pillCss);
    m_btnFit->setCursor(Qt::PointingHandCursor);
    m_btnFit->setToolTip(
            u"Fit a single Gaussian (+ linear baseline) to the current spectrum\n"
            u"via the backend; overlays the fitted curve and reports peak, centre,\n"
            u"FWHM and integrated flux in the axis units. Only the range chosen\n"
            u"beside it is fitted: by default the part of the spectrum on screen,\n"
            u"so zoom on the line first. Enabled once connected."_s);
    m_btnFit->setEnabled(!m_backendUrl.isEmpty());
    // Pin / Clear-pins: overlay several regions' spectra for comparison.
    // "Compare", NOT "Pin"/"Keep": the Spectra row's Keep (+) SAVES the curve as a product
    // in Session Data. Two buttons with one label doing two different things had the user
    // pin a spectrum expecting to find it in Session Data and get a coloured overlay.
    m_btnPin = new QPushButton(u"Compare"_s);
    m_btnPin->setStyleSheet(pillCss);
    m_btnPin->setCursor(Qt::PointingHandCursor);
    m_btnPin->setToolTip(
            u"Keep the current spectrum on the plot as a comparison curve. Draw another\n"
            u"region (or move the probe) and its spectrum overlays on top, so several\n"
            u"can be compared on the same axes. Each gets its own colour.\n\n"
            u"Display only - this does NOT save a product. Use Keep (+) in the Spectra row for that."_s);
    m_btnClearPins = new QPushButton(u"Clear Overlays"_s);
    m_btnClearPins->setStyleSheet(pillCss);
    m_btnClearPins->setCursor(Qt::PointingHandCursor);
    m_btnClearPins->setToolTip(u"Remove all pinned comparison spectra."_s);
    toolRow->addWidget(loadLinesBtn);
    toolRow->addWidget(clearLinesBtn);
    toolRow->addWidget(m_btnFit);
    m_fitRangeCombo = new QComboBox();
    populateFitRangeCombo(m_fitRangeCombo);
    toolRow->addWidget(m_fitRangeCombo);
    QObject::connect(m_fitRangeCombo, qOverload<int>(&QComboBox::activated), this,
                     [this](int index) { this->onFitRangePicked(index); });
    auto *clearFitBtn = new QPushButton(u"Clear Fit"_s);
    m_btnClearFit = clearFitBtn;
    clearFitBtn->setStyleSheet(pillCss);
    clearFitBtn->setCursor(Qt::PointingHandCursor);
    clearFitBtn->setToolTip(u"Remove the fitted Gaussian overlay and its summary."_s);
    toolRow->addWidget(clearFitBtn);
    toolRow->addWidget(m_btnPin);
    toolRow->addWidget(m_btnClearPins);
    // A compact header keeps Smooth and Fit Gaussian and moves the rest behind "⋯".
    m_specMoreBtn = new QToolButton();
    m_specMoreBtn->setText(QString(QChar(0x22EF)));
    m_specMoreBtn->setPopupMode(QToolButton::InstantPopup);
    m_specMoreBtn->setCursor(Qt::PointingHandCursor);
    m_specMoreBtn->setStyleSheet(pillCss);
    m_specMoreBtn->setToolTip(u"More controls (lines, fit range, comparison curves, save)"_s);
    auto *moreMenu = new QMenu(m_specMoreBtn);
    m_specMoreBtn->setMenu(moreMenu);
    QObject::connect(moreMenu, &QMenu::aboutToShow, this, [this, moreMenu]() { this->fillMoreMenu(moreMenu); });
    m_specMoreBtn->hide();
    toolRow->addWidget(m_specMoreBtn);
    m_compactHidden << loadLinesBtn << clearLinesBtn << m_fitRangeCombo << clearFitBtn << m_btnPin
                    << m_btnClearPins;
    col->addLayout(toolRow);

    QObject::connect(m_smoothCombo, qOverload<int>(&QComboBox::currentIndexChanged),
                     this, [this](int) { this->applySmoothAndReplot(); });
    QObject::connect(loadLinesBtn,  &QPushButton::clicked,
                     this, &ProfileWidget::loadLineIdFile);
    QObject::connect(clearLinesBtn, &QPushButton::clicked,
                     this, &ProfileWidget::clearLineIdOverlay);
    QObject::connect(m_btnFit,      &QPushButton::clicked,
                     this, &ProfileWidget::requestLineFit);
    QObject::connect(clearFitBtn,   &QPushButton::clicked,
                     this, &ProfileWidget::clearFitNow);
    QObject::connect(m_btnPin,      &QPushButton::clicked,
                     this, [this]() { this->pinCurrentSpectrum(); });
    QObject::connect(m_btnClearPins, &QPushButton::clicked,
                     this, &ProfileWidget::clearPinnedSpectra);
    refreshPinButtons();

    // Insert the header at the very top of the widget's outer layout.
    auto *vLayout = qobject_cast<QVBoxLayout *>(this->layout());
    vLayout->insertWidget(0, m_specHeader);

    // A right-click on the plot is the host's to answer (the cube's row removes a spectrum
    // with it): this finds which curve is under the cursor.
    ui->plot1->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(ui->plot1, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QString tag = m_primaryTag;
        double best = 12.0;   // px: a click farther from every curve is on the plot, not a curve
        const int graphs = ui->plot1->graphCount();
        for (int i = 0; i < graphs; ++i) {
            QCPGraph *g = ui->plot1->graph(i);
            const double d = g->selectTest(pos, false);
            if (d < 0.0 || d >= best)
                continue;
            best = d;
            if (g == ui->plot1->graph(0))
                tag = m_primaryTag;
            else if (const qsizetype k = m_overlayGraphs.indexOf(g); k >= 0 && k < m_overlayTags.size())
                tag = m_overlayTags[k];
            else
                tag.clear();   // a comparison overlay: no product behind it
        }
        emit curveMenuRequested(ui->plot1->mapToGlobal(pos), tag);
    });

    // ── STATS BAR (below the plot, above the footer) ────────────────────────
    m_specStatsBar = new QFrame(this);
    m_specStatsBar->setObjectName(u"profileSpecStats"_s);
    m_specStatsBar->setStyleSheet(
            u"QFrame#profileSpecStats {"
            u"  background: %1;"
            u"  border-top: 1px solid %2;"
            u"}"_s.arg(tHeaderBg(), tBorder()));
    auto *statsLayout = new QHBoxLayout(m_specStatsBar);
    statsLayout->setContentsMargins(14, 6, 14, 6);

    m_specStatsLabel = new QLabel(u"-"_s);
    m_specStatsLabel->setStyleSheet(
            u"font-size: 11px; color: %1; background: transparent; "
            u"font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"_s.arg(tValue()));
    m_specStatsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statsLayout->addWidget(m_specStatsLabel, /*stretch=*/1);

    // Insert immediately before the footer (which was appended last by
    // buildSaveFooter); index -1 doesn't work in QVBoxLayout, so compute it.
    const int footerIdx = vLayout->count() - 1;
    vLayout->insertWidget(footerIdx, m_specStatsBar);

    refreshSpectrumHeader();
}

void ProfileWidget::onFitRangePicked(int index)
{
    if (!m_fitRangeCombo)
        return;
    const auto mode = static_cast<visivo::linefit::RangeMode>(m_fitRangeCombo->itemData(index).toInt());
    if (mode == visivo::linefit::RangeMode::Typed && !editTypedFitRange()) {
        this->setFitRangeMode(m_fitRangeMode);
        return;
    }
    this->setFitRangeMode(mode);
}

void ProfileWidget::setChromeMode(ChromeMode mode)
{
    m_chromeMode = mode;
    if (!m_specHeader)
        return;
    if (mode == ChromeMode::Compact) {
        this->applyChromeCompact(true);
        return;
    }
    // Back to deciding by height: from where the plot stands, without the hysteresis.
    this->applyChromeCompact(!hostedInRow() && this->height() < 340);
}

void ProfileWidget::updateChromeForHeight()
{
    if (!m_specHeader || m_chromeMode == ChromeMode::Compact || hostedInRow())
        return;
    // Two thresholds, so the change of height the switch itself brings cannot flip it back.
    constexpr int kEnterBelow = 340;
    constexpr int kLeaveAbove = 400;
    const bool compact = m_chromeCompact ? this->height() < kLeaveAbove : this->height() < kEnterBelow;
    if (compact != m_chromeCompact)
        this->applyChromeCompact(compact);
}

void ProfileWidget::applyChromeCompact(bool compact)
{
    if (!m_specHeader || compact == m_chromeCompact)
        return;
    m_chromeCompact = compact;
    for (QWidget *w : std::as_const(m_compactHidden))
        if (w)
            w->setVisible(!compact);
    if (!compact) {
        // The line-list buttons stay out of a spatial profile.
        if (m_spatialProfile) {
            if (m_btnLoadLines) m_btnLoadLines->hide();
            if (m_btnClearLines) m_btnClearLines->hide();
        }
        this->refreshSpectrumHeader();   // the live badge shows in probe mode only
    }
    if (m_specMoreBtn)
        m_specMoreBtn->setVisible(compact);
    if (m_specStatsBar)
        m_specStatsBar->setVisible(!compact);
    if (m_specFooter)
        m_specFooter->setVisible(!compact);
    if (m_specHeaderLayout) {
        m_specHeaderLayout->setContentsMargins(compact ? QMargins(8, 3, 8, 3) : QMargins(14, 10, 14, 10));
        m_specHeaderLayout->setSpacing(compact ? 2 : 4);
    }
    if (this->layout())
        this->layout()->invalidate();
    this->updateGeometry();
}

void ProfileWidget::applyShortPlotStyle()
{
    if (!ui->plot1 || !m_specHeader)
        return;
    if (!m_baseStyleSaved)
        this->setStackedStyle(m_stacked, m_stackShowsX);   // saves the look it starts from
    namespace sr = visivo::spectrumrow;
    const int plotH = ui->plot1->height();
    const int area = sr::curveHeightIn(plotH, m_stacked, m_stackShowsX);
    bool changed = false;
    // Value ticks: as many as the axis can carry, written short on a short one.
    if (QCPAxisTicker *t = ui->plot1->yAxis->ticker().data()) {
        const int want = sr::yTickCountFor(area, m_baseTickCountY);
        if (t->tickCount() != want) {
            t->setTickCount(want);
            changed = true;
        }
    }
    const bool shortLabels = sr::shortTickLabels(area);
    const QString format = shortLabels ? u"g"_s : m_baseNumberFormat;
    const int precision = shortLabels ? 3 : m_baseNumberPrecision;
    if (ui->plot1->yAxis->numberFormat() != format || ui->plot1->yAxis->numberPrecision() != precision) {
        ui->plot1->yAxis->setNumberFormat(format);
        ui->plot1->yAxis->setNumberPrecision(precision);
        changed = true;
    }
    const bool beside = sr::legendBesidePlot(plotH, !m_legendSide.isNull());
    if (ui->plot1->legend->visible() && beside != !m_legendSide.isNull()) {
        this->placeLegend(beside);
        changed = true;
    }
    if (changed)
        ui->plot1->replot(QCustomPlot::rpQueuedReplot);
}

void ProfileWidget::setLegendShown(bool shown)
{
    ui->plot1->legend->setVisible(shown);
    if (!shown) {
        this->placeLegend(false);   // an empty legend beside the plot would still keep its room
        return;
    }
    if (m_specHeader)
        this->placeLegend(visivo::spectrumrow::legendBesidePlot(ui->plot1->height(), !m_legendSide.isNull()));
}

void ProfileWidget::placeLegend(bool beside)
{
    if (beside == !m_legendSide.isNull())
        return;
    QCPLegend *legend = ui->plot1->legend;
    QCPLayoutGrid *grid = ui->plot1->plotLayout();
    QCPAxisRect *rect = ui->plot1->axisRect();
    if (beside) {
        int row = -1, col = -1;
        for (int r = 0; r < grid->rowCount() && row < 0; ++r)
            for (int c = 0; c < grid->columnCount(); ++c)
                if (grid->element(r, c) == rect) {
                    row = r;
                    col = c;
                    break;
                }
        if (row < 0)
            return;
        // A cell of its own to the right of the axes, as wide as the legend needs and no wider,
        // the legend at its top (the empty element below takes the rest of the height).
        auto *side = new QCPLayoutGrid;
        side->setMargins(QMargins(4, 0, 0, 0));
        side->addElement(0, 0, legend);
        side->addElement(1, 0, new QCPLayoutElement(ui->plot1));
        side->setRowStretchFactor(1, 100);
        grid->addElement(row, col + 1, side);
        grid->setColumnStretchFactor(col + 1, 0.001);
        m_legendSide = side;
    } else {
        rect->insetLayout()->addElement(legend, Qt::AlignTop | Qt::AlignRight);   // leaves the side cell
        grid->remove(m_legendSide.data());
        grid->simplify();
        m_legendSide = nullptr;
    }
}

void ProfileWidget::fillMoreMenu(QMenu *menu)
{
    menu->clear();
    // The controls the compact header left out are the same buttons: each entry clicks its own.
    const auto addButton = [&](QPushButton *b) {
        if (!b)
            return;
        QAction *a = menu->addAction(b->text());
        a->setEnabled(b->isEnabled());
        a->setToolTip(b->toolTip());
        QObject::connect(a, &QAction::triggered, b, [b]() { b->click(); });
    };
    if (!m_spatialProfile) {
        addButton(m_btnLoadLines);
        addButton(m_btnClearLines);
        menu->addSeparator();
    }
    if (m_fitRangeCombo) {
        QMenu *range = menu->addMenu(u"Fit range"_s);
        for (int i = 0; i < m_fitRangeCombo->count(); ++i) {
            QAction *a = range->addAction(m_fitRangeCombo->itemText(i));
            a->setCheckable(true);
            a->setChecked(i == m_fitRangeCombo->currentIndex());
            QObject::connect(a, &QAction::triggered, this, [this, i]() { this->onFitRangePicked(i); });
        }
    }
    addButton(m_btnClearFit);
    menu->addSeparator();
    addButton(m_btnPin);
    addButton(m_btnClearPins);
    menu->addSeparator();
    addButton(m_btnSaveCsv);
    if (!m_spatialProfile)   // a profile along a path has no spectral axis to write
        addButton(m_btnSaveFits);
    addButton(m_btnSavePlot1);
}

bool ProfileWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == ui->plot1 && event->type() == QEvent::Resize && m_specHeader)
        this->applyShortPlotStyle();
    if (watched == m_specHeader && event->type() == QEvent::ToolTip && m_chromeCompact) {
        // What a compact header leaves out: what the spectrum is, and its statistics.
        QStringList lines;
        if (m_specMetaLabel && !m_specMetaLabel->text().isEmpty() && m_specMetaLabel->text() != u"-"_s)
            lines << m_specMetaLabel->text();
        if (m_specStatsLabel && !m_specStatsLabel->text().isEmpty() && m_specStatsLabel->text() != u"-"_s)
            lines << m_specStatsLabel->text();
        if (!lines.isEmpty()) {
            QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), lines.join(u"\n"_s),
                               m_specHeader);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ProfileWidget::refreshSpectrumHeader()
{
    if (!m_specHeader) return;

    // Region mode: no Live/Pinned concept (the spectrum is a one-shot mean
    // computed over a fixed region) and no "click to pin" hint. Show the
    // region description instead.
    if (this->usageMode == UsageMode::RegionStatic) {
        if (m_specStatusLabel) m_specStatusLabel->hide();
        QString text = m_regionMetaLine.isEmpty() ? u"Region spectrum"_s : m_regionMetaLine;
        if (!m_regionExtraLine.isEmpty()) {
            text += u"\n"_s + m_regionExtraLine;
        }
        m_specMetaLabel->setText(text);
        return;
    }

    // ── Probe-live (pixel) mode ────────────────────────────────────────────
    if (m_specStatusLabel) m_specStatusLabel->setVisible(!m_chromeCompact);

    // Status badge — coloured pill: 🟢 Live | 🔒 Pinned
    if (m_frozen) {
        m_specStatusLabel->setText(u"\U0001F512 Held"_s);
        m_specStatusLabel->setStyleSheet(
                u"font-size: 11px; font-weight: 600; padding: 3px 8px; border-radius: 4px;"
                u"background: rgba(232,168,64,0.18); color: %1;"_s.arg(tWarn()));
    } else {
        m_specStatusLabel->setText(u"\U0001F7E2 Live"_s);
        m_specStatusLabel->setStyleSheet(
                u"font-size: 11px; font-weight: 600; padding: 3px 8px; border-radius: 4px;"
                u"background: rgba(93,168,122,0.18); color: %1;"_s.arg(tLive()));
    }

    // Meta row — filename, pixel coords, optional WCS, plus a one-line
    // hint that documents the click-to-pin interaction. Hint disappears
    // once a pixel has been pinned (it's just for discoverability).
    QStringList parts;
    if (!m_fileLabel.isEmpty()) parts << m_fileLabel;
    if (m_pixelX >= 0 && m_pixelY >= 0)
        parts << u"pixel (%1, %2)"_s.arg(m_pixelX).arg(m_pixelY);
    if (!m_wcsLabel.isEmpty()) parts << m_wcsLabel;
    QString text = parts.join(u"  ·  "_s);
    if (m_frozen) {
        text += u"\nHeld at this pixel. Click the slice to resume tracking."_s;
    } else {
        text += u"\nHover the slice for a live preview; click a pixel to hold its spectrum."_s;
    }
    m_specMetaLabel->setText(text);
}

// ── Spectral smoothing (display only) ────────────────────────────────────────
// Applies a 1-D convolution kernel to m_lastSpectrumValues and replots.
// The raw data is not modified; CSV export always saves the original.

namespace {
QVector<double> convolve1D(const QVector<double> &data,
                           const QVector<double> &kernel)
{
    const int n = data.size();
    const int k = kernel.size();
    const int half = k / 2;
    QVector<double> out(n);
    for (int i = 0; i < n; ++i) {
        double sum = 0.0;
        double wsum = 0.0;
        for (int j = 0; j < k; ++j) {
            const int idx = i + j - half;
            if (idx >= 0 && idx < n && std::isfinite(data[idx])) {
                sum  += kernel[j] * data[idx];
                wsum += kernel[j];
            }
        }
        out[i] = (wsum > 0.0) ? sum / wsum : data[i];
    }
    return out;
}

QVector<double> gaussianKernel(double sigma)
{
    const int half = static_cast<int>(std::ceil(3.0 * sigma));
    const int size = 2 * half + 1;
    QVector<double> k(size);
    for (int i = 0; i < size; ++i) {
        const double x = i - half;
        k[i] = std::exp(-0.5 * x * x / (sigma * sigma));
    }
    return k;
}
} // namespace

void ProfileWidget::applySmoothAndReplot()
{
    if (m_dialogInProgress) return;
    if (m_lastSpectrumKey.isEmpty() || m_lastSpectrumValues.isEmpty()) return;
    if (!m_smoothCombo) return;

    const QVector<double> smoothed = displayedSpectrumValues();

    // Replot with smoothed data; keep the original in m_lastSpectrum* for
    // the next smooth-change and for CSV export.
    if (ui->plot1->graphCount() > 0) {
        ui->plot1->graph(0)->setData(m_lastSpectrumKey, smoothed);
        this->rescaleToData();
        ui->plot1->replot();
    }
    refreshSpectrumStats(m_lastSpectrumKey, smoothed);
}

QVector<double> ProfileWidget::displayedSpectrumValues() const
{
    const int mode = m_smoothCombo ? m_smoothCombo->currentData().toInt() : 0;
    if (mode == 1) {                       // Hanning (3-tap)
        return convolve1D(m_lastSpectrumValues, { 0.25, 0.5, 0.25 });
    } else if (mode >= 3 && mode < 10) {   // Boxcar of width N
        return convolve1D(m_lastSpectrumValues, QVector<double>(mode, 1.0));
    } else if (mode == 10) {
        return convolve1D(m_lastSpectrumValues, gaussianKernel(1.0));
    } else if (mode == 20) {
        return convolve1D(m_lastSpectrumValues, gaussianKernel(2.0));
    }
    return m_lastSpectrumValues;           // "None" — raw
}

void ProfileWidget::setRegionContext(const QString &shapeLabel,
                                     int validPixels, int totalPixels,
                                     const QString &extraInfo)
{
    if (m_dialogInProgress) return;
    QStringList parts;
    if (!shapeLabel.isEmpty()) parts << shapeLabel + u" region"_s;
    if (totalPixels > 0) {
        parts << u"%1 / %2 valid pixels"_s.arg(validPixels).arg(totalPixels);
    } else if (validPixels > 0) {
        parts << u"%1 valid pixels"_s.arg(validPixels);
    }
    m_regionMetaLine  = parts.join(u"  ·  "_s);
    m_regionExtraLine = extraInfo;
    refreshSpectrumHeader();
}

void ProfileWidget::setSpectrumMeta(const QString &metaLine, const QString &extraLine)
{
    // Generic (non-region) header line for a 1-D product mounted in a pane (Stack, Pin, …) —
    // replaces the region-pixel semantics of setRegionContext so a reused slot's ProfileWidget
    // does not keep showing "Region spectrum" / a prior product's description.
    if (m_dialogInProgress) return;
    m_regionMetaLine  = metaLine;
    m_regionExtraLine = extraLine;
    refreshSpectrumHeader();
}

void ProfileWidget::setSpatialProfileTitle(const QString &title)
{
    if (m_specTitleLabel)
        m_specTitleLabel->setText(title);
    if (m_btnLoadLines)
        m_btnLoadLines->hide();
    if (m_btnClearLines)
        m_btnClearLines->hide();
    this->setSavesProfile(true);
}

void ProfileWidget::setSavesProfile(bool profile)
{
    m_spatialProfile = profile;
    const visivo::ProfileSaveWording w = visivo::profileSaveWording(profile);
    if (m_btnSavePlot1)
        m_btnSavePlot1->setText(w.pngButton);
    if (m_btnSaveCsv)
        m_btnSaveCsv->setText(w.csvButton);
    // Only a spectrum has the 1-D FITS table; a profile along a path has no spectral axis.
    if (m_btnSaveFits) {
        m_btnSaveFits->setText(w.fitsButton);
        m_btnSaveFits->setVisible(!profile && m_btnSaveCsv && !m_btnSaveCsv->isHidden());
    }
}

void ProfileWidget::setSpectrumAxisLabels(const QString &xLabel, const QString &yLabel)
{
    // Refresh the spectrum axis titles WITHOUT re-running setupSpectrumPlot (which insertRow(0)s
    // a title element and would accumulate rows). Lets a slot reused for a different product
    // (e.g. a channel-axis stack after a velocity-axis pin) show correct labels.
    this->setSavesProfile(false);   // a slot reused for a spectrum saves spectra
    if (!ui->plot1) return;
    // A CHANGED spectral axis invalidates the line-ID overlay: its markers are
    // stored as coordinates ON THAT AXIS (rest frequency + redshift + unit have
    // already been folded in), so a slot reused for a channel-axis product would
    // keep drawing them at meaningless positions. Drop them rather than lie.
    const QString prevX = m_xLabelText;
    const QString newX = xLabel.isEmpty() ? u"Spectral axis"_s : xLabel;
    if (!prevX.isEmpty() && prevX != newX) {
        clearLineIdOverlay();
        // …and the axis CONTEXT with them. Keeping the cube's CTYPE / unit /
        // RESTFRQ after the pane moved to a product on another axis (a stacked
        // spectrum in channels, say) made a fresh Load Lines convert to the
        // cube's velocity numbers and draw them as channel indices. The
        // owner re-supplies the context when it applies; until then the loader
        // refuses rather than inventing positions.
        m_axisCtype.clear();
        m_axisUnit.clear();
        m_axisRestFreqHz = 0.0;
    }
    const QString prevY = m_yLabelText;
    m_xLabelText = newX;
    m_yLabelText = yLabel.isEmpty() ? u"Intensity"_s : yLabel;
    this->applyAxisTitles();
    // Mirror setupSpectrumPlot's CSV-header cache so a reused slot exports the CURRENT product's
    // axis names, not the first product's.
    m_lastSpectrumXLabel = xLabel.isEmpty() ? u"spectral_axis"_s : xLabel;
    m_lastSpectrumYLabel = yLabel.isEmpty() ? u"intensity"_s     : yLabel;
    ui->plot1->replot();
    // Show as changed the unit: the stats line, written in the old one, is written again.
    namespace sr = visivo::spectrumrow;
    // (the integral is in value x spectral unit, so a change of the spectral axis counts too)
    if ((sr::writtenUnitOfAxisTitle(prevY) != sr::writtenUnitOfAxisTitle(m_yLabelText)
         || sr::writtenUnitOfAxisTitle(prevX) != sr::writtenUnitOfAxisTitle(m_xLabelText))
        && !m_lastSpectrumKey.isEmpty() && !m_lastSpectrumValues.isEmpty())
        this->refreshSpectrumStats(m_lastSpectrumKey, this->displayedSpectrumValues());
}

void ProfileWidget::applyAxisTitles()
{
    // The image profile sets its axis titles itself (sky coordinates or pixels) and keeps no
    // copy here: with nothing to restore, leave them alone rather than blank them.
    if (!ui->plot1 || (m_xLabelText.isEmpty() && m_yLabelText.isEmpty()))
        return;
    const bool showX = !m_stacked || m_stackShowsX;
    ui->plot1->xAxis->setLabel(showX ? m_xLabelText : QString());
    ui->plot1->yAxis->setLabel(m_stacked ? visivo::spectrumrow::shortYLabel(m_yLabelText)
                                         : m_yLabelText);
}

void ProfileWidget::setStackedStyle(bool stacked, bool showXAxis)
{
    if (!ui->plot1)
        return;
    if (!m_baseStyleSaved) {
        m_baseStyleSaved = true;
        m_baseTickFont = ui->plot1->xAxis->tickLabelFont();
        m_baseLabelFont = ui->plot1->xAxis->labelFont();
        m_baseLayoutMargins = ui->plot1->plotLayout()->margins();
        if (this->layout())
            m_baseContentsMargins = this->layout()->contentsMargins();
        if (auto *te = qobject_cast<QCPTextElement *>(ui->plot1->plotLayout()->element(0, 0))) {
            m_baseTitleFont = te->font();
            m_baseTitleMargins = te->margins();
        }
        m_baseTickCountX = ui->plot1->xAxis->ticker()->tickCount();
        m_baseTickCountY = ui->plot1->yAxis->ticker()->tickCount();
        m_baseNumberFormat = ui->plot1->yAxis->numberFormat();
        m_baseNumberPrecision = ui->plot1->yAxis->numberPrecision();
        if (ui->plot2) {
            m_baseTickCountX2 = ui->plot2->xAxis->ticker()->tickCount();
            m_baseTickCountY2 = ui->plot2->yAxis->ticker()->tickCount();
            m_basePlot2Tick = ui->plot2->xAxis->tickLabelFont();
            m_basePlot2Label = ui->plot2->xAxis->labelFont();
            if (auto *te = qobject_cast<QCPTextElement *>(ui->plot2->plotLayout()->element(0, 0)))
                m_basePlot2Title = te->font();
        }
    }
    if (m_stacked == stacked && m_stackShowsX == showXAxis)
        return;
    m_stacked = stacked;
    m_stackShowsX = showXAxis;
    const bool showX = !stacked || showXAxis;
    QFont tick = m_baseTickFont, label = m_baseLabelFont;
    // A font set in pixels has no point size to shrink: it keeps its size.
    if (stacked && tick.pointSizeF() > 0)
        tick.setPointSizeF(std::max(6.0, tick.pointSizeF() - 1.5));
    if (stacked && label.pointSizeF() > 0)
        label.setPointSizeF(std::max(6.0, label.pointSizeF() - 1.5));
    for (QCPAxis *axis : { ui->plot1->xAxis, ui->plot1->yAxis }) {
        axis->setTickLabelFont(tick);
        axis->setLabelFont(label);
        axis->setLabelPadding(stacked ? 1 : 0);
        axis->setPadding(0);
    }
    // The tick labels of the shared x axis only where it is drawn: the plots above it sit tight.
    ui->plot1->xAxis->setTickLabels(showX);
    if (!stacked)
        ui->plot1->axisRect()->setMinimumMargins(QMargins());   // no longer lined up with others
    ui->plot1->plotLayout()->setMargins(stacked ? QMargins(3, 1, 3, 1) : m_baseLayoutMargins);
    // The widget's own margin around the plot is dead room (the style gives a layout 10 to 20 px):
    // a stacked plot has none, so it is all plot, and a wheel over it zooms it.
    if (this->layout())
        this->layout()->setContentsMargins(stacked ? QMargins() : m_baseContentsMargins);
    if (auto *te = qobject_cast<QCPTextElement *>(ui->plot1->plotLayout()->element(0, 0))) {
        QFont f = m_baseTitleFont;
        if (stacked && f.pointSizeF() > 0)
            f.setPointSizeF(std::max(7.0, f.pointSizeF() - 3.0));
        te->setFont(f);
        te->setMargins(stacked ? QMargins(0, 0, 0, 0) : m_baseTitleMargins);
    }
    // Fewer ticks when compact: the labels of a short axis would print over each other.
    auto setTicks = [stacked](QCPAxis *axis, int base, int compact) {
        if (axis && axis->ticker())
            axis->ticker()->setTickCount(stacked ? compact : base);
    };
    setTicks(ui->plot1->xAxis, m_baseTickCountX, 4);
    // (The value ticks of this plot follow its height: applyShortPlotStyle.)
    if (ui->plot2) {
        setTicks(ui->plot2->xAxis, m_baseTickCountX2, 4);
        setTicks(ui->plot2->yAxis, m_baseTickCountY2, 3);
    }
    // The second plot of an image profile (the column one) takes the same smaller type.
    if (ui->plot2 && ui->plot2->isVisibleTo(this)) {
        QFont t2 = m_basePlot2Tick, l2 = m_basePlot2Label;
        if (stacked && t2.pointSizeF() > 0)
            t2.setPointSizeF(std::max(6.0, t2.pointSizeF() - 1.5));
        if (stacked && l2.pointSizeF() > 0)
            l2.setPointSizeF(std::max(6.0, l2.pointSizeF() - 1.5));
        for (QCPAxis *axis : { ui->plot2->xAxis, ui->plot2->yAxis }) {
            axis->setTickLabelFont(t2);
            axis->setLabelFont(l2);
            axis->setLabelPadding(stacked ? 1 : 0);
        }
        if (auto *te = qobject_cast<QCPTextElement *>(ui->plot2->plotLayout()->element(0, 0))) {
            QFont f = m_basePlot2Title;
            if (stacked && f.pointSizeF() > 0)
                f.setPointSizeF(std::max(7.0, f.pointSizeF() - 3.0));
            te->setFont(f);
            te->setMargins(stacked ? QMargins(0, 0, 0, 0) : m_baseTitleMargins);
        }
        ui->plot2->replot();
    }
    this->applyAxisTitles();
    this->applyShortPlotStyle();
    ui->plot1->replot();
    if (stacked && !m_wheelRouted) {
        // A wheel over the plot's title (outside its axis area) zooms it too.
        m_wheelRouted = true;
        QObject::connect(ui->plot1, &QCustomPlot::mouseWheel, this, [this](QWheelEvent *e) {
            if (m_stacked && !ui->plot1->axisRect()->outerRect().contains(e->position().toPoint()))
                this->zoomWheelAt(e->globalPosition().toPoint(), e->angleDelta(), e->modifiers());
        });
    }
}

// ── Calls from the host window ───────────────────────────────────────────────

int ProfileWidget::chromeHeight() const
{
    int h = 0;
    for (const QWidget *w : { static_cast<const QWidget *>(m_specHeader),
                              static_cast<const QWidget *>(m_specStatsBar),
                              static_cast<const QWidget *>(m_specFooter) })
        if (w && !w->isHidden())
            h += w->sizeHint().height();
    return h;
}

int ProfileWidget::compactChromeHeight() const
{
    // One line: the smoothing box (the tallest control) and the header's slim margins.
    return (m_smoothCombo ? m_smoothCombo->sizeHint().height() : 24) + 8;
}

void ProfileWidget::fitGaussianNow()        { this->requestLineFit(); }
void ProfileWidget::clearFitNow()
{
    // A fit is an interpretation laid over the data, so it must be removable —
    // it used to survive until the spectrum itself changed, which for a pinned
    // product is never.
    //
    // No early return when there is no overlay yet, and the generation bump goes
    // FIRST: the pending reply's only staleness test is that counter, so a fit
    // still in flight would otherwise land after the clear and put the curve
    // straight back.
    ++m_spectrumGeneration;
    this->clearFitOverlay();
    // The stats bar currently holds the FIT's summary (overlayLineFit wrote it
    // there, with the correlated-channel caveat as its tooltip). Leaving it would
    // republish the fit's numbers to the Inspector through spectrumChanged()
    // while hasFit() already says there is none.
    if (m_specStatsLabel)
        m_specStatsLabel->setToolTip(QString());
    if (!m_lastSpectrumKey.isEmpty() && !m_lastSpectrumValues.isEmpty() && m_smoothCombo)
        this->applySmoothAndReplot();   // the spectrum's own statistics, and a replot
    else if (ui->plot1)
        ui->plot1->replot();
    emit spectrumChanged();   // the Inspector's Clear Fit greys itself out again
}
void ProfileWidget::saveSpectrumCsvNow()    { this->saveSpectrumCsv(); }

QString ProfileWidget::spectrumXAxisLabel() const
{
    return ui->plot1 ? ui->plot1->xAxis->label() : QString();
}

QString ProfileWidget::statsText() const
{
    return m_specStatsLabel ? m_specStatsLabel->text() : QString();
}

void ProfileWidget::refreshSpectrumStats(const QVector<double> &spectralKey,
                                         const QVector<double> &values)
{
    if (!m_specStatsLabel || values.isEmpty()) {
        if (m_specStatsLabel) m_specStatsLabel->setText(u"-"_s);
        emit spectrumChanged();
        return;
    }
    // The figures carry the unit the value axis names, which follows Show as.
    const visivo::spectrumstats::Stats stats = visivo::spectrumstats::compute(spectralKey, values);
    m_specStatsLabel->setText(visivo::spectrumstats::text(
            stats, visivo::spectrumrow::writtenUnitOfAxisTitle(m_yLabelText),
            visivo::spectrumrow::writtenUnitOfAxisTitle(m_xLabelText)));
    emit spectrumChanged();
}

void ProfileWidget::setKeepZoomOnUpdate(bool on)
{
    if (!ui->plot1 || m_keepZoom == on)
        return;
    m_keepZoom = on;
    m_userZoomed = false;
    if (!on)
        return;
    // A range that moves other than by our own rescale is the user's (wheel, drag, or the x range
    // of a linked plot): it is kept while the curve is replaced by the next live update.
    using RangeSignal = void (QCPAxis::*)(const QCPRange &);
    QObject::connect(ui->plot1->xAxis, static_cast<RangeSignal>(&QCPAxis::rangeChanged), this,
                     [this](const QCPRange &) {
                         if (!m_rescaling)
                             m_userZoomed = true;
                     });
}

void ProfileWidget::rescaleToData()
{
    const bool keep = m_keepZoom && m_userZoomed;
    QCPRange x, y;
    if (keep) {
        x = ui->plot1->xAxis->range();
        y = ui->plot1->yAxis->range();
    }
    m_rescaling = true;
    ui->plot1->rescaleAxes();
    if (keep) {
        ui->plot1->xAxis->setRange(x);
        ui->plot1->yAxis->setRange(y);
    }
    m_rescaling = false;
}

void ProfileWidget::setSpectrumContext(const QString &fileLabel,
                                        int pixelX, int pixelY,
                                        const QString &wcsLabel)
{
    if (m_dialogInProgress) return;   // suppress label mutations while saving
    // Another line of sight is another curve: its own range, not the zoom of the last one.
    if (pixelX != m_pixelX || pixelY != m_pixelY)
        m_userZoomed = false;
    m_fileLabel = fileLabel;
    m_pixelX    = pixelX;
    m_pixelY    = pixelY;
    m_wcsLabel  = wcsLabel;
    refreshSpectrumHeader();
}

void ProfileWidget::setSpectrumFrozen(bool frozen)
{
    if (m_dialogInProgress) return;   // suppress badge mutations while saving
    if (this->usageMode == UsageMode::RegionStatic) return; // no Live/Pinned in region mode
    if (m_frozen == frozen) return;
    m_frozen = frozen;
    refreshSpectrumHeader();
}

void ProfileWidget::setSpectrumCurrentChannel(double spectralValueAtChannel)
{
    // Draw a vertical reference line at the current slice's spectral value
    // so the user always knows which channel the slice viewer is showing.
    // Pass NaN to remove the marker.
    if (m_dialogInProgress) return;   // suppress replot while saving
    if (!ui->plot1) return;
    if (!std::isfinite(spectralValueAtChannel)) {
        if (m_channelMarker) {
            ui->plot1->removeItem(m_channelMarker);
            m_channelMarker = nullptr;
            ui->plot1->replot();
        }
        return;
    }
    if (!m_channelMarker) {
        m_channelMarker = new QCPItemLine(ui->plot1);
        m_channelMarker->setPen(QPen(QColor(tPrimary()), 1.0, Qt::DashLine));
        // From the bottom to the top of the plot whatever the value axis does: the cursor
        // lives on in a row whose plots rescale at every update.
        m_channelMarker->start->setTypeY(QCPItemPosition::ptAxisRectRatio);
        m_channelMarker->end->setTypeY(QCPItemPosition::ptAxisRectRatio);
        // Drawn only while it lies inside the x range. A spectrum just added replots before
        // its axis has the data range, and a value in Hz on the default 0..5 axis is a
        // pixel position beyond an int, which QCustomPlot's rounding does not survive
        // (#944). The marker is the context: removing it ends the connection.
        QCPItemLine *marker = m_channelMarker;
        connect(ui->plot1->xAxis, qOverload<const QCPRange &>(&QCPAxis::rangeChanged), marker,
                [marker](const QCPRange &range) {
                    marker->setVisible(range.contains(marker->start->coords().x()));
                });
    }
    m_channelMarker->start->setCoords(spectralValueAtChannel, 0.0);
    m_channelMarker->end->setCoords(spectralValueAtChannel, 1.0);
    m_channelMarker->setVisible(ui->plot1->xAxis->range().contains(spectralValueAtChannel));
    ui->plot1->replot();
}

void ProfileWidget::zoomWheelAt(const QPoint &globalPos, const QPoint &angleDelta,
                                Qt::KeyboardModifiers mods)
{
    if (!ui->plot1 || !ui->plot1->isVisible())
        return;
    QPoint at = ui->plot1->mapFromGlobal(globalPos);
    const QRect area = ui->plot1->axisRect()->rect();
    at.setX(std::clamp(at.x(), area.left(), area.right()));
    at.setY(std::clamp(at.y(), area.top(), area.bottom()));
    QWheelEvent wheel(QPointF(at), QPointF(ui->plot1->mapToGlobal(at)), QPoint(), angleDelta,
                      Qt::NoButton, mods, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(ui->plot1, &wheel);
}

QMargins ProfileWidget::naturalPlotAreaMargins()
{
    if (!ui->plot1)
        return {};
    // Laid out without drawing (no flash of the unaligned plot), then put back as it was.
    QCPAxisRect *rect = ui->plot1->axisRect();
    QCPLayout *layout = ui->plot1->plotLayout();
    const QMargins keep = rect->minimumMargins();
    rect->setMinimumMargins(QMargins());
    layout->update(QCPLayoutElement::upPreparation);
    layout->update(QCPLayoutElement::upMargins);
    const QMargins natural = rect->margins();
    rect->setMinimumMargins(keep);
    layout->update(QCPLayoutElement::upMargins);
    layout->update(QCPLayoutElement::upLayout);
    return natural;
}

void ProfileWidget::setPlotAreaMargins(int left, int right)
{
    if (!ui->plot1)
        return;
    QCPAxisRect *rect = ui->plot1->axisRect();
    const QMargins want(left, 0, right, 0);
    if (rect->minimumMargins() == want)
        return;
    rect->setMinimumMargins(want);
    ui->plot1->replot();
}

void ProfileWidget::setLinkedAxisSignals(bool on)
{
    if (!ui->plot1)
        return;
    for (const QMetaObject::Connection &c : std::as_const(m_linkConnections))
        QObject::disconnect(c);
    m_linkConnections.clear();
    if (!on)
        return;
    using RangeSignal = void (QCPAxis::*)(const QCPRange &);
    QPointer<ProfileWidget> self(this);
    m_linkConnections << QObject::connect(ui->plot1->xAxis, static_cast<RangeSignal>(&QCPAxis::rangeChanged),
                                          this, [self](const QCPRange &r) {
                                              if (self)
                                                  emit self->xRangeChanged(r.lower, r.upper);
                                          });
    m_linkConnections << QObject::connect(ui->plot1->yAxis, static_cast<RangeSignal>(&QCPAxis::rangeChanged),
                                          this, [self](const QCPRange &) {
                                              if (self)
                                                  emit self->yRangeChanged();
                                          });
    // A click that did not drag picks the channel under it; a drag pans, a wheel zooms.
    m_linkConnections << QObject::connect(ui->plot1, &QCustomPlot::mousePress, this,
                                          [self](QMouseEvent *e) {
                                              if (self && e->button() == Qt::LeftButton)
                                                  self->m_clickPress = e->pos();
                                          });
    m_linkConnections << QObject::connect(
            ui->plot1, &QCustomPlot::mouseRelease, this, [self](QMouseEvent *e) {
                if (!self || e->button() != Qt::LeftButton || self->m_pickComponent >= 0
                    || (e->pos() - self->m_clickPress).manhattanLength() > 3)
                    return;
                if (!self->ui->plot1->axisRect()->rect().contains(e->pos()))
                    return;
                emit self->channelPicked(self->ui->plot1->xAxis->pixelToCoord(e->pos().x()));
            });
}

void ProfileWidget::setSpectrumXRange(double lower, double upper)
{
    if (!ui->plot1 || m_dialogInProgress || !(upper > lower))
        return;
    const QCPRange now = ui->plot1->xAxis->range();
    if (now.lower == lower && now.upper == upper)
        return;
    ui->plot1->xAxis->setRange(lower, upper);
    ui->plot1->replot(QCustomPlot::rpQueuedReplot);
}

// ── Gaussian line fit (backend /v1/spectral/linefit) ─────────────────────────

void ProfileWidget::setBackend(const QString &url, const QString &token)
{
    m_backendUrl = url;
    m_backendToken = token;
    if (m_btnFit && !m_fitInProgress) m_btnFit->setEnabled(!url.isEmpty());
}

void ProfileWidget::clearFitOverlay()
{
    // The warning and caveats of a fit belong to that fit, not to the next
    // spectrum's stats.
    if (m_specStatsLabel) m_specStatsLabel->setToolTip(QString());
    if (!ui->plot1) return;
    if (m_fitGraph) { ui->plot1->removeGraph(m_fitGraph); m_fitGraph = nullptr; }
    if (m_fitLabel) { ui->plot1->removeItem(m_fitLabel);  m_fitLabel = nullptr; }
    // The many-component fit (issue #492): its curves, then the residual strip.
    for (QCPGraph *g : std::as_const(m_multiGraphs))
        ui->plot1->removeGraph(g);
    m_multiGraphs.clear();
    if (m_residualGraph) { ui->plot1->removeGraph(m_residualGraph); m_residualGraph = nullptr; }
    if (m_residualRect) {
        // remove() deletes the element; simplify() gives its row back.
        ui->plot1->plotLayout()->remove(m_residualRect);
        ui->plot1->plotLayout()->simplify();
        m_residualRect = nullptr;
    }
    delete m_residualGroup;
    m_residualGroup = nullptr;
    m_multiFit = visivo::linefit::MultiFitResult();
}

void ProfileWidget::populateFitRangeCombo(QComboBox *combo)
{
    if (!combo)
        return;
    combo->clear();
    combo->addItem(u"Fit visible range"_s, static_cast<int>(visivo::linefit::RangeMode::Visible));
    combo->addItem(u"Fit typed range…"_s, static_cast<int>(visivo::linefit::RangeMode::Typed));
    combo->addItem(u"Fit whole spectrum"_s, static_cast<int>(visivo::linefit::RangeMode::Whole));
    combo->setToolTip(
            u"Which channels the Gaussian fit sees. Visible: the x-range on screen (zoom on "
            u"the line). Typed: a range you enter. Whole: every channel, which can lock onto "
            u"an edge spike or a baseline dip instead of the line."_s);
}

void ProfileWidget::setFitRangeMode(visivo::linefit::RangeMode mode)
{
    m_fitRangeMode = mode;
    if (m_fitRangeCombo) {
        const int index = m_fitRangeCombo->findData(static_cast<int>(mode));
        if (index >= 0 && index != m_fitRangeCombo->currentIndex()) {
            const QSignalBlocker blocker(m_fitRangeCombo);
            m_fitRangeCombo->setCurrentIndex(index);
        }
    }
    emit spectrumChanged();
}

bool ProfileWidget::editTypedFitRange()
{
    double lower = m_fitTypedMin;
    double upper = m_fitTypedMax;
    const bool typedOnThisAxis = m_fitTypedAxisLabel == m_lastSpectrumXLabel;
    if ((!typedOnThisAxis || !std::isfinite(lower) || !std::isfinite(upper)) && ui->plot1) {
        lower = ui->plot1->xAxis->range().lower;
        upper = ui->plot1->xAxis->range().upper;
    }
    // On the heap and watched: the window can close while the dialog's own
    // event loop runs, and a stack dialog owned by it would be deleted twice.
    QPointer<ProfileWidget> self(this);
    QPointer<QDialog> dialog = new QDialog(this);
    dialog->setWindowTitle(u"Fit range"_s);
    auto *form = new QFormLayout(dialog);
    auto *hint = new QLabel(u"Fit only the channels between these two values (%1)."_s
                                    .arg(m_lastSpectrumXLabel),
                            dialog);
    hint->setWordWrap(true);
    form->addRow(hint);
    auto *validator = new QDoubleValidator(dialog);
    validator->setLocale(QLocale::c());
    auto *fromEdit = new QLineEdit(QString::number(lower, 'g', 10), dialog);
    auto *toEdit = new QLineEdit(QString::number(upper, 'g', 10), dialog);
    fromEdit->setValidator(validator);
    toEdit->setValidator(validator);
    form->addRow(u"From"_s, fromEdit);
    form->addRow(u"To"_s, toEdit);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    const int answer = dialog->exec();
    if (!self || !dialog)
        return false;
    const QString fromText = fromEdit->text().trimmed();
    const QString toText = toEdit->text().trimmed();
    delete dialog;
    if (answer != QDialog::Accepted)
        return false;
    bool okFrom = false;
    bool okTo = false;
    const double from = fromText.toDouble(&okFrom);
    const double to = toText.toDouble(&okTo);
    if (!okFrom || !okTo || !std::isfinite(from) || !std::isfinite(to) || from == to) {
        QMessageBox::information(this, u"Fit range"_s,
                                 u"Type two different numbers for the fit range."_s);
        return false;
    }
    m_fitTypedMin = std::min(from, to);
    m_fitTypedMax = std::max(from, to);
    m_fitTypedAxisLabel = m_lastSpectrumXLabel;
    return true;
}

visivo::linefit::FitWindow ProfileWidget::currentFitWindow() const
{
    using visivo::linefit::RangeMode;
    if (m_fitRangeMode == RangeMode::Typed)
        return visivo::linefit::windowFromRange(m_fitTypedMin, m_fitTypedMax, m_lastSpectrumKey);
    if (m_fitRangeMode == RangeMode::Visible && ui->plot1)
        return visivo::linefit::windowFromRange(ui->plot1->xAxis->range().lower,
                                                ui->plot1->xAxis->range().upper,
                                                m_lastSpectrumKey);
    return {};
}

bool ProfileWidget::prepareFitInput(int minChannels, const QString &what, QVector<double> *key,
                                    QVector<double> *values, visivo::linefit::FitWindow *window)
{
    if (m_backendUrl.isEmpty()) {
        QMessageBox::information(this, u"Line Fit"_s, u"Not connected to a backend."_s);
        return false;
    }
    // Keep only finite (key,value) pairs: region spectra contain NaN channels,
    // and Qt serialises non-finite doubles to JSON null, which the backend
    // cannot fit. Filtering here guarantees a clean, equal-length payload.
    const int n = std::min(m_lastSpectrumKey.size(), m_lastSpectrumValues.size());
    key->reserve(n);
    values->reserve(n);
    for (int i = 0; i < n; ++i) {
        const double k = m_lastSpectrumKey.at(i), v = m_lastSpectrumValues.at(i);
        if (std::isfinite(k) && std::isfinite(v)) { key->append(k); values->append(v); }
    }
    // A typed range is in the units of the axis it was typed on. After a
    // switch between velocity, frequency and channel it means nothing, and
    // fitting through it would quietly fit the wrong channels or all of them.
    if (m_fitRangeMode == visivo::linefit::RangeMode::Typed
        && m_fitTypedAxisLabel != m_lastSpectrumXLabel) {
        m_fitTypedMin = m_fitTypedMax = std::numeric_limits<double>::quiet_NaN();
        this->setFitRangeMode(visivo::linefit::RangeMode::Visible);
        QMessageBox::information(this, u"Line Fit"_s,
                u"The spectral axis changed since the fit range was typed, so the fit is "
                u"back to the visible range. Fit again, or type a new range."_s);
        return false;
    }
    *window = this->currentFitWindow();
    if (visivo::linefit::channelsInWindow(*key, *values, *window) < minChannels) {
        QMessageBox::information(this, u"Line Fit"_s,
                u"Need at least %1 finite spectral channels in the fit range to fit %2. "
                u"Widen the range."_s
                        .arg(minChannels)
                        .arg(what));
        return false;
    }
    return true;
}

void ProfileWidget::requestLineFit()
{
    QVector<double> key, values;
    visivo::linefit::FitWindow window;
    // The fit below always has a linear baseline: 5 parameters (amplitude,
    // centre, width, offset, slope), and the backend wants one channel more
    // than parameters so the residual has a degree of freedom.
    if (!this->prepareFitInput(6, u"a Gaussian with a baseline"_s, &key, &values, &window))
        return;
    const bool emission = visivo::linefit::looksLikeEmission(key, values, window);
    const QString url = m_backendUrl, token = m_backendToken;
    const int gen = m_spectrumGeneration;
    m_fitInProgress = true;
    if (m_btnFit) m_btnFit->setEnabled(false);
    emit spectrumChanged();   // Inspector disables its Fit button while the fit runs
    QPointer<ProfileWidget> self(this);
    auto *watcher = new QFutureWatcher<BackendLineFitResult>(this);
    QObject::connect(watcher, &QFutureWatcher<BackendLineFitResult>::finished, this,
                     [self, watcher, gen, window, emission]() {
        const BackendLineFitResult fit = watcher->result();
        watcher->deleteLater();
        if (!self) return;
        self->m_fitInProgress = false;
        if (self->m_btnFit) self->m_btnFit->setEnabled(!self->m_backendUrl.isEmpty());
        emit self->spectrumChanged();   // re-enable the Inspector Fit button
        if (self->m_spectrumGeneration != gen) return;  // spectrum changed → stale fit
        if (!fit.valid) {
            QMessageBox::warning(self, u"Line Fit"_s, u"Fit failed:\n%1"_s.arg(fit.error));
            return;
        }
        self->overlayLineFit(fit, visivo::linefit::warningText(fit, emission), window);
    });
    const double xMin = window.active ? window.xMin : std::numeric_limits<double>::quiet_NaN();
    const double xMax = window.active ? window.xMax : std::numeric_limits<double>::quiet_NaN();
    watcher->setFuture(QtConcurrent::run([url, token, key, values, xMin, xMax]() -> BackendLineFitResult {
        BackendClient c(url, token);
        return c.fitSpectralLine(values, key, /*withBaseline=*/true, xMin, xMax);
    }));
}

void ProfileWidget::overlayLineFit(const BackendLineFitResult &fit, const QString &warning,
                                   const visivo::linefit::FitWindow &window)
{
    if (!ui->plot1 || m_lastSpectrumKey.isEmpty()) return;
    this->clearFitOverlay();

    // Sample the fitted model (linear baseline + Gaussian) across the spectrum.
    double xmin = std::numeric_limits<double>::infinity();
    double xmax = -std::numeric_limits<double>::infinity();
    for (double k : m_lastSpectrumKey) {
        if (!std::isfinite(k)) continue;
        xmin = std::min(xmin, k);
        xmax = std::max(xmax, k);
    }
    // The model means nothing outside the channels it was fitted to.
    if (window.active) {
        xmin = std::max(xmin, window.xMin);
        xmax = std::min(xmax, window.xMax);
    }
    if (!std::isfinite(xmin) || !std::isfinite(xmax) || xmax <= xmin) return;
    const int n = 300;
    double sig = std::abs(fit.sigma);
    if (!std::isfinite(sig) || sig < 1e-12) sig = (xmax > xmin) ? (xmax - xmin) / 100.0 : 1.0;
    QVector<double> fx(n), fy(n);
    for (int i = 0; i < n; ++i) {
        const double x = xmin + (xmax - xmin) * static_cast<double>(i) / (n - 1);
        const double g = fit.peak * std::exp(-((x - fit.center) * (x - fit.center)) / (2.0 * sig * sig));
        fx[i] = x;
        fy[i] = fit.baselineIntercept + fit.baselineSlope * x + g;
    }
    m_fitGraph = ui->plot1->addGraph();
    m_fitGraph->setPen(QPen(QColor(255, 140, 0), 1.6, Qt::DashLine));
    m_fitGraph->setData(fx, fy);
    m_fitGraph->removeFromLegend();

    // Show the 1-sigma uncertainties the backend computes. Without them a fitted
    // FWHM reads as exact, which it never is; a negative value means the backend
    // could not determine one, and then no "±" is printed rather than a fake 0.
    const auto pm = [](double value, double err, int prec) {
        return err >= 0.0 ? u"%1 ± %2"_s.arg(value, 0, 'g', prec).arg(err, 0, 'g', 2)
                          : QString::number(value, 'g', prec);
    };
    QString summary =
            u"Gaussian fit · peak %1 · centre %2 · FWHM %3 · ∫ %4 · rms %5"_s
                    .arg(pm(fit.peak, fit.peakErr, 4))
                    .arg(pm(fit.center, fit.centerErr, 6))
                    .arg(pm(fit.fwhm, fit.fwhmErr, 4))
                    .arg(pm(fit.integratedFlux, fit.integratedFluxErr, 4))
                    .arg(fit.rms, 0, 'g', 3);
    QString caveat = fit.spectralCorrelationNote;
    // Gate on the DISPLAYED inflation, not on F: √1.01 rounds to 1.0, so a factor
    // just above the old threshold printed "errors ×1.0", which says nothing.
    const double inflation = fit.spectralCorrelationFactor > 0.0
            ? std::sqrt(fit.spectralCorrelationFactor)
            : 0.0;
    if (inflation >= 1.05) {
        summary += u" · errors ×%1 for correlated channels"_s.arg(inflation, 0, 'f', 1);
    } else if (fit.spectralCorrelationFactor <= 0.0 && fit.fwhmErr >= 0.0) {
        // Errors but no factor: an older backend. Say the uncertainties are
        // uncorrected rather than let them read as fully accounted for.
        summary += u" · uncorrected"_s;
        caveat = u"This backend does not report a spectral-correlation factor, so "
                 u"the uncertainties are not corrected for correlated channels and "
                 u"may be optimistic on spectrally smoothed data."_s;
    }
    if (window.active) {
        summary += u" · fitted %1 to %2"_s.arg(window.xMin, 0, 'g', 6).arg(window.xMax, 0, 'g', 6);
    }
    // A warning leads the line, where it is read before the numbers it
    // qualifies; the full text is also the tooltip.
    if (!warning.isEmpty()) {
        summary = u"⚠ CHECK THE FIT: %1 · %2"_s.arg(warning.section(u'\n', 0, 0), summary);
        caveat = caveat.isEmpty() ? warning : warning + u"\n\n"_s + caveat;
    }
    if (m_specStatsLabel) {
        m_specStatsLabel->setText(summary);
        // The caveat is long and only sometimes present — a tooltip keeps it out
        // of the status line without hiding it.
        m_specStatsLabel->setToolTip(caveat);
    }

    m_fitLabel = new QCPItemText(ui->plot1);
    m_fitLabel->setPositionAlignment(Qt::AlignTop | Qt::AlignRight);
    m_fitLabel->position->setType(QCPItemPosition::ptAxisRectRatio);
    m_fitLabel->position->setCoords(0.98, 0.04);
    m_fitLabel->setColor(QColor(255, 140, 0));
    m_fitLabel->setTextAlignment(Qt::AlignRight);
    m_fitLabel->setText(u"FWHM %1\ncentre %2"_s
                                .arg(pm(fit.fwhm, fit.fwhmErr, 4))
                                .arg(pm(fit.center, fit.centerErr, 6)));
    if (!warning.isEmpty()) {
        m_fitLabel->setColor(QColor(230, 70, 60));
        m_fitLabel->setText(u"⚠ check the fit (peak %1)\n"_s.arg(fit.peak, 0, 'g', 3)
                            + m_fitLabel->text());
    }

    ui->plot1->replot();
    emit spectrumChanged();   // push the fit summary into the Inspector's stats readout
}

// ── Many-component line fit (issue #492) ─────────────────────────────────────
// The same route as the quick fit above, asked for components. The parameters
// live in the Inspector (LineFitSettings); this widget runs the call, draws the
// components, their sum and the residual on the profile, and lets the user drag
// a range out for a component.

void ProfileWidget::requestMultiLineFit(const visivo::linefit::MultiFitSpec &spec)
{
    if (m_fitInProgress)
        return;
    const QString problem = visivo::linefit::specProblem(spec);
    if (!problem.isEmpty()) {
        QMessageBox::information(this, u"Line Fit"_s, problem);
        emit multiFitFinished(false, problem);
        return;
    }
    QVector<double> key, values;
    visivo::linefit::FitWindow window;
    // One channel more than the free parameters, so the residual has a degree
    // of freedom and the errors exist.
    const int minChannels = visivo::linefit::freeParameters(spec) + 1;
    if (!this->prepareFitInput(minChannels, u"%1 line(s) with a %2 baseline"_s
                                                    .arg(spec.components.size())
                                                    .arg(spec.baseline),
                               &key, &values, &window)) {
        emit multiFitFinished(false, QString());
        return;
    }
    const QString url = m_backendUrl, token = m_backendToken;
    const int gen = m_spectrumGeneration;
    m_fitInProgress = true;
    if (m_btnFit) m_btnFit->setEnabled(false);
    emit spectrumChanged();
    QPointer<ProfileWidget> self(this);
    auto *watcher = new QFutureWatcher<QJsonObject>(this);
    QObject::connect(watcher, &QFutureWatcher<QJsonObject>::finished, this,
                     [self, watcher, gen, window, spec]() {
        const visivo::linefit::MultiFitResult result =
                visivo::linefit::parseMultiResponse(watcher->result());
        watcher->deleteLater();
        if (!self) return;
        self->m_fitInProgress = false;
        if (self->m_btnFit) self->m_btnFit->setEnabled(!self->m_backendUrl.isEmpty());
        emit self->spectrumChanged();
        if (self->m_spectrumGeneration != gen) {   // the spectrum moved on: stale fit
            emit self->multiFitFinished(false, QString());
            return;
        }
        if (!result.valid) {
            QMessageBox::warning(self, u"Line Fit"_s, u"Fit failed:\n%1"_s.arg(result.error));
            emit self->multiFitFinished(false, result.error);
            return;
        }
        self->overlayMultiFit(result, window, spec);
        emit self->multiFitFinished(true, QString());
    });
    const QJsonObject body = visivo::linefit::multiRequestBody(values, key, spec, window);
    watcher->setFuture(QtConcurrent::run([url, token, body]() -> QJsonObject {
        BackendClient c(url, token);
        return c.fitSpectralComponents(body);
    }));
}

void ProfileWidget::overlayMultiFit(const visivo::linefit::MultiFitResult &fit,
                                    const visivo::linefit::FitWindow &window,
                                    const visivo::linefit::MultiFitSpec &spec)
{
    if (!ui->plot1 || m_lastSpectrumKey.isEmpty())
        return;
    this->clearFitOverlay();
    m_multiFit = fit;
    m_multiFitWindow = window;
    m_multiFitSpec = spec;

    // Each component sits on the baseline, so it reads against the data.
    for (int i = 0; i < fit.components.size(); ++i) {
        QVector<double> y = fit.components.at(i).curve;
        for (int k = 0; k < y.size() && k < fit.curveBaseline.size(); ++k)
            y[k] += fit.curveBaseline.at(k);
        QCPGraph *g = ui->plot1->addGraph();
        g->setPen(QPen(pinColour(i + 1), 1.3, Qt::DotLine));
        g->setData(fit.curveX, y);
        g->removeFromLegend();
        m_multiGraphs.append(g);
    }
    QCPGraph *sum = ui->plot1->addGraph();
    sum->setPen(QPen(QColor(255, 140, 0), 1.8, Qt::DashLine));
    sum->setData(fit.curveX, fit.curveTotal);
    sum->removeFromLegend();
    m_multiGraphs.append(sum);

    // The residual in a strip of its own under the profile, on the same x axis:
    // on the profile's y axis it would be a line of noise near zero.
    auto *rect = new QCPAxisRect(ui->plot1);
    // Below whatever rows the layout has (a title may sit above the axis rect).
    const int stripRow = ui->plot1->plotLayout()->rowCount();
    ui->plot1->plotLayout()->addElement(stripRow, 0, rect);
    ui->plot1->plotLayout()->setRowStretchFactor(stripRow, 0.3);
    auto *group = new QCPMarginGroup(ui->plot1);
    ui->plot1->axisRect()->setMarginGroup(QCP::msLeft | QCP::msRight, group);
    rect->setMarginGroup(QCP::msLeft | QCP::msRight, group);
    QCPAxis *rx = rect->axis(QCPAxis::atBottom);
    QCPAxis *ry = rect->axis(QCPAxis::atLeft);
    for (QCPAxis *a : { rx, ry }) {
        QCPAxis *model = (a == rx) ? ui->plot1->xAxis : ui->plot1->yAxis;
        a->setBasePen(model->basePen());
        a->setTickPen(model->tickPen());
        a->setSubTickPen(model->subTickPen());
        a->setTickLabelColor(model->tickLabelColor());
        a->setLabelColor(model->labelColor());
        a->grid()->setPen(model->grid()->pen());
    }
    ry->setLabel(u"Residual"_s);
    rx->setRange(ui->plot1->xAxis->range());
    // The two x axes are one: zooming or dragging either moves both.
    using RangeSignal = void (QCPAxis::*)(const QCPRange &);
    QObject::connect(ui->plot1->xAxis, static_cast<RangeSignal>(&QCPAxis::rangeChanged), rx,
                     [rx](const QCPRange &r) { rx->setRange(r); });
    QPointer<QCustomPlot> plot(ui->plot1);
    QObject::connect(rx, static_cast<RangeSignal>(&QCPAxis::rangeChanged), rx,
                     [plot](const QCPRange &r) {
                         if (plot && plot->xAxis->range() != r) {
                             plot->xAxis->setRange(r);
                             plot->replot();
                         }
                     });
    rect->setRangeDrag(Qt::Horizontal);
    rect->setRangeZoom(Qt::Horizontal);
    rect->setRangeDragAxes(rx, ry);
    rect->setRangeZoomAxes(rx, ry);
    QCPGraph *res = ui->plot1->addGraph(rx, ry);
    res->setPen(QPen(QColor(150, 150, 150), 1.0));
    res->setData(fit.residualX, fit.residual);
    res->removeFromLegend();
    ry->grid()->setZeroLinePen(QPen(QColor(255, 140, 0, 150), 1.0, Qt::DashLine));
    res->rescaleValueAxis();
    m_residualRect = rect;
    m_residualGraph = res;
    m_residualGroup = group;

    // The summary line, like the quick fit's: where the numbers are, and what to doubt.
    QString summary = visivo::linefit::fitSummary(fit);
    if (window.active)
        summary += u" · fitted %1 to %2"_s.arg(window.xMin, 0, 'g', 6).arg(window.xMax, 0, 'g', 6);
    if (!fit.warning.trimmed().isEmpty())
        summary = u"⚠ CHECK THE FIT: %1 · %2"_s.arg(fit.warning.section(u'\n', 0, 0), summary);
    if (m_specStatsLabel) {
        m_specStatsLabel->setText(summary);
        m_specStatsLabel->setToolTip(fit.warning);
    }
    ui->plot1->replot();
    emit spectrumChanged();
}

// ── Dragging a range for a component ─────────────────────────────────────────

void ProfileWidget::beginRangePick(int component)
{
    this->cancelRangePick();
    if (!ui->plot1 || m_lastSpectrumKey.isEmpty())
        return;
    m_pickComponent = component;
    m_savedInteractions = ui->plot1->interactions().toInt();
    // The drag is the pick: panning would move the plot under the span.
    ui->plot1->setInteractions(QCP::Interactions());
    ui->plot1->setCursor(Qt::CrossCursor);
    QPointer<ProfileWidget> self(this);
    m_pickConnections << QObject::connect(ui->plot1, &QCustomPlot::mousePress, this,
                                          [self](QMouseEvent *e) {
        if (!self || self->m_pickComponent < 0 || e->button() != Qt::LeftButton)
            return;
        self->m_pickStart = self->ui->plot1->xAxis->pixelToCoord(e->pos().x());
        self->m_pickActive = true;
        if (!self->m_pickRect) {
            self->m_pickRect = new QCPItemRect(self->ui->plot1);
            self->m_pickRect->topLeft->setTypeY(QCPItemPosition::ptAxisRectRatio);
            self->m_pickRect->bottomRight->setTypeY(QCPItemPosition::ptAxisRectRatio);
            self->m_pickRect->topLeft->setCoords(self->m_pickStart, 0.0);
            self->m_pickRect->bottomRight->setCoords(self->m_pickStart, 1.0);
            QColor c = pinColour(self->m_pickComponent + 1);
            self->m_pickRect->setPen(QPen(c, 1.0));
            c.setAlpha(50);
            self->m_pickRect->setBrush(c);
        }
    });
    m_pickConnections << QObject::connect(ui->plot1, &QCustomPlot::mouseMove, this,
                                          [self](QMouseEvent *e) {
        if (!self || !self->m_pickActive || !self->m_pickRect)
            return;
        self->m_pickRect->bottomRight->setCoords(
                self->ui->plot1->xAxis->pixelToCoord(e->pos().x()), 1.0);
        self->ui->plot1->replot(QCustomPlot::rpQueuedReplot);
    });
    m_pickConnections << QObject::connect(ui->plot1, &QCustomPlot::mouseRelease, this,
                                          [self](QMouseEvent *e) {
        if (!self || !self->m_pickActive)
            return;
        const double end = self->ui->plot1->xAxis->pixelToCoord(e->pos().x());
        const int component = self->m_pickComponent;
        const double lo = std::min(self->m_pickStart, end);
        const double hi = std::max(self->m_pickStart, end);
        self->cancelRangePick();
        // A click without a drag is not a range.
        if (hi > lo)
            emit self->rangePicked(component, lo, hi);
    });
}

void ProfileWidget::cancelRangePick()
{
    for (const QMetaObject::Connection &c : std::as_const(m_pickConnections))
        QObject::disconnect(c);
    m_pickConnections.clear();
    const bool was = m_pickComponent >= 0;
    m_pickComponent = -1;
    m_pickActive = false;
    if (ui->plot1) {
        if (m_pickRect) {
            ui->plot1->removeItem(m_pickRect);
            m_pickRect = nullptr;
        }
        if (was) {
            ui->plot1->setInteractions(QCP::Interactions::fromInt(m_savedInteractions));
            ui->plot1->unsetCursor();
            ui->plot1->replot();
        }
    }
    if (was)
        emit rangePickEnded();
}

// ─────────────────────────────────────────────────────────────────────────────

void ProfileWidget::plotProfile(double x, double y, bool live)
{
    Q_UNUSED(live);
    const long pixX = std::lround(x);
    const long pixY = std::lround(y);

    // X Profile
    QVector<double> keyX(this->Dimensions[0]), valuesX(this->Dimensions[0]);
    for (vtkIdType i = 0; i < this->Dimensions[0]; ++i) {
        const vtkIdType idx = i * this->Increments[0] + pixY * this->Increments[1];
        keyX[i] = i;
        valuesX[i] = this->ScalarPointer[idx];
    }
    ui->plot1->graph()->setData(keyX, valuesX);
    ui->plot1->rescaleAxes();
    ui->plot1->xAxis->setRange(-1., this->Dimensions[0] + 1.);
    this->refLineX->start->setCoords(pixX, ui->plot1->yAxis->range().lower);
    this->refLineX->end->setCoords(pixX, ui->plot1->yAxis->range().upper);
    ui->plot1->replot();

    // Y Profile
    QVector<double> keyY(this->Dimensions[1]), valuesY(this->Dimensions[1]);
    for (vtkIdType j = 0; j < this->Dimensions[1]; ++j) {
        const vtkIdType idx = pixX * this->Increments[0] + j * this->Increments[1];
        keyY[j] = j;
        valuesY[j] = this->ScalarPointer[idx];
    }
    ui->plot2->graph()->setData(keyY, valuesY);
    ui->plot2->rescaleAxes();
    ui->plot2->xAxis->setRange(-1., this->Dimensions[1] + 1.);
    this->refLineY->start->setCoords(pixY, ui->plot2->yAxis->range().lower);
    this->refLineY->end->setCoords(pixY, ui->plot2->yAxis->range().upper);
    ui->plot2->replot();

    showAndRaiseFirstTime();
}

void ProfileWidget::plotSpectrum(double x, double y, bool live)
{
    Q_UNUSED(live);
    if (m_dialogInProgress) return;   // suppress live updates while saving
    this->clearFitOverlay();          // a new spectrum invalidates any prior fit
    ++this->m_spectrumGeneration;
    const long pixX = std::lround(x);
    const long pixY = std::lround(y);

    if (!this->astro) {
        return;
    }

    const double initSpectral = this->astro->getInitialSpectralValue();
    const double *axesInc = this->astro->getIncrements();

    QVector<double> key(this->Dimensions[2]), values(this->Dimensions[2]);
    for (vtkIdType k = 0; k < this->Dimensions[2]; ++k) {
        const vtkIdType idx = 1ll * pixX * this->Increments[0] + pixY * this->Increments[1]
                + k * this->Increments[2];
        key[k] = initSpectral + k * axesInc[2];
        values[k] = this->ScalarPointer[idx];
    }
    if (ui->plot1->graphCount() == 0) ui->plot1->addGraph();
    ui->plot1->graph(0)->setData(key, values);   // graph(0) is always the live series
    if (!m_pinnedGraphs.isEmpty()) {
        ui->plot1->graph(0)->setName(u"Current"_s);
        this->setLegendShown(true);
        applyPinnedLegendTheme();
    }
    ui->plot1->rescaleAxes();
    // The pixel coords drive the header meta row — refresh through the
    // public path so the title bar and stats stay in sync.
    m_pixelX = static_cast<int>(pixX);
    m_pixelY = static_cast<int>(pixY);
    m_lastSpectrumKey    = key;     // cached for CSV export
    m_lastSpectrumValues = values;
    refreshPinButtons();
    refreshSpectrumHeader();
    // If a smoothing kernel is active, apply it to the display; otherwise
    // show raw data. Stats are computed on the (possibly smoothed) data.
    if (m_smoothCombo && m_smoothCombo->currentData().toInt() != 0) {
        applySmoothAndReplot();
    } else {
        refreshSpectrumStats(key, values);
        ui->plot1->replot();
    }

    showAndRaiseFirstTime();
}

void ProfileWidget::updateSpectrumPlot(const QVector<double> &key, const QVector<double> &values,
                                       const QString &title, bool live)
{
    if (m_dialogInProgress) return;   // suppress live updates while saving
    this->clearFitOverlay();          // a new spectrum invalidates any prior fit
    ++this->m_spectrumGeneration;
    m_lastSpectrumTitle = title;
    if (ui->plot1->graphCount() == 0) {
        ui->plot1->addGraph();
    }
    // Keep graph(0) (live) and the pinned comparison curves; drop only any
    // other leftover graph (e.g. a secondary series from a prior two-series
    // update). Pinned curves must survive so several regions can be compared.
    for (int i = ui->plot1->graphCount() - 1; i >= 1; --i) {
        QCPGraph *g = ui->plot1->graph(i);
        if (!m_pinnedGraphs.contains(g) && !m_overlayGraphs.contains(g)) {
            ui->plot1->removeGraph(g);
        }
    }

    Q_UNUSED(live);

    const bool havePins = !m_pinnedGraphs.isEmpty();
    const bool haveOverlay = !m_overlayGraphs.isEmpty();
    QCPGraph *live0 = ui->plot1->graph(0);
    live0->setPen(QPen(haveOverlay && m_overlayPrimaryColour.isValid() ? m_overlayPrimaryColour
                                                                        : QColor(0, 170, 255),
                       1.5));
    live0->setData(key, values);
    live0->setName(haveOverlay ? m_overlayPrimaryName
                               : havePins ? u"Current"_s : QString());
    this->setLegendShown(havePins || haveOverlay);
    if (havePins || haveOverlay) applyPinnedLegendTheme();
    this->rescaleToData();
    if (auto *titleElement = qobject_cast<QCPTextElement *>(ui->plot1->plotLayout()->element(0, 0))) {
        titleElement->setText(title);
    }
    m_lastSpectrumKey    = key;     // cached for CSV export
    m_lastSpectrumValues = values;
    refreshPinButtons();
    refreshSpectrumHeader();
    if (m_smoothCombo && m_smoothCombo->currentData().toInt() != 0) {
        applySmoothAndReplot();
    } else {
        refreshSpectrumStats(key, values);
        ui->plot1->replot();
    }
    showAndRaiseFirstTime();
}

void ProfileWidget::updateSpectrumPlotSeries(const QVector<double> &key,
                                             const QVector<double> &primaryValues,
                                             const QString &primaryLabel,
                                             const QVector<double> &secondaryValues,
                                             const QString &secondaryLabel,
                                             const QString &title, bool live)
{
    if (m_dialogInProgress) return;   // suppress live updates while saving
    this->clearFitOverlay();          // a new spectrum invalidates any prior fit
    // Pinned comparison curves are single-series; a two-series update owns
    // graph(0)+graph(1), so drop any pins first to avoid clobbering them.
    this->clearPinnedSpectra();
    ++this->m_spectrumGeneration;
    // Cache the primary series so a Gaussian fit uses it (not stale data).
    m_lastSpectrumKey = key;
    m_lastSpectrumValues = primaryValues;
    while (ui->plot1->graphCount() < 2) {
        ui->plot1->addGraph();
    }
    while (ui->plot1->graphCount() > 2) {
        ui->plot1->removeGraph(ui->plot1->graphCount() - 1);
    }

    Q_UNUSED(live);

    ui->plot1->graph(0)->setData(key, primaryValues);
    ui->plot1->graph(0)->setName(primaryLabel);
    ui->plot1->graph(0)->setPen(QPen(QColor(0, 170, 255), 2.0));
    ui->plot1->graph(1)->setData(key, secondaryValues);
    ui->plot1->graph(1)->setName(secondaryLabel);
    ui->plot1->graph(1)->setPen(QPen(QColor(255, 170, 0), 2.0));
    this->setLegendShown(true);
    if (m_darkTheme) {
        ui->plot1->legend->setBrush(QColor(tHeaderBg()));
        ui->plot1->legend->setBorderPen(QPen(QColor(tBorder())));
        ui->plot1->legend->setTextColor(QColor(tValue()));
    } else {
        ui->plot1->legend->setBrush(Qt::white);
        ui->plot1->legend->setBorderPen(QPen(Qt::black));
        ui->plot1->legend->setTextColor(Qt::black);
    }
    ui->plot1->rescaleAxes();
    if (auto *titleElement = qobject_cast<QCPTextElement *>(ui->plot1->plotLayout()->element(0, 0))) {
        titleElement->setText(title);
    }
    refreshSpectrumHeader();
    refreshSpectrumStats(key, primaryValues);
    ui->plot1->replot();
    showAndRaiseFirstTime();
}

// ── Multi-region comparison: pinned spectra ─────────────────────────────────

QColor ProfileWidget::pinColour(int index)
{
    static const QColor palette[] = {
        QColor(255, 158,  32),   // orange
        QColor( 53, 196, 106),   // green
        QColor(226,  86, 200),   // magenta
        QColor(229, 208,  32),   // yellow
        QColor( 64, 208, 208),   // cyan
        QColor(229,  80,  60),   // red
        QColor(150, 130, 255),   // violet
        QColor(120, 200, 120),   // lime
    };
    const int n = static_cast<int>(sizeof(palette) / sizeof(palette[0]));
    return palette[((index % n) + n) % n];
}

void ProfileWidget::applyPinnedLegendTheme()
{
    if (m_darkTheme) {
        ui->plot1->legend->setBrush(QColor(tHeaderBg()));
        ui->plot1->legend->setBorderPen(QPen(QColor(tBorder())));
        ui->plot1->legend->setTextColor(QColor(tValue()));
    } else {
        ui->plot1->legend->setBrush(Qt::white);
        ui->plot1->legend->setBorderPen(QPen(Qt::black));
        ui->plot1->legend->setTextColor(Qt::black);
    }
}

void ProfileWidget::pinCurrentSpectrum(const QString &label)
{
    if (m_dialogInProgress) return;
    if (m_lastSpectrumKey.isEmpty() || m_lastSpectrumValues.isEmpty()) return;   // nothing to pin

    const int idx = static_cast<int>(m_pinnedGraphs.size());
    QString name = label.isEmpty() ? m_lastSpectrumTitle : label;
    if (name.isEmpty()) name = u"Spectrum"_s;
    name = u"%1. %2"_s.arg(idx + 1).arg(name);

    auto *g = ui->plot1->addGraph();
    g->setData(m_lastSpectrumKey, displayedSpectrumValues());   // match what's on screen
    QPen pen(pinColour(idx));
    pen.setWidthF(1.5);
    g->setPen(pen);
    g->setName(name);
    m_pinnedGraphs.push_back(g);

    // With at least one pin the legend becomes meaningful; label the live curve.
    if (ui->plot1->graphCount() > 0) ui->plot1->graph(0)->setName(u"Current"_s);
    this->setLegendShown(true);
    applyPinnedLegendTheme();
    ui->plot1->replot();
    refreshPinButtons();
}

void ProfileWidget::setOverlaySpectra(const QVector<OverlayCurve> &curves,
                                      const QString &primaryName, const QColor &primaryColour)
{
    if (m_dialogInProgress || ui->plot1->graphCount() == 0) return;
    for (QCPGraph *g : m_overlayGraphs)
        ui->plot1->removeGraph(g);
    m_overlayGraphs.clear();
    m_overlayTags.clear();
    m_overlayPrimaryName = primaryName;
    m_overlayPrimaryColour = primaryColour;
    for (const OverlayCurve &c : curves) {
        m_overlayTags << c.tag;
        auto *g = ui->plot1->addGraph();
        g->setData(c.key, c.values);
        QPen pen(c.colour.isValid() ? c.colour : QColor(160, 160, 160));
        pen.setWidthF(1.2);
        g->setPen(pen);
        g->setName(c.name);
        m_overlayGraphs.push_back(g);
    }
    QCPGraph *live0 = ui->plot1->graph(0);
    const bool haveOverlay = !m_overlayGraphs.isEmpty();
    live0->setPen(QPen(haveOverlay && primaryColour.isValid() ? primaryColour
                                                               : QColor(0, 170, 255),
                       1.5));
    live0->setName(haveOverlay ? primaryName
                               : m_pinnedGraphs.isEmpty() ? QString() : u"Current"_s);
    this->setLegendShown(haveOverlay || !m_pinnedGraphs.isEmpty());
    if (ui->plot1->legend->visible()) applyPinnedLegendTheme();
    this->rescaleToData();
    ui->plot1->replot();
}

void ProfileWidget::clearPinnedSpectra()
{
    if (m_pinnedGraphs.isEmpty()) { refreshPinButtons(); return; }
    for (QCPGraph *g : m_pinnedGraphs) {
        ui->plot1->removeGraph(g);
    }
    m_pinnedGraphs.clear();
    // The host's overlay curves are not pins: their legend stays.
    const bool haveOverlay = !m_overlayGraphs.isEmpty();
    this->setLegendShown(haveOverlay);
    if (ui->plot1->graphCount() > 0)
        ui->plot1->graph(0)->setName(haveOverlay ? m_overlayPrimaryName : QString());
    ui->plot1->replot();
    refreshPinButtons();
}

void ProfileWidget::refreshPinButtons()
{
    if (m_btnPin) m_btnPin->setEnabled(!m_lastSpectrumKey.isEmpty());
    if (m_btnClearPins) {
        const bool any = !m_pinnedGraphs.isEmpty();
        m_btnClearPins->setEnabled(any);
        m_btnClearPins->setText(any ? u"Clear Overlays (%1)"_s.arg(m_pinnedGraphs.size())
                                    : u"Clear Overlays"_s);
    }
    emit spectrumChanged();   // Inspector's Spectrum panel mirrors pin count / enabled state
}

// X-axis (coordinate) range from the actual key values, with a small margin.
static QCPRange coordinateRange(const QVector<double> &key)
{
    if (key.isEmpty()) {
        return QCPRange(-1.0, 1.0);
    }
    const double lo = std::min(key.first(), key.last());
    const double hi = std::max(key.first(), key.last());
    const double pad = std::max(1.0, (hi - lo) * 0.01);
    return QCPRange(lo - pad, hi + pad);
}

// Robust value-axis range: clip to the [loPct, hiPct] percentiles of the finite
// values so a few bright point sources don't squash the whole profile against
// zero (same idea as the image LUT's percentile clip). NaN/blank samples ignored.
static QCPRange robustValueRange(const QVector<double> &values, double loPct = 1.0,
                                 double hiPct = 99.5)
{
    QVector<double> finite;
    finite.reserve(values.size());
    for (const double v : values) {
        if (std::isfinite(v)) {
            finite.append(v);
        }
    }
    if (finite.isEmpty()) {
        return QCPRange(-1.0, 1.0);
    }
    std::sort(finite.begin(), finite.end());
    const auto pct = [&](double p) {
        const double frac = std::clamp(p / 100.0, 0.0, 1.0);
        const int idx = static_cast<int>(std::lround(frac * (finite.size() - 1)));
        return finite[std::clamp(idx, 0, static_cast<int>(finite.size()) - 1)];
    };
    double lo = pct(loPct);
    double hi = pct(hiPct);
    if (!(hi > lo)) {  // flat profile → give it a tiny visible span
        const double eps = std::max(1e-9, std::abs(hi) * 1e-3);
        lo -= eps;
        hi += eps;
    }
    const double pad = (hi - lo) * 0.08;  // headroom so peaks aren't flush to the edge
    return QCPRange(lo - pad, hi + pad);
}

void ProfileWidget::updateImageProfiles(const QVector<double> &keyX, const QVector<double> &valuesX,
                                        const QVector<double> &keyY, const QVector<double> &valuesY,
                                        double probeX, double probeY, bool live)
{
    Q_UNUSED(live);
    if (m_dialogInProgress) return;   // suppress live updates while saving
    if (ui->plot1->graphCount() == 0 || ui->plot2->graphCount() == 0) {
        this->setupImagePlots(u"X"_s, u"Value"_s);
    }

    ui->plot1->graph()->setData(keyX, valuesX);
    ui->plot1->xAxis->setRange(coordinateRange(keyX));
    ui->plot1->yAxis->setRange(robustValueRange(valuesX));
    if (this->refLineX) {
        this->refLineX->start->setCoords(probeX, ui->plot1->yAxis->range().lower);
        this->refLineX->end->setCoords(probeX, ui->plot1->yAxis->range().upper);
    }
    if (auto *titleX = qobject_cast<QCPTextElement *>(ui->plot1->plotLayout()->element(0, 0))) {
        titleX->setText(m_imageAxes.xTitle.isEmpty() ? u"X Profile"_s : m_imageAxes.xTitle);
    }
    if (!m_imageAxes.xLabel.isEmpty())
        ui->plot1->xAxis->setLabel(m_imageAxes.xLabel);
    ui->plot1->xAxis->setRangeReversed(m_imageAxes.xReversed);
    ui->plot1->replot();

    ui->plot2->graph()->setData(keyY, valuesY);
    ui->plot2->xAxis->setRange(coordinateRange(keyY));
    ui->plot2->yAxis->setRange(robustValueRange(valuesY));
    if (this->refLineY) {
        this->refLineY->start->setCoords(probeY, ui->plot2->yAxis->range().lower);
        this->refLineY->end->setCoords(probeY, ui->plot2->yAxis->range().upper);
    }
    if (auto *titleY = qobject_cast<QCPTextElement *>(ui->plot2->plotLayout()->element(0, 0))) {
        titleY->setText(m_imageAxes.yTitle.isEmpty() ? u"Y Profile"_s : m_imageAxes.yTitle);
    }
    if (!m_imageAxes.yLabel.isEmpty())
        ui->plot2->xAxis->setLabel(m_imageAxes.yLabel);
    ui->plot2->xAxis->setRangeReversed(m_imageAxes.yReversed);
    ui->plot2->replot();

    showAndRaiseFirstTime();
}

void ProfileWidget::setImageAxes(const ImageAxes &axes)
{
    m_imageAxes = axes;
}

bool ProfileWidget::hostedInRow() const
{
    return property(ResultPlotRow::kHostedProperty).toBool();
}

bool ProfileWidget::event(QEvent *e)
{
    if (e->type() == QEvent::DynamicPropertyChange) {
        auto *change = static_cast<QDynamicPropertyChangeEvent *>(e);
        if (change->propertyName() == ResultPlotRow::kHostedProperty && hostedInRow())
            this->applyHostedLayout();
    }
    return QWidget::event(e);
}

void ProfileWidget::applyHostedLayout()
{
    if (m_hostedLayoutApplied)
        return;
    m_hostedLayoutApplied = true;
    // A row is short and wide: the two profiles of an image go side by side, and the save
    // buttons take a slim strip instead of a band of their own.
    if (auto *v = qobject_cast<QVBoxLayout *>(this->layout()); v && ui->plot1 && ui->plot2) {
        auto *host = new QWidget(this);
        auto *h = new QBoxLayout(QBoxLayout::LeftToRight, host);
        m_plotsLayout = h;
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(4);
        v->removeWidget(ui->plot1);
        v->removeWidget(ui->plot2);
        h->addWidget(ui->plot1, 1);
        h->addWidget(ui->plot2, 1);
        v->insertWidget(1, host, 1);
    }
    if (m_specFooter && m_specFooter->layout())
        m_specFooter->layout()->setContentsMargins(8, 2, 8, 2);
}

bool ProfileWidget::hasSeveralPlots() const
{
    return m_plotsLayout && ui->plot2 && !ui->plot2->isHidden();
}

void ProfileWidget::setPlotsStacked(bool stacked)
{
    if (!m_plotsLayout)
        return;
    const auto direction = stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    if (m_plotsLayout->direction() == direction)
        return;
    m_plotsLayout->setDirection(direction);
    // The row reads the least height this tab needs from its size hint.
    if (this->layout())
        this->layout()->invalidate();
    this->updateGeometry();
}

void ProfileWidget::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    if (hostedInRow())
        this->applyCompactForHeight();
    else
        this->updateChromeForHeight();
}

QSize ProfileWidget::minimumSizeHint() const
{
    QSize s = QWidget::minimumSizeHint();
    if (!hostedInRow() || !ui->plot1)
        return s;
    // What is not plot (the header with its Smooth / Fit controls, the stats line, the save
    // buttons, the margins) at its own size, plus a plot that can be read for each row of
    // plots. The row under the image takes this as the least height it may have.
    constexpr int kReadablePlotHeight = 120;
    const auto *v = qobject_cast<const QVBoxLayout *>(this->layout());
    if (!v)
        return s;
    int chrome = v->contentsMargins().top() + v->contentsMargins().bottom();
    int items = 0;
    for (int i = 0; i < v->count(); ++i) {
        const QWidget *w = v->itemAt(i)->widget();
        if (!w || w->isHidden())
            continue;
        ++items;
        // The plots themselves (or the strip that holds the two side by side) are counted below.
        if (w == ui->plot1 || w == ui->plot2 || w->isAncestorOf(ui->plot1))
            continue;
        chrome += w->sizeHint().height();
    }
    chrome += v->spacing() > 0 ? v->spacing() * std::max(0, items - 1) : 0;
    int plotRows = 1;
    // Two plots one above the other need a readable height each; side by side they share one.
    if (ui->plot2 && !ui->plot2->isHidden() && m_plotsLayout
        && m_plotsLayout->direction() == QBoxLayout::TopToBottom)
        plotRows = 2;
    s.setHeight(std::max(s.height(), chrome + plotRows * kReadablePlotHeight));
    return s;
}

void ProfileWidget::applyCompactForHeight()
{
    if (!ui->plot1)
        return;
    // A short row leaves the plot too little height for a title, tick labels and an axis title
    // at their usual size, and they print over each other. The look the cube's stacked plots
    // use (smaller fonts, no title margin, no dead room around the plot) is the compact one.
    // Two thresholds so the change of margins cannot flip it back and forth.
    constexpr int kEnterBelow = 170;
    constexpr int kLeaveAbove = 210;
    const int h = ui->plot1->height();
    const bool compact = m_stacked ? h < kLeaveAbove : h < kEnterBelow;
    if (compact != m_stacked)
        this->setStackedStyle(compact, /*showXAxis=*/true);
}

void ProfileWidget::applyPlotTheme(bool dark)
{
    m_darkTheme = dark;
    // Plot canvas pulls colours from VisivoTheme tokens so it matches the
    // surrounding window chrome and the rest of the app's dialogs.
    auto applyToPlot = [dark](QCustomPlot *plot) {
        if (!plot) return;
        if (dark) {
            plot->setBackground(QColor(tBg()));
            plot->axisRect()->setBackground(
                    QColor(QString::fromLatin1(VisivoTheme::kBackground())));
            if (auto *te = qobject_cast<QCPTextElement *>(plot->plotLayout()->element(0, 0)))
                te->setTextColor(QColor(tTitle()));
            const QColor axisLine(tBorder());
            const QColor subTick(QString::fromLatin1(VisivoTheme::kOutlineVariant()));
            for (auto *axis : { plot->xAxis, plot->xAxis2, plot->yAxis, plot->yAxis2 }) {
                axis->setBasePen(QPen(axisLine));
                axis->setTickPen(QPen(axisLine));
                axis->setSubTickPen(QPen(subTick));
                axis->setTickLabelColor(QColor(tValue()));
                axis->setLabelColor(QColor(tPrimary()));
            }
            if (plot->legend->visible()) {
                plot->legend->setBrush(QColor(tHeaderBg()));
                plot->legend->setBorderPen(QPen(QColor(tBorder())));
                plot->legend->setTextColor(QColor(tValue()));
            }
        } else {
            plot->setBackground(Qt::white);
            plot->axisRect()->setBackground(QColor(u"#f8f8f8"_s));
            if (auto *te = qobject_cast<QCPTextElement *>(plot->plotLayout()->element(0, 0)))
                te->setTextColor(Qt::black);
            for (auto *axis : { plot->xAxis, plot->xAxis2, plot->yAxis, plot->yAxis2 }) {
                axis->setBasePen(QPen(Qt::black));
                axis->setTickPen(QPen(Qt::black));
                axis->setSubTickPen(QPen(QColor(u"#888888"_s)));
                axis->setTickLabelColor(Qt::black);
                axis->setLabelColor(Qt::black);
            }
            if (plot->legend->visible()) {
                plot->legend->setBrush(Qt::white);
                plot->legend->setBorderPen(QPen(Qt::black));
                plot->legend->setTextColor(Qt::black);
            }
        }
        plot->replot();
    };
    applyToPlot(ui->plot1);
    applyToPlot(ui->plot2);
}

// Helper: run a native (macOS Finder, Windows Explorer, etc.) Save dialog
// as a standalone application-modal window.
//
// Why standalone (parent=nullptr) and not parent=spectrumWindow?
// On macOS, parenting a QFileDialog makes it an NSSavePanel sheet attached
// to the parent NSWindow, and macOS dismisses such sheets on *any* parent-
// window mutation (a label stylesheet refresh triggered by a network reply
// is enough). Standalone is the only way to keep the native picker stable
// while DataHub does its background work — which we also pause via the
// activeModalWidget() check in MainWindow::pollBackendDiagnosticsOnce().
//
// Why raise/activate the @p anchor widget BEFORE opening?
// When a parent-less native dialog closes, macOS restores focus to whoever
// was the "key window" at the moment the dialog opened. Without the
// activate, that's whichever window happened to be key when the user
// clicked Save — usually NOT the spectrum/PV window, because clicking the
// Save button doesn't necessarily make its host window key on macOS.
// Forcing the anchor key before opening, plus a processEvents flush so
// macOS observes the change, makes the OS return focus to the right
// window on close.
static QString runAppModalSaveDialog(QWidget *anchor, const QString &title,
                                     const QString &defaultName,
                                     const QString &defaultSuffix,
                                     const QStringList &filters)
{
    // The folder last used for this kind of file, else Documents (#877).
    const QString filterList = filters.join(u";;"_s);
    const QString folderKey = visivo::filesheet::folderKey(filterList);
    const QString dir = visivo::filesheet::startingPath(
            QString(), visivo::filesheet::lastFolder(folderKey), QString(),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    if (anchor) {
        anchor->raise();
        anchor->activateWindow();
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
    }
    QFileDialog dlg(nullptr, title);
    dlg.setAcceptMode(QFileDialog::AcceptSave);
    dlg.setFileMode(QFileDialog::AnyFile);
    dlg.setDefaultSuffix(defaultSuffix);
    dlg.setNameFilters(filters);
    dlg.setDirectory(dir);
    dlg.selectFile(defaultName);
    dlg.setWindowModality(Qt::ApplicationModal);
    if (dlg.exec() != QDialog::Accepted) return {};
    const QString chosen = visivo::chosenWithoutDoubledExtension(
            anchor, title, dlg.selectedFiles().value(0), filterList, defaultSuffix);
    if (chosen.isEmpty()) return {};
    visivo::filesheet::rememberFolder(folderKey, chosen);
    return chosen;
}

void ProfileWidget::runGated(std::function<void()> action)
{
    if (!m_exportGate) {
        action();
        return;
    }
    QPointer<ProfileWidget> alive(this);
    m_exportGate([alive, action = std::move(action)]() {
        if (alive)
            action();
    });
}

void ProfileWidget::savePlot1Png()
{
    this->runGated([this]() { this->savePlot1PngNow(); });
}

void ProfileWidget::savePlot1PngNow()
{
    // QPointer-aware: even though the Qt-rendered dialog blocks input
    // during exec(), nothing prevents some other code from calling
    // deleteLater() on this widget while the nested event loop runs.
    // The guard still applies — defence in depth.
    QPointer<ProfileWidget> alive(this);
    m_dialogInProgress = true;
    auto _guard = qScopeGuard([&alive]() { if (alive) alive->m_dialogInProgress = false; });

    const visivo::ProfileSaveWording wording = visivo::profileSaveWording(m_spatialProfile);
    const QString path = runAppModalSaveDialog(
            this, wording.pngTitle, wording.pngName, u"png"_s,
            { u"PNG image (*.png)"_s, u"All files (*)"_s });
    if (!alive) return;
    if (!path.isEmpty())
        ui->plot1->savePng(path, 0, 0, 2.0, 95, 300);
}

void ProfileWidget::savePlot2Png()
{
    QPointer<ProfileWidget> alive(this);
    m_dialogInProgress = true;
    auto _guard = qScopeGuard([&alive]() { if (alive) alive->m_dialogInProgress = false; });

    const QString path = runAppModalSaveDialog(
            this, u"Save plot as PNG"_s, u"profile2.png"_s, u"png"_s,
            { u"PNG image (*.png)"_s, u"All files (*)"_s });
    if (!alive) return;
    if (!path.isEmpty())
        ui->plot2->savePng(path, 0, 0, 2.0, 95, 300);
}

void ProfileWidget::showAndRaiseFirstTime()
{
    // A tab is shown by its row (a hidden tab must stay hidden under the one on top).
    if (hostedInRow() || m_shownByHost)
        return;
    // On the very first call we make sure the window is visible AND in
    // front (so the user actually notices it appeared). On every subsequent
    // call we only call show(), which is a no-op if we're already visible
    // — and crucially we do NOT call raise() / activateWindow(), because
    // those steal focus from any modal child (file picker, message box)
    // and on macOS that causes such children to dismiss themselves.
    if (!m_initiallyRaised) {
        this->show();
        this->raise();
        this->activateWindow();
        m_initiallyRaised = true;
    } else if (!this->isVisible()) {
        this->show();
    }
}

void ProfileWidget::saveSpectrumCsv()
{
    this->runGated([this]() { this->saveSpectrumBody(/*fits=*/false); });
}

void ProfileWidget::saveSpectrumFits()
{
    this->runGated([this]() { this->saveSpectrumBody(/*fits=*/true); });
}

QString ProfileWidget::chooseCsvPath(const QString &title, const QString &suggestedName,
                                     bool fits)
{
    QPointer<ProfileWidget> alive(this);
    m_dialogInProgress = true;
    auto _guard = qScopeGuard([&alive]() { if (alive) alive->m_dialogInProgress = false; });

    // Build a proper default path: <Documents>/<name>.
    // On macOS passing only a bare filename makes the native file picker
    // open at $HOME and behave oddly (the user reported "fa cose strane").
    // A full default path makes the picker land where the user actually
    // expects to save data files, and remembers the directory afterwards.
    // The folder last used for CSV files comes first (#877).
    const QString folderKey = fits ? u"fits"_s : u"csv"_s;
    const QString defaultDir = visivo::filesheet::startingPath(
            QString(), visivo::filesheet::lastFolder(folderKey), QString(),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));

    // Construct the file dialog explicitly so we can make it *application
    // modal* — the static convenience getSaveFileName() returns a window-
    // modal dialog (a sheet on macOS), which blocks input to ProfileWidget
    // only. The underlying cube viewer keeps firing live probe updates as
    // the mouse passes over the slice, each of which mutates this widget's
    // labels / plot — and that mutation is enough to dismiss the macOS
    // sheet by itself. Application-modal stops cube hover from reaching
    // here while the picker is up.
    // Native standalone (parent=nullptr) Save dialog. Make ourselves the
    // key window first so macOS restores focus to us on close — see
    // runAppModalSaveDialog() for the full rationale.
    this->raise();
    this->activateWindow();
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
    QFileDialog dlg(nullptr, title);
    dlg.setAcceptMode(QFileDialog::AcceptSave);
    dlg.setFileMode(QFileDialog::AnyFile);
    dlg.setDefaultSuffix(fits ? u"fits"_s : u"csv"_s);
    if (fits)
        dlg.setNameFilters({ u"FITS files (*.fits *.fit)"_s, u"All files (*)"_s });
    else
        dlg.setNameFilters({ u"CSV files (*.csv)"_s,
                             u"Text files (*.txt)"_s,
                             u"All files (*)"_s });
    dlg.setDirectory(defaultDir);
    dlg.selectFile(suggestedName);
    dlg.setWindowModality(Qt::ApplicationModal);
    const int rc = dlg.exec();
    if (!alive || rc != QDialog::Accepted)
        return QString();
    QString chosen = visivo::chosenWithoutDoubledExtension(
            this, title, dlg.selectedFiles().value(0), dlg.nameFilters().join(u";;"_s),
            fits ? u"fits"_s : u"csv"_s);
    if (chosen.isEmpty())
        return QString();
    // The native macOS picker doesn't always append the filter extension if
    // the user typed a name without one. Add .csv defensively when there is
    // no extension at all (don't override the user's explicit .txt etc.).
    if (!chosen.isEmpty() && QFileInfo(chosen).suffix().isEmpty())
        chosen += fits ? u".fits"_s : u".csv"_s;
    visivo::filesheet::rememberFolder(folderKey, chosen);
    return chosen;
}

bool ProfileWidget::saveFitTable(const QString &csv, const QString &suggestedName)
{
    QPointer<ProfileWidget> alive(this);
    const QString chosen = this->chooseCsvPath(u"Save line fit table"_s, suggestedName);
    if (!alive || chosen.isEmpty())
        return false;
    QFile out(chosen);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::warning(this, u"Save line fit table"_s,
                             u"Could not open file for writing:\n%1\n\n%2"_s
                                     .arg(chosen, out.errorString()));
        return false;
    }
    out.write(csv.toUtf8());
    return true;
}

void ProfileWidget::saveSpectrumBody(bool fits)
{
    // Snapshot the cached data first thing: the user can keep hovering
    // over the slice while the file picker is open, which mutates the
    // m_lastSpectrum* members through the live-probe path. Without this
    // snapshot the file would race against the latest hover spectrum.
    this->saveCurveAs(fits, m_lastSpectrumKey, m_lastSpectrumValues, m_lastSpectrumXLabel,
                      m_lastSpectrumYLabel, m_pixelX, m_pixelY, m_wcsLabel);
}

void ProfileWidget::saveCurveAs(bool fits, QVector<double> key, QVector<double> values,
                                QString xLbl, QString yLbl, int px, int py, QString wcsLabel)
{
    // QPointer-aware: macOS native sheets run a nested event loop; if
    // anything deletes this widget mid-dialog (cube viewer disposing the
    // spectrum window, app shutdown, …) `this` becomes invalid when exec()
    // returns. The scope guard only clears m_dialogInProgress when we're
    // still alive — and it runs on every return path so the flag is never
    // left stuck "true" on early returns.
    QPointer<ProfileWidget> alive(this);
    m_dialogInProgress = true;
    auto _guard = qScopeGuard([&alive]() { if (alive) alive->m_dialogInProgress = false; });
    const QString fileLabel = m_fileLabel;

    const visivo::ProfileSaveWording wording = visivo::profileSaveWording(m_spatialProfile, px, py);
    const QString csvTitle = fits ? wording.fitsTitle : wording.csvTitle;
    if (key.isEmpty() || values.isEmpty() || key.size() != values.size()) {
        QMessageBox::information(this, csvTitle, wording.noDataText);
        return;
    }

    const QString chosen = this->chooseCsvPath(csvTitle, fits ? wording.fitsName : wording.csvName,
                                               fits);
    if (!alive || chosen.isEmpty())
        return;   // widget destroyed during the dialog, or the user cancelled (not an error)

    if (fits) {
        // The table the backend's spectrum_table route writes: the app reads it back, and so
        // does astropy.
        const QByteArray bytes = visivo::buildFitsSpectrumTable(
                key, values, xLbl, yLbl, u"VisIVO Visual Analytics"_s, px, py);
        if (bytes.isEmpty()) {
            QMessageBox::warning(this, csvTitle,
                                 u"The spectrum could not be written as a FITS table: its "
                                 u"axis and its values differ in length, or there is nothing "
                                 u"in them."_s);
            return;
        }
        QFile fitsOut(chosen);
        if (!fitsOut.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || fitsOut.write(bytes) != bytes.size()) {
            QMessageBox::warning(this, csvTitle,
                                 u"Could not write the file:\n%1\n\n%2"_s
                                         .arg(chosen, fitsOut.errorString()));
        }
        return;
    }

    QFile out(chosen);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::warning(this, csvTitle,
                             u"Could not open file for writing:\n%1\n\n%2"_s
                                     .arg(chosen, out.errorString()));
        return;
    }

    QTextStream w(&out);
    // Provenance preamble using '#' so the file stays readable as a plain
    // 2-column CSV in pandas / astropy / TOPCAT (those tools skip lines
    // starting with '#' by convention).
    w << u"# VisIVO spectrum export\n"_s;
    if (!fileLabel.isEmpty()) w << u"# dataset: "_s << fileLabel << u"\n"_s;
    if (px >= 0 && py >= 0)   // a line of sight; a region or a stack has none
        w << u"# pixel:   ("_s << px << u", "_s << py << u")\n"_s;
    if (!wcsLabel.isEmpty())  w << u"# wcs:     "_s << wcsLabel  << u"\n"_s;
    w << u"# samples: "_s << key.size() << u"\n"_s;
    // Header row + data. Sanitise label commas so the column count stays
    // exactly 2 (axis labels often contain units like "km/s" which are
    // safe, but a defensive replace future-proofs us).
    auto sanitiseLabel = [](const QString &s) {
        QString out = s;
        out.replace(u',', u';');
        return out;
    };
    w << sanitiseLabel(xLbl) << u","_s << sanitiseLabel(yLbl) << u"\n"_s;
    // Force C locale for numeric formatting so the decimal separator is
    // always '.' regardless of the user's regional settings — otherwise
    // an Italian (or other "," decimal) locale would emit "0,123" which
    // turns the file into a 3-column CSV that pandas / astropy can't read.
    const QLocale cLocale = QLocale::c();
    for (int i = 0; i < key.size(); ++i) {
        w << cLocale.toString(key[i],    'g', 12)
          << u","_s
          << cLocale.toString(values[i], 'g', 12)
          << u"\n"_s;
    }
    // _focusGuard restores spectrum-window focus on scope exit.
}

// ── Line identification overlay ──────────────────────────────────────────────

void ProfileWidget::setSpectralAxisContext(const QString &ctype, const QString &unit,
                                           double restFreqHz)
{
    m_axisCtype = ctype;
    m_axisUnit = unit;
    m_axisRestFreqHz = restFreqHz > 0.0 ? restFreqHz : 0.0;
}

namespace {

/// A frequency unit named inside a column header or a comment ("Freq-GHz",
/// "# unit = MHz"). Empty when the text names none.
QString unitHintIn(const QString &text)
{
    const QString t = text.toLower();
    // Longest first: "ghz" contains "hz".
    for (const auto &u : { QStringLiteral("ghz"), QStringLiteral("mhz"), QStringLiteral("khz"),
                           QStringLiteral("km/s"), QStringLiteral("m/s"), QStringLiteral("hz") })
        if (t.contains(u))
            return u;
    return QString();
}

/// Split on the separator the file actually uses. Catalogue exports are comma-
/// or colon-separated (Splatalogue offers both), hand-made lists tab-separated.
/// Split one row on @p sep, honouring double quotes ("" inside a quoted field is
/// a literal quote) and dropping the quotes from the result. A catalogue export
/// quotes any field that contains the separator — a chemical name with a comma
/// in it — and splitting blindly shifts every later column, which silently
/// discarded the row.
QStringList splitRow(const QString &row, QChar sep, bool *malformed = nullptr)
{
    QStringList out;
    QString field;
    bool inQuotes = false;
    if (malformed)
        *malformed = false;
    for (int i = 0; i < row.size(); ++i) {
        const QChar c = row.at(i);
        if (inQuotes) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < row.size() && row.at(i + 1) == QLatin1Char('"')) {
                    field.append(QLatin1Char('"'));
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                field.append(c);
            }
        } else if (c == QLatin1Char('"')) {
            inQuotes = true;
        } else if (c == sep) {
            out << field.trimmed();
            field.clear();
        } else {
            field.append(c);
        }
    }
    out << field.trimmed();
    // An unterminated quote means the row is not the CSV it claims to be. Say so
    // instead of returning a field that happens to parse.
    if (inQuotes && malformed)
        *malformed = true;
    return out;
}

/// The separator of the WHOLE file, decided once from its first data row and
/// looked for OUTSIDE quotes. Deciding per row let a tab-separated catalogue
/// switch to commas on any row whose quantum numbers contained one.
QChar detectSeparator(const QString &row)
{
    bool inQuotes = false;
    QSet<QChar> seen;
    for (const QChar c : row) {
        if (c == QLatin1Char('"'))
            inQuotes = !inQuotes;
        else if (!inQuotes)
            seen.insert(c);
    }
    for (const QChar sep : { QLatin1Char(','), QLatin1Char('\t'), QLatin1Char(';'),
                             QLatin1Char(':') })
        if (seen.contains(sep))
            return sep;
    return QLatin1Char(',');   // single-column file: any separator does
}

}   // namespace

QVector<ProfileWidget::RestLine> ProfileWidget::parseLineListFile(const QString &text,
                                                                 QString &unitHint,
                                                                 QString &formatNote,
                                                                 bool allowHeader,
                                                                 bool *retryAsTwoColumn)
{
    QVector<RestLine> out;
    unitHint.clear();
    formatNote.clear();
    if (retryAsTwoColumn)
        *retryAsTwoColumn = false;
    QStringList rows = text.split(QLatin1Char('\n'));
    // Comments can declare the unit ("# unit = GHz"), which spares the user a
    // guess in the dialog.
    QStringList data;
    for (const QString &raw : rows) {
        const QString row = raw.trimmed();
        if (row.isEmpty())
            continue;
        if (row.startsWith(QLatin1Char('#')) || row.startsWith(QLatin1Char('!'))) {
            if (unitHint.isEmpty() && row.contains(QStringLiteral("unit"), Qt::CaseInsensitive))
                unitHint = unitHintIn(row);
            continue;
        }
        data << row;
    }
    if (data.isEmpty())
        return out;

    // Header row? A catalogue export starts with column names, a hand-made list
    // with a number. That single test is what lets one code path read both.
    const QChar sep = detectSeparator(data.first());
    bool firstMalformed = false;
    const QStringList first = splitRow(data.first(), sep, &firstMalformed);
    bool firstIsNumber = false;
    if (!first.isEmpty())
        first.first().trimmed().toDouble(&firstIsNumber);
    if (firstMalformed) {
        // Its columns cannot be trusted, and guessing them mis-selected the
        // frequency column for every row that followed.
        formatNote = QStringLiteral("the first row is malformed (unterminated quote)");
        return out;
    }
    // Is the first row a header? Two rules that took three attempts to get right
    //, because both a header and a data row can begin with a number and
    // either can contain the word "frequency":
    //
    //  (a) a field NAMES a value column ("Freq-GHz", "Velocity") and is not
    //      itself a number — a hypothesis, which is then VERIFIED against the
    //      next row: the same column there must parse as a number. That keeps
    //      `Index,Species,Freq-GHz` a header while leaving the data row
    //      `115.271,CO frequency reference` alone, whose column 1 is a label in
    //      every row.
    //  (b) failing that, no numeric first field — the classic "all names" row.
    int nameValueCol = -1;
    for (int i = 0; i < first.size(); ++i) {
        const QString f = first.at(i).trimmed();
        const QString n = f.toLower();
        if (!(n.contains(QStringLiteral("freq")) || n.contains(QStringLiteral("velocity"))))
            continue;
        if (n.contains(QStringLiteral("err")))
            continue;   // an uncertainty column is not the value
        bool numeric = false;
        f.toDouble(&numeric);
        if (!numeric) {
            nameValueCol = i;
            break;
        }
    }
    bool namesValueColumn = false;
    if (nameValueCol >= 0 && data.size() >= 2) {
        const QStringList second = splitRow(data.at(1), sep);
        if (second.size() > nameValueCol) {
            bool numeric = false;
            second.at(nameValueCol).trimmed().toDouble(&numeric);
            namesValueColumn = numeric;
        }
    }
    int valueCol = 0, labelCol = 1, qnCol = -1;
    int startRow = 0;
    if (allowHeader && (namesValueColumn || !firstIsNumber) && first.size() >= 2) {
        startRow = 1;
        valueCol = -1;
        labelCol = -1;
        for (int i = 0; i < first.size(); ++i) {
            const QString name = first.at(i).trimmed().toLower();
            // The value: a frequency column, but never an uncertainty one
            // ("Freq Err"). Splatalogue ships both a computed and a measured
            // frequency; either does, so the first wins.
            if (valueCol < 0 && name.contains(QStringLiteral("freq"))
                && !name.contains(QStringLiteral("err")))
                valueCol = i;
            // …or a velocity column, for a list already in the observed frame —
            // and with the SAME uncertainty exclusion. Without it
            // `Species,Velocity Err,Velocity` selected the error column and
            // imported the uncertainties as the line positions.
            if (valueCol < 0 && !name.contains(QStringLiteral("err"))
                && (name.contains(QStringLiteral("velocity")) || name == QStringLiteral("v")))
                valueCol = i;
            if (labelCol < 0
                && (name.contains(QStringLiteral("species"))
                    || name.contains(QStringLiteral("chemical"))
                    || name.contains(QStringLiteral("molecule"))
                    || name == QStringLiteral("name")
                    || name == QStringLiteral("line")))
                labelCol = i;
            // Quantum numbers make the label useful ("CO 2-1"), so they are
            // appended to the species when the export carries them.
            if (qnCol < 0
                && (name.contains(QStringLiteral("qn")) || name.contains(QStringLiteral("quantum"))
                    || name.contains(QStringLiteral("transition"))))
                qnCol = i;
        }
        if (valueCol >= 0 && unitHint.isEmpty())
            unitHint = unitHintIn(first.at(valueCol));
        if (valueCol < 0) {
            formatNote = QStringLiteral(
                    "the header row names no frequency or velocity column");
            return out;
        }
        formatNote = QStringLiteral("catalogue export: value from “%1”")
                             .arg(first.at(valueCol).trimmed());
    } else {
        formatNote = QStringLiteral("two-column list (value, label)");
    }

    int malformedRows = 0;   // the first row is handled above, never counted twice
    for (int r = startRow; r < data.size(); ++r) {
        bool malformed = false;
        const QStringList parts = splitRow(data.at(r), sep, &malformed);
        if (malformed) {
            ++malformedRows;
            continue;
        }
        if (parts.size() <= valueCol)
            continue;
        bool ok = false;
        const double value = parts.at(valueCol).trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(value))
            continue;
        QString label;
        if (labelCol >= 0 && parts.size() > labelCol)
            label = parts.at(labelCol).trimmed();
        if (qnCol >= 0 && parts.size() > qnCol && !parts.at(qnCol).trimmed().isEmpty())
            label = label.isEmpty() ? parts.at(qnCol).trimmed()
                                    : label + QLatin1Char(' ') + parts.at(qnCol).trimmed();
        if (label.isEmpty())
            label = QString::number(value, 'g', 8);
        out.append({ value, label });
    }
    // Worth a two-column re-read only when the file's ONE row was taken for a
    // header: a header with no data rows under it is not a header at all. With
    // real data rows present the rejection stands.
    if (retryAsTwoColumn && out.isEmpty() && startRow == 1 && data.size() == 1)
        *retryAsTwoColumn = true;
    if (malformedRows > 0)
        formatNote += QStringLiteral("; %1 malformed row%2 skipped (unterminated quote)")
                              .arg(malformedRows)
                              .arg(malformedRows == 1 ? "" : "s");
    return out;
}

void ProfileWidget::loadLineIdFile()
{
    using namespace Qt::StringLiterals;
    // ── One dialog for the whole thing ───────────────────────────────────────
    // Where the lines come from, plus the two things no line list can tell us:
    // the unit its numbers are in, and the source's redshift (a list is in the
    // REST frame — drawn unshifted every marker is in the wrong place).
    const spectral::SpectralUnit axisUnit = spectral::parseSpectralUnit(m_axisUnit);
    QVector<RestLine> lines;
    QString unitHint, formatNote;

    QDialog dlg(this);
    dlg.setWindowTitle(u"Spectral Lines"_s);
    auto *form = new QFormLayout(&dlg);

    auto *sourceCombo = new QComboBox(&dlg);
    sourceCombo->addItem(u"Common radio / mm lines (bundled)"_s, 0);
    sourceCombo->addItem(u"File…"_s, 1);
    auto *browse = new QPushButton(u"Choose file…"_s, &dlg);
    browse->setVisible(false);
    form->addRow(u"Lines from:"_s, sourceCombo);
    form->addRow(QString(), browse);

    auto *intro = new QLabel(&dlg);
    intro->setWordWrap(true);
    form->addRow(intro);

    // What was used last time for THIS cube (the other parameter dialogs all
    // restore themselves; this one asked for the systemic velocity again on
    // every single use).
    const QVariantMap saved = m_datasetPersistKey.isEmpty()
            ? QVariantMap()
            : AnalysisParamStore().load(m_datasetPersistKey, u"spectral_lines"_s);

    auto *unitCombo = new QComboBox(&dlg);
    unitCombo->addItems({ u"GHz"_s, u"MHz"_s, u"kHz"_s, u"Hz"_s, u"km/s"_s, u"m/s"_s });
    if (saved.contains(u"unit"_s)) {
        const int idx = unitCombo->findText(saved.value(u"unit"_s).toString(),
                                            Qt::MatchFixedString);
        if (idx >= 0)
            unitCombo->setCurrentIndex(idx);
    }
    form->addRow(u"Values are in:"_s, unitCombo);

    auto *shiftCombo = new QComboBox(&dlg);
    shiftCombo->addItem(u"Systemic velocity (km/s, optical)"_s, 0);
    shiftCombo->addItem(u"Redshift z"_s, 1);
    shiftCombo->addItem(u"Already in the observed frame"_s, 2);
    if (saved.contains(u"shiftMode"_s)) {
        const int i = shiftCombo->findData(saved.value(u"shiftMode"_s).toInt());
        if (i >= 0)
            shiftCombo->setCurrentIndex(i);
    }
    auto *shiftValue = new QLineEdit(saved.contains(u"shiftValue"_s)
                                             ? saved.value(u"shiftValue"_s).toString()
                                             : u"0"_s,
                                     &dlg);
    shiftValue->setValidator(new QDoubleValidator(&dlg));
    form->addRow(u"Rest frame → observed:"_s, shiftCombo);
    form->addRow(u"Value:"_s, shiftValue);
    QObject::connect(shiftCombo, qOverload<int>(&QComboBox::currentIndexChanged), &dlg,
                     [shiftValue](int i) { shiftValue->setEnabled(i != 2); });

    // What the conversion has to work with, stated rather than assumed.
    QString axisNote = u"This axis: %1"_s.arg(m_axisCtype.isEmpty() ? u"unknown"_s : m_axisCtype);
    if (!m_axisUnit.isEmpty())
        axisNote += u" in %1"_s.arg(m_axisUnit);
    axisNote += m_axisRestFreqHz > 0.0
            ? u"  ·  cube rest frequency %1 MHz"_s.arg(m_axisRestFreqHz / 1.0e6, 0, 'f', 4)
            : u"  ·  no RESTFRQ in the header"_s;
    auto *axisLabel = new QLabel(axisNote, &dlg);
    axisLabel->setWordWrap(true);
    form->addRow(axisLabel);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    // Load a source into `lines` and reflect it in the dialog. The bundled list
    // is parsed by the SAME parser as a user file, so there is one format to
    // maintain and the bundled path exercises it.
    auto load = [&](const QString &text, const QString &origin) {
        bool retryAsTwoColumn = false;
        lines = parseLineListFile(text, unitHint, formatNote, /*allowHeader=*/true,
                                  &retryAsTwoColumn);
        // A single-row file whose row was taken for a header is a two-column list
        // whose only entry happened to contain a column-ish word. Re-read it as
        // data; a real catalogue header with unusable rows stays rejected.
        if (retryAsTwoColumn) {
            QString unit2, note2;
            const QVector<RestLine> retry =
                    parseLineListFile(text, unit2, note2, /*allowHeader=*/false);
            if (!retry.isEmpty()) {
                lines = retry;
                unitHint = unit2;
                formatNote = note2;
            }
        }
        if (!unitHint.isEmpty()) {
            const int idx = unitCombo->findText(unitHint, Qt::MatchFixedString);
            if (idx >= 0)
                unitCombo->setCurrentIndex(idx);
        }
        intro->setText(lines.isEmpty()
                               ? u"No usable lines in %1%2.\n\nAccepted: a two-column list "
                                 u"“value,label” (# for comments), or a catalogue export "
                                 u"(Splatalogue / CDMS style) whose header row names a "
                                 u"frequency column."_s
                                         .arg(origin)
                                         .arg(formatNote.isEmpty() ? QString()
                                                                   : u" - %1"_s.arg(formatNote))
                               : u"%1: %2 line%3 (%4)."_s.arg(origin)
                                         .arg(lines.size())
                                         .arg(lines.size() == 1 ? u""_s : u"s"_s)
                                         .arg(formatNote));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!lines.isEmpty());
    };
    auto loadBundled = [&]() {
        QFile f(u":/spectral_lines/common_lines.csv"_s);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            intro->setText(u"The bundled line list is missing from this build."_s);
            buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
            lines.clear();
            return;
        }
        load(QString::fromUtf8(f.readAll()),
             u"Bundled list (rounded to kHz, verify against CDMS / JPL before publishing)"_s);
    };
    auto loadFromFile = [&]() {
        const QString path = QFileDialog::getOpenFileName(
                &dlg, u"Load spectral line list"_s, QString(),
                u"Line lists (*.csv *.txt *.tsv);;All files (*)"_s);
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            intro->setText(u"Could not open %1."_s.arg(path));
            buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
            lines.clear();
            return;
        }
        load(QString::fromUtf8(f.readAll()), QFileInfo(path).fileName());
    };
    QObject::connect(sourceCombo, qOverload<int>(&QComboBox::currentIndexChanged), &dlg,
                     [&](int i) {
                         browse->setVisible(i == 1);
                         if (i == 0) {
                             loadBundled();
                         } else {
                             lines.clear();
                             intro->setText(u"Choose a line list file."_s);
                             buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
                             loadFromFile();
                         }
                     });
    QObject::connect(browse, &QPushButton::clicked, &dlg, [&]() { loadFromFile(); });
    loadBundled();   // the offline default, so the dialog opens with something usable

    if (dlg.exec() != QDialog::Accepted || lines.isEmpty())
        return;
    if (!axisUnit.ok) {
        QMessageBox::warning(this, u"Load Lines"_s,
                             u"Cannot place lines on this axis: its unit (“%1”) is not "
                             u"one this build can convert."_s.arg(m_axisUnit));
        return;
    }
    // The validator accepts the SYSTEM locale's decimal separator ("0,01" on an
    // Italian desktop) while QString::toDouble() only parses C-locale syntax —
    // and its success flag was ignored, so a perfectly valid entry silently
    // became a zero redshift. Try the system locale first, then C.
    const int mode = shiftCombo->currentData().toInt();
    double shift = 0.0;
    if (mode != 2) {
        bool ok = false;
        shift = QLocale::system().toDouble(shiftValue->text(), &ok);
        if (!ok)
            shift = QLocale::c().toDouble(shiftValue->text(), &ok);
        if (!ok) {
            QMessageBox::warning(this, u"Load Lines"_s,
                                 u"“%1” is not a number - give the systemic velocity in "
                                 u"km/s, or the redshift z."_s.arg(shiftValue->text()));
            return;
        }
    }
    if (!m_datasetPersistKey.isEmpty()) {
        AnalysisParamStore().save(m_datasetPersistKey, u"spectral_lines"_s,
                                  { { u"unit"_s, unitCombo->currentText() },
                                    { u"shiftMode"_s, mode },
                                    { u"shiftValue"_s, shiftValue->text() } });
    }
    applyLineList(lines, unitCombo->currentText(), mode, shift);
}

void ProfileWidget::applyLineList(const QVector<RestLine> &lines, const QString &unitText,
                                  int mode, double shift)
{
    using namespace Qt::StringLiterals;
    const spectral::AxisKind axisKind = spectral::axisKindFromCtype(m_axisCtype);
    const spectral::SpectralUnit axisUnit = spectral::parseSpectralUnit(m_axisUnit);
    const spectral::SpectralUnit fileUnit = spectral::parseSpectralUnit(unitText);
    if (!fileUnit.ok || !axisUnit.ok) {
        QMessageBox::warning(this, u"Load Lines"_s,
                             u"Cannot place lines on this axis: its unit (“%1”) is not "
                             u"one this build can convert."_s.arg(m_axisUnit));
        return;
    }
    double z = 0.0;
    if (mode == 0)
        z = spectral::redshiftFromOpticalVelocity(shift * 1.0e3);
    else if (mode == 1)
        z = shift;

    clearLineIdOverlay();
    int skipped = 0;
    QString skipReason;
    for (const RestLine &rl : lines) {
        const double si = rl.value * fileUnit.siFactor;
        double axisSi = 0.0;
        bool ok = false;
        if (fileUnit.quantity == 2) {   // a frequency list
            const double fObs = (mode == 2) ? si : spectral::observedFrequencyHz(si, z);
            if (axisUnit.quantity == 2) {
                axisSi = fObs;
                ok = true;
            } else {
                ok = spectral::axisValueForFrequency(fObs, axisKind, m_axisRestFreqHz, axisSi);
                if (!ok && skipReason.isEmpty())
                    skipReason = m_axisRestFreqHz > 0.0
                            ? u"the axis type (%1) is not one lines can be placed on"_s
                                      .arg(m_axisCtype.isEmpty() ? u"unknown"_s : m_axisCtype)
                            : u"this cube's header has no RESTFRQ, so a frequency list cannot "
                              u"be converted to its velocity axis"_s;
            }
        } else {   // a velocity list
            if (axisUnit.quantity != 1) {
                if (skipReason.isEmpty())
                    skipReason = u"the axis is a frequency axis, load the list in "
                                 u"Hz / MHz / GHz"_s;
            } else if (mode == 2) {
                // Already observed: the value IS the axis coordinate.
                axisSi = si;
                ok = true;
            } else {
                // A shift is a REDSHIFT, and a redshift acts on frequency. Take
                // the velocity back to a frequency in this axis's own convention,
                // redshift it there, and convert forward again — adding z·c to a
                // velocity is only right for the optical convention, and wrong by
                // ~v²/c on a VRAD or VELO axis.
                // Three different reasons a shift can fail, and the user needs the
                // right one: no rest frequency, an axis convention we cannot
                // invert, or a value/redshift outside the physical domain
                // (|v| ≥ c, z ≤ −1). Reporting "unsupported axis" for a valid
                // VRAD axis fed a superluminal value sends the user to fix the
                // wrong thing.
                if (!(m_axisRestFreqHz > 0.0)) {
                    if (skipReason.isEmpty())
                        skipReason = u"this cube's header has no RESTFRQ, so a velocity list "
                                     u"cannot be redshifted in this axis's convention, load it "
                                     u"already in the observed frame"_s;
                } else if (axisKind == spectral::AxisKind::Unknown) {
                    if (skipReason.isEmpty())
                        skipReason = u"the axis type (%1) is not one a shifted velocity list can "
                                     u"be placed on"_s
                                             .arg(m_axisCtype.isEmpty() ? u"unknown"_s
                                                                        : m_axisCtype);
                } else {
                    double fRest = 0.0;
                    if (spectral::frequencyForAxisValue(si, axisKind, m_axisRestFreqHz, fRest))
                        ok = spectral::axisValueForFrequency(
                                spectral::observedFrequencyHz(fRest, z), axisKind,
                                m_axisRestFreqHz, axisSi);
                    if (!ok && skipReason.isEmpty())
                        skipReason = u"a velocity at or beyond the speed of light (or a redshift "
                                     u"z ≤ −1) has no observed frequency, check the values and "
                                     u"the shift"_s;
                }
            }
        }
        if (!ok) {
            ++skipped;
            continue;
        }
        m_lineIds.append({ axisSi / axisUnit.siFactor, rl.label });
    }

    if (m_lineIds.isEmpty()) {
        QMessageBox::warning(this, u"Load Lines"_s,
                             u"None of the %1 lines could be placed on this axis: %2."_s
                                     .arg(lines.size())
                                     .arg(skipReason.isEmpty() ? u"unknown reason"_s : skipReason));
        return;
    }

    // In range? A list in the wrong unit or at the wrong redshift converts
    // perfectly well and lands entirely off-plot, where the user sees nothing at
    // all and concludes the feature is broken. Say it instead.
    int inRange = 0;
    if (ui->plot1) {
        const QCPRange xr = ui->plot1->xAxis->range();
        for (const SpectralLine &sl : m_lineIds)
            if (sl.frequency >= xr.lower && sl.frequency <= xr.upper)
                ++inRange;
    }
    drawLineIdOverlay();
    if (ui->plot1) ui->plot1->replot();
    if (inRange == 0) {
        const QCPRange xr = ui->plot1 ? ui->plot1->xAxis->range() : QCPRange();
        QMessageBox::information(
                this, u"Load Lines"_s,
                u"%1 line%2 placed, but none falls inside the plotted range "
                u"(%3 – %4 %5).\n\nCheck the unit and the systemic velocity / "
                u"redshift: a rest-frame list drawn unshifted lands outside the band."_s
                        .arg(m_lineIds.size())
                        .arg(m_lineIds.size() == 1 ? u""_s : u"s"_s)
                        .arg(xr.lower, 0, 'g', 6)
                        .arg(xr.upper, 0, 'g', 6)
                        .arg(m_axisUnit));
    } else if (skipped > 0) {
        QMessageBox::information(this, u"Load Lines"_s,
                                 u"%1 of %2 lines placed (%3 in the plotted range); %4 skipped: %5."_s
                                         .arg(m_lineIds.size())
                                         .arg(lines.size())
                                         .arg(inRange)
                                         .arg(skipped)
                                         .arg(skipReason.isEmpty() ? u"unconvertible"_s
                                                                   : skipReason));
    }
}

void ProfileWidget::drawLineIdOverlay()
{
    if (!ui->plot1 || m_lineIds.isEmpty()) return;

    const QColor lineColor(u"#E8A840"_s);   // warm amber, distinct from data
    const QColor textColor(u"#F0C060"_s);

    for (const auto &sl : m_lineIds) {
        // Vertical line spanning the full Y range
        auto *marker = new QCPItemLine(ui->plot1);
        marker->setPen(QPen(lineColor, 1.0, Qt::DashLine));
        marker->start->setTypeX(QCPItemPosition::ptPlotCoords);
        marker->start->setTypeY(QCPItemPosition::ptViewportRatio);
        marker->start->setCoords(sl.frequency, 0.0);
        marker->end->setTypeX(QCPItemPosition::ptPlotCoords);
        marker->end->setTypeY(QCPItemPosition::ptViewportRatio);
        marker->end->setCoords(sl.frequency, 1.0);
        m_lineIdMarkers.append(marker);

        // Label above the line
        auto *text = new QCPItemText(ui->plot1);
        text->setPositionAlignment(Qt::AlignBottom | Qt::AlignHCenter);
        text->position->setTypeX(QCPItemPosition::ptPlotCoords);
        text->position->setTypeY(QCPItemPosition::ptViewportRatio);
        text->position->setCoords(sl.frequency, 0.02);
        text->setText(sl.label);
        text->setColor(textColor);
        QFont f;
        f.setPixelSize(9);
        text->setFont(f);
        text->setRotation(-90);
        m_lineIdLabels.append(text);
    }
}

void ProfileWidget::clearLineIdOverlay()
{
    if (ui->plot1) {
        for (auto *m : m_lineIdMarkers) ui->plot1->removeItem(m);
        for (auto *t : m_lineIdLabels)  ui->plot1->removeItem(t);
        if (!m_lineIdMarkers.isEmpty() || !m_lineIdLabels.isEmpty())
            ui->plot1->replot();
    }
    m_lineIdMarkers.clear();
    m_lineIdLabels.clear();
    m_lineIds.clear();
}
