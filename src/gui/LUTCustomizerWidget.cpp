#include "LUTCustomizerWidget.h"
#include "ui_LUTCustomizerWidget.h"

#include "ColorMaps.h"
#include "ColormapIcon.h"
#include "FieldSelection.h"
#include "LutScale.h"
#include "theme/SegmentedToggle.h"

#include <cmath>

#include <vtkDataSetAttributes.h>
#include <vtkDoubleArray.h>
#include <vtkExtractHistogram.h>
#include <vtkImageData.h>
#include <vtkIntArray.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkPointData.h>
#include <vtkTable.h>

#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QDebug>
#include <QGridLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QScopedValueRollback>
#include <QBoxLayout>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QToolButton>
#include <QSignalBlocker>
#include <QSize>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Qt::StringLiterals;

namespace {
// The Min and Max marker lines of the histogram; the hint label colours its dots with them.
const QColor kMinLineColor(0, 190, 240);
const QColor kMaxLineColor(255, 140, 0);

constexpr vtkIdType histogramTargetSamples = 250000;
constexpr int histogramBinCount = 512;
double sampledPositiveFloor(vtkImageData *dataset)
{
    if (!dataset) {
        return 0.0;
    }
    auto *scalars =
            dataset->GetPointData() ? dataset->GetPointData()->GetScalars() : nullptr;
    const vtkIdType nels = dataset->GetNumberOfPoints();
    if (!scalars || nels <= 0) {
        return 0.0;
    }

    const vtkIdType stride =
            std::max<vtkIdType>(1, static_cast<vtkIdType>(std::ceil(
                                           static_cast<double>(nels) / histogramTargetSamples)));
    std::vector<double> positives;
    positives.reserve(static_cast<std::size_t>(std::min<vtkIdType>(nels / stride, 32768)));
    for (vtkIdType i = 0; i < nels; i += stride) {
        const double value = scalars->GetComponent(i, 0);
        if (std::isfinite(value) && value > 0.0) {
            positives.push_back(value);
        }
    }
    if (positives.empty()) {
        return 0.0;
    }
    std::sort(positives.begin(), positives.end());
    const std::size_t index =
            std::min<std::size_t>(positives.size() - 1,
                                  static_cast<std::size_t>(std::floor((positives.size() - 1) * 0.01)));
    return LutScale::logFloor(positives[index], positives.back());
}
}

namespace {
/// The two ends as text: six digits as everywhere, more when they would read alike (a host moved
/// one end a hair from the other): text that is read back must still be a range.
QPair<QString, QString> rangeTexts(double lo, double hi)
{
    int digits = 6;
    while (digits < 17
           && !(QString::number(lo, 'g', digits).toDouble()
                < QString::number(hi, 'g', digits).toDouble()))
        ++digits;
    return { QString::number(lo, 'g', digits), QString::number(hi, 'g', digits) };
}
}  // namespace

LUTCustomizerWidget::LUTCustomizerWidget(QWidget *parent)
    : QWidget(parent), ui(new Ui::LUTCustomizerWidget), selectedLine(nullptr)
{
    ui->setupUi(this);

    this->setupPlot();

    // Setup line edits
    ui->lineMin->setValidator(new QDoubleValidator(ui->lineMin));
    ui->lineMax->setValidator(new QDoubleValidator(ui->lineMax));
    QObject::connect(ui->lineMin, &QLineEdit::textEdited, this,
                     &LUTCustomizerWidget::updateReferenceLines);
    QObject::connect(ui->lineMax, &QLineEdit::textEdited, this,
                     &LUTCustomizerWidget::updateReferenceLines);
    // textEdited fires for typing only, never for the setText() of a re-seed.
    QObject::connect(ui->lineMin, &QLineEdit::textEdited, this, [this]() {
        m_rangeEdited = true;
        m_minEnd = RangeEnd::Typed;
    });
    QObject::connect(ui->lineMax, &QLineEdit::textEdited, this, [this]() {
        m_rangeEdited = true;
        m_maxEnd = RangeEnd::Typed;
    });

    // Setup reset buttons
    ui->btnResetMin->setIcon(QIcon(u":/icons/RESET.png"_s));
    ui->btnResetMax->setIcon(QIcon(u":/icons/RESET.png"_s));
    ui->btnResetMin->setToolTip(u"Reset min to data minimum"_s);
    ui->btnResetMax->setToolTip(u"Reset max to data maximum"_s);
    QObject::connect(ui->btnResetMin, &QToolButton::clicked, this, &LUTCustomizerWidget::resetMin);
    QObject::connect(ui->btnResetMax, &QToolButton::clicked, this, &LUTCustomizerWidget::resetMax);

    // Color Maps Combobox — gradient preview icons (same pattern as other viewers)
    ui->comboLut->setIconSize(QSize(80, 14));
    auto cmaps = ColorMaps::GetColorMapNames();
    std::for_each(cmaps.cbegin(), cmaps.cend(), [this](const std::string &name) {
        if (name == "MinMax")
            return;   // a range mode, not a colormap (§5.4b)
        ui->comboLut->addItem(makeColormapIcon(name), QString::fromStdString(name));
    });
    ui->comboLut->setCurrentText(QString::fromStdString(ColorMaps::DefaultColorMap));

    // Colour-scale stretch — segmented Linear / Log / Sqrt / Square / Power
    // control (the SegmentedToggle exposes a QComboBox-flavoured API). The
    // mode list + tool-tips come from the shared LutScale helper so every
    // viewer stays consistent.
    {
        const auto labels = LutScale::modeLabels();
        const auto tips = LutScale::modeToolTips();
        for (std::size_t i = 0; i < labels.size(); ++i) {
            // fromUtf8: the tool-tips contain non-ASCII (√t, t², γ, em-dash).
            ui->comboScale->addItem(QString::fromUtf8(labels[i]),
                                    QString::fromUtf8(tips[i]));
        }
    }
    QObject::connect(ui->comboScale, &SegmentedToggle::currentIndexChanged, this,
                     &LUTCustomizerWidget::changeScaleMode);

    // Power exponent (γ) — only relevant when the Power mode is selected.
    this->gammaSpin = new QDoubleSpinBox(this);
    this->gammaSpin->setRange(0.1, 10.0);
    this->gammaSpin->setSingleStep(0.1);
    this->gammaSpin->setDecimals(2);
    this->gammaSpin->setValue(this->m_gamma);
    this->gammaSpin->setToolTip(u"Exponent γ for the Power stretch (t^γ)."_s);
    this->gammaLabel = new QLabel(u"Power γ"_s, this);
    if (auto *grid = qobject_cast<QGridLayout *>(ui->groupLut->layout())) {
        grid->addWidget(this->gammaLabel, 4, 0);
        grid->addWidget(this->gammaSpin, 4, 1, 1, 2);
    }
    this->gammaLabel->setVisible(false);
    this->gammaSpin->setVisible(false);
    QObject::connect(this->gammaSpin, &QDoubleSpinBox::valueChanged, this,
                     [this](double v) { this->m_gamma = v; });

    // Apply button
    QObject::connect(ui->buttonBox, &QDialogButtonBox::clicked, this,
                     &LUTCustomizerWidget::buttonClicked);

    // Hint label inserted between the plot and the Lookup Table group
    auto *hintLbl = new QLabel(
            u"Drag the <span style='color:%1'>\u25cf</span> cyan (Min) or "
            u"<span style='color:%2'>\u25cf</span> orange (Max) line, or edit values below."_s
                    .arg(kMinLineColor.name(), kMaxLineColor.name()),
            this);
    hintLbl->setTextFormat(Qt::RichText);
    hintLbl->setStyleSheet(u"QLabel { color: #607080; font-size: 9px; padding: 0 4px; }"_s);
    hintLbl->setAlignment(Qt::AlignCenter);
    this->m_defaultHint = hintLbl->text();
    if (auto *vl = qobject_cast<QVBoxLayout *>(ui->controls->layout()))
        vl->insertWidget(0, hintLbl);
    this->m_hint = hintLbl;
}

LUTCustomizerWidget::~LUTCustomizerWidget()
{
    delete ui;
}

void LUTCustomizerWidget::setupPlot()
{
    // ── Dark background matching the app theme ────────────────────────────────
    ui->plot->setBackground(QBrush(QColor(12, 22, 34)));
    ui->plot->axisRect()->setBackground(QBrush(QColor(8, 16, 26)));
    const QPen axisPen(QColor(80, 110, 140));
    const QPen subTickPen(QColor(55, 75, 100));
    const QColor tickLabelColor(155, 180, 210);
    for (auto *axis : { ui->plot->xAxis, ui->plot->yAxis }) {
        axis->setBasePen(axisPen);
        axis->setTickPen(axisPen);
        axis->setSubTickPen(subTickPen);
        axis->setTickLabelColor(tickLabelColor);
        axis->setLabelColor(tickLabelColor);
    }
    // Astrophysical cubes are dominated by background / near-zero voxels.
    // On a linear Y axis the background bin can be ~10⁵× larger than any
    // signal bin, flattening everything else to a single pixel of height —
    // the user effectively sees one spike and nothing else. Logarithmic Y
    // surfaces both the background peak and the long emission tail, which
    // is what the LUT customiser really wants to display. The Y ticks stay
    // shown (raw counts) so the user can read the dynamic range.
    ui->plot->yAxis->setScaleType(QCPAxis::stLogarithmic);
    ui->plot->yAxis->setTicker(QSharedPointer<QCPAxisTickerLog>(new QCPAxisTickerLog));
    ui->plot->yAxis->setTickLabels(true);
    ui->plot->yAxis->setNumberFormat(u"eb"_s);   // "10^N" exponent format
    ui->plot->yAxis->setNumberPrecision(0);

    // No iSelectItems: a Min/Max line is taken on the press (pickReferenceLine); the
    // plot's own click selection comes on the release and would highlight a line again.
    ui->plot->setInteractions(QCP::iRangeDrag);
    ui->plot->axisRect()->setRangeDrag(Qt::Horizontal);

    // ── Histogram graph — impulse style (vertical bars from y=0). lsImpulse
    // ── reads correctly on both linear and log Y, unlike lsStepCenter which
    // ── shows step transitions even where adjacent bins are zero.
    ui->plot->addGraph();
    ui->plot->graph()->setLineStyle(QCPGraph::lsImpulse);
    ui->plot->graph()->setPen(QPen(QColor(50, 150, 230, 220), 1));

    // Said in the plot while the backend's counts are on their way.
    this->m_plotNote = new QCPItemText(ui->plot);
    this->m_plotNote->position->setType(QCPItemPosition::ptAxisRectRatio);
    this->m_plotNote->position->setCoords(0.5, 0.5);
    this->m_plotNote->setPositionAlignment(Qt::AlignCenter);
    this->m_plotNote->setColor(QColor(155, 180, 210));
    this->m_plotNote->setSelectable(false);
    this->m_plotNote->setVisible(false);

    // ── Min marker — cyan, width 2 (QCPItemStraightLine extends to plot edges) ─
    this->refLineMin = new QCPItemStraightLine(ui->plot);
    QPen minPen(kMinLineColor);
    minPen.setWidth(2);
    this->refLineMin->setPen(minPen);
    QPen minSelPen(QColor(80, 225, 255));
    minSelPen.setWidth(3);
    this->refLineMin->setSelectedPen(minSelPen);
    this->refLineMin->point1->setCoords(0, 0);
    this->refLineMin->point2->setCoords(0, 1);

    // ── Max marker — orange, width 2 ─────────────────────────────────────────
    this->refLineMax = new QCPItemStraightLine(ui->plot);
    QPen maxPen(kMaxLineColor);
    maxPen.setWidth(2);
    this->refLineMax->setPen(maxPen);
    QPen maxSelPen(QColor(255, 205, 60));
    maxSelPen.setWidth(3);
    this->refLineMax->setSelectedPen(maxSelPen);
    this->refLineMax->point1->setCoords(0, 0);
    this->refLineMax->point2->setCoords(0, 1);

    // A line is picked up on the press, near it as well as on it: the plot's own
    // item click comes on the release, after the press has started a pan.
    QObject::connect(ui->plot, &QCustomPlot::mousePress, this,
                     &LUTCustomizerWidget::pickReferenceLine);
    QObject::connect(ui->plot, &QCustomPlot::mouseMove, this,
                     &LUTCustomizerWidget::moveReferenceLine);
    QObject::connect(ui->plot, &QCustomPlot::mouseRelease, this,
                     &LUTCustomizerWidget::deselectReferenceLine);
}

double LUTCustomizerWidget::positiveFloor() const
{
    return this->m_backendHist ? this->m_backendHist->positiveFloor()
                               : sampledPositiveFloor(this->dataset);
}

void LUTCustomizerWidget::plotHistogram()
{
    QElapsedTimer timer;
    timer.start();
    qDebug().noquote() << QStringLiteral("[lut] histogram update started");
    if (this->m_backendHist) {
        // No voxels here: the backend's counts, or a line saying they are coming.
        if (this->m_backendHist->hasCounts()) {
            this->drawHistogram(this->m_backendHist->counts, this->m_backendHist->lo,
                                this->m_backendHist->hi);
        } else {
            this->drawHistogramNote(this->m_backendHist->pending
                                            ? u"Loading the histogram..."_s
                                            : u"No histogram for this view"_s);
        }
        return;
    }
    if (!this->dataset) {
        return;
    }

    const vtkIdType nels = this->dataset->GetNumberOfPoints();
    if (nels <= 0 || !std::isfinite(this->datasetRange[0]) || !std::isfinite(this->datasetRange[1])
        || this->datasetRange[0] >= this->datasetRange[1]) {
        return;
    }

    auto *scalars =
            this->dataset->GetPointData() ? this->dataset->GetPointData()->GetScalars() : nullptr;
    if (!scalars) {
        return;
    }

    const vtkIdType stride =
            std::max<vtkIdType>(1, static_cast<vtkIdType>(std::ceil(
                                           static_cast<double>(nels) / histogramTargetSamples)));
    const double minValue = this->datasetRange[0];
    const double maxValue = this->datasetRange[1];
    const double binWidth = (maxValue - minValue) / static_cast<double>(histogramBinCount);
    if (!std::isfinite(binWidth) || binWidth <= 0.0) {
        return;
    }

    std::vector<double> bins(histogramBinCount, 0.0);
    for (vtkIdType i = 0; i < nels; i += stride) {
        const double value = scalars->GetComponent(i, 0);
        if (!std::isfinite(value)) {
            continue;
        }
        int bin = static_cast<int>(std::floor((value - minValue) / binWidth));
        bin = std::clamp(bin, 0, histogramBinCount - 1);
        bins[static_cast<std::size_t>(bin)] += 1.0;
    }
    this->drawHistogram(bins, minValue, maxValue);
    qDebug().noquote()
            << QStringLiteral("[lut] histogram update completed ms=%1").arg(timer.elapsed());
}

void LUTCustomizerWidget::drawHistogramNote(const QString &text)
{
    ui->plot->graph()->data()->clear();
    ui->plot->yAxis->setRange(0.0, 1.0);
    this->m_plotNote->setText(text);
    this->m_plotNote->setVisible(true);
    const double *lutRange = this->lut->GetTableRange();
    this->refLineMin->point1->setCoords(lutRange[0], 0);
    this->refLineMin->point2->setCoords(lutRange[0], 1);
    this->refLineMax->point1->setCoords(lutRange[1], 0);
    this->refLineMax->point2->setCoords(lutRange[1], 1);
    this->changeAxisScaling(false);
}

void LUTCustomizerWidget::drawHistogram(const std::vector<double> &bins, double minValue,
                                        double maxValue)
{
    this->m_plotNote->setVisible(false);
    const int binCount = static_cast<int>(bins.size());
    const double binWidth = (maxValue - minValue) / static_cast<double>(binCount);
    QVector<double> x(binCount), y(binCount);
    for (int i = 0; i < binCount; ++i) {
        x[i] = minValue + (i + 0.5) * binWidth;
        y[i] = bins[static_cast<std::size_t>(i)];
    }
    ui->plot->graph()->setData(x, y, true);
    // Graph pen/brush are set once in setupPlot() — don't override here.
    //
    // Y range: rescale on the actual bin counts. On a logarithmic Y axis the
    // lower bound must be > 0; QCustomPlot's rescaleAxes() already handles
    // this for log scale by ignoring zero/negative values, but we set an
    // explicit floor of 1 (count) to make sure the first decade is visible
    // regardless of the bin distribution.
    ui->plot->graph()->rescaleValueAxis(false, true);   // y = counts
    {
        QCPRange yr = ui->plot->yAxis->range();
        if (ui->plot->yAxis->scaleType() == QCPAxis::stLogarithmic) {
            yr.lower = std::max(1.0, yr.lower);
            yr.upper = std::max(yr.upper, yr.lower * 10.0);
        } else {
            yr.lower = 0.0;
        }
        ui->plot->yAxis->setRange(yr);
    }
    // X range is set authoritatively by changeAxisScaling() below — it knows
    // whether log or linear is active and uses the positive-floor estimate to
    // avoid log(0)/log(negative) issues when the dataset spans zero.

    // QCPItemStraightLine is defined by two points; any two points with the same x
    // give an infinite vertical line — no Y-range bookkeeping needed.
    const double *lutRange = this->lut->GetTableRange();
    this->refLineMin->point1->setCoords(lutRange[0], 0);
    this->refLineMin->point2->setCoords(lutRange[0], 1);
    this->refLineMax->point1->setCoords(lutRange[1], 0);
    this->refLineMax->point2->setCoords(lutRange[1], 1);

    this->changeAxisScaling(this->m_scaleMode == LutScale::Mode::Log);
}

void LUTCustomizerWidget::changeScaleMode(int index)
{
    this->m_scaleMode = static_cast<LutScale::Mode>(std::clamp(index, 0, 4));
    const bool power = (this->m_scaleMode == LutScale::Mode::Power);
    if (this->gammaLabel) {
        this->gammaLabel->setVisible(power);
    }
    if (this->gammaSpin) {
        this->gammaSpin->setVisible(power);
    }
    // The histogram x-axis only switches to logarithmic for the Log mode; the
    // Sqrt/Square/Power stretches keep a linear value axis (the non-linearity
    // lives in the colour mapping, not the data positions).
    this->changeAxisScaling(this->m_scaleMode == LutScale::Mode::Log);
}

void LUTCustomizerWidget::changeAxisScaling(bool logarithmic)
{
    const double positiveFloor = this->positiveFloor();
    const bool safeLogarithmic = logarithmic && positiveFloor > 0.0;
    if (safeLogarithmic) {
        ui->plot->xAxis->setScaleType(QCPAxis::stLogarithmic);
        ui->plot->xAxis->setTicker(QSharedPointer<QCPAxisTickerLog>(new QCPAxisTickerLog));
        const double upper = std::max(this->datasetRange[1], positiveFloor * 10.0);
        ui->plot->xAxis->setRange(positiveFloor, upper);
    } else {
        ui->plot->xAxis->setScaleType(QCPAxis::stLinear);
        ui->plot->xAxis->setTicker(QSharedPointer<QCPAxisTicker>(new QCPAxisTicker));
        // Linear range: include the whole dataset value range with a small
        // padding so the cyan/orange markers are not clipped at the borders.
        if (std::isfinite(this->datasetRange[0]) && std::isfinite(this->datasetRange[1])
            && this->datasetRange[0] < this->datasetRange[1]) {
            const double pad = 0.02 * (this->datasetRange[1] - this->datasetRange[0]);
            ui->plot->xAxis->setRange(this->datasetRange[0] - pad,
                                      this->datasetRange[1] + pad);
        }
    }

    ui->plot->replot();
}

void LUTCustomizerWidget::init(vtkImageData *dataset, vtkLookupTable *lut)
{
    // Back-compat entry point: infer Linear/Log from the table's native scale
    // (callers that track Sqrt/Square/Power use the mode-aware overload below).
    const LutScale::Mode mode =
            (lut && lut->UsingLogScale()) ? LutScale::Mode::Log : LutScale::Mode::Linear;
    this->init(dataset, lut, mode, this->m_gamma);
}

void LUTCustomizerWidget::init(vtkImageData *dataset, vtkLookupTable *lut,
                               LutScale::Mode mode, double gamma)
{
    if (!dataset || !lut) {
        return;
    }
    // Filling the controls from the layer is not an edit: a live editor must
    // not write the layer back as the panel is rebound to it.
    const QScopedValueRollback<bool> initialising(this->m_initialising, true);
    this->m_backendHist.reset();
    this->dataset = dataset;
    this->dataset->GetScalarRange(this->datasetRange);
    this->bindLut(lut, mode, gamma);
}

void LUTCustomizerWidget::init(const visivo::LutHistogram &histogram, vtkLookupTable *lut,
                               LutScale::Mode mode, double gamma)
{
    if (!lut) {
        return;
    }
    const QScopedValueRollback<bool> initialising(this->m_initialising, true);
    this->dataset = nullptr;
    this->m_backendHist = histogram;
    this->datasetRange[0] = histogram.hasRange() ? histogram.lo : 0.0;
    this->datasetRange[1] = histogram.hasRange() ? histogram.hi : 0.0;
    this->bindLut(lut, mode, gamma);
}

void LUTCustomizerWidget::setHistogram(const visivo::LutHistogram &histogram,
                                       LutScale::Mode mode, double gamma)
{
    if (!this->lut) {
        return;
    }
    // Not an edit: only the plot is redrawn.
    const QScopedValueRollback<bool> initialising(this->m_initialising, true);
    this->dataset = nullptr;
    this->m_backendHist = histogram;
    this->datasetRange[0] = histogram.hasRange() ? histogram.lo : 0.0;
    this->datasetRange[1] = histogram.hasRange() ? histogram.hi : 0.0;
    // Min and Max the user has not touched follow the layer (its range may be
    // what just became known); ones they typed in stay theirs.
    const double *held = this->lut->GetTableRange();
    const auto lutRange = visivo::fields::openedRange(held[0], held[1]);
    const auto shownText = rangeTexts(this->m_shownRange[0], this->m_shownRange[1]);
    if (ui->lineMin->text() == shownText.first && ui->lineMax->text() == shownText.second) {
        this->m_shownRange[0] = lutRange[0];
        this->m_shownRange[1] = lutRange[1];
        const auto [minText, maxText] = rangeTexts(lutRange[0], lutRange[1]);
        ui->lineMin->setText(minText);
        ui->lineMax->setText(maxText);
    }
    const QString map = QString::fromStdString(this->lut->GetObjectName());
    if (ui->comboLut->currentText() == this->m_shownMap) {
        ui->comboLut->setCurrentText(map);
        this->m_shownMap = map;
    }
    if (this->gammaSpin && qFuzzyCompare(this->gammaSpin->value() + 1.0, this->m_shownGamma + 1.0)) {
        const QSignalBlocker blocker(this->gammaSpin);
        this->gammaSpin->setValue(gamma);
        this->m_gamma = gamma;
        this->m_shownGamma = gamma;
    }
    if (ui->comboScale->currentIndex() == this->m_shownMode) {
        this->m_shownMode = static_cast<int>(mode);
        ui->comboScale->setCurrentIndex(this->m_shownMode);
        this->changeScaleMode(this->m_shownMode);   // also when the index did not change
    }
    this->plotHistogram();
    // The plot put the lines on the layer's range: back to the fields' values.
    this->updateReferenceLines();
}

void LUTCustomizerWidget::bindLut(vtkLookupTable *lut, LutScale::Mode mode, double gamma)
{
    // Another map is another range: a binding of the same one (the view
    // refreshing under a live edit) keeps what the Log floor replaced.
    if (this->lut.Get() != lut)
        this->m_logFloor.forget();
    this->lut = lut;
    this->m_scaleMode = mode;
    this->m_gamma = gamma;
    this->m_rangeEdited = false;
    this->m_minEnd = this->m_maxEnd = RangeEnd::Untouched;
    this->clearRangeProblem();
    // A constant plane has a table with no width: the editor opens on a small span around its
    // value, so Min and Max can be edited.
    const double *held = this->lut->GetTableRange();
    const auto lutRange = visivo::fields::openedRange(held[0], held[1]);
    this->m_shownRange[0] = lutRange[0];
    this->m_shownRange[1] = lutRange[1];
    const auto [minText, maxText] = rangeTexts(lutRange[0], lutRange[1]);
    ui->lineMin->setText(minText);
    ui->lineMax->setText(maxText);
    ui->comboLut->setCurrentText(QString::fromStdString(this->lut->GetObjectName()));
    if (this->gammaSpin) {
        const QSignalBlocker blocker(this->gammaSpin);
        this->gammaSpin->setValue(gamma);
    }
    ui->comboScale->setCurrentIndex(static_cast<int>(mode));
    this->m_shownMap = ui->comboLut->currentText();
    this->m_shownMode = static_cast<int>(mode);
    this->m_shownGamma = gamma;
    // Ensure gamma-row visibility + plot axis match even if the combo did not
    // emit (e.g. when the index was already at `mode`).
    this->changeScaleMode(static_cast<int>(mode));

    this->plotHistogram();
}

void LUTCustomizerWidget::unbind()
{
    this->dataset = nullptr;
    this->lut = nullptr;
    this->m_backendHist.reset();
    this->m_rangeEdited = false;
    this->m_minEnd = this->m_maxEnd = RangeEnd::Untouched;
    this->clearRangeProblem();
    this->setEnabled(false);
}

void LUTCustomizerWidget::showLutRange(bool onlyUntouched)
{
    if (!this->lut)
        return;
    const double *held = this->lut->GetTableRange();
    const auto r = visivo::fields::openedRange(held[0], held[1]);
    const auto [minText, maxText] = rangeTexts(r[0], r[1]);
    if (!onlyUntouched || this->m_minEnd == RangeEnd::Untouched) {
        ui->lineMin->setText(minText);
        this->m_shownRange[0] = r[0];
    }
    if (!onlyUntouched || this->m_maxEnd == RangeEnd::Untouched) {
        ui->lineMax->setText(maxText);
        this->m_shownRange[1] = r[1];
    }
    this->updateReferenceLines();
}

void LUTCustomizerWidget::showRangeProblem(const QString &why)
{
    static const QString marked = u"QLineEdit { border: 1px solid #d9534f; }"_s;
    ui->lineMin->setStyleSheet(marked);
    ui->lineMax->setStyleSheet(marked);
    if (this->m_hint) {
        this->m_hint->setTextFormat(Qt::PlainText);
        this->m_hint->setText(why);
        this->m_hint->setStyleSheet(
                u"QLabel { color: #d9534f; font-size: 10px; padding: 0 4px; }"_s);
        this->m_hint->setWordWrap(true);
    }
}

void LUTCustomizerWidget::clearRangeProblem()
{
    ui->lineMin->setStyleSheet(QString());
    ui->lineMax->setStyleSheet(QString());
    if (this->m_hint && !this->m_defaultHint.isEmpty()) {
        this->m_hint->setTextFormat(Qt::RichText);
        this->m_hint->setText(this->m_defaultHint);
        this->m_hint->setStyleSheet(
                u"QLabel { color: #607080; font-size: 9px; padding: 0 4px; }"_s);
    }
}

void LUTCustomizerWidget::resetMin()
{
    m_rangeEdited = true;
    m_minEnd = RangeEnd::Reset;
    this->clearRangeProblem();   // the end is put back: what was refused is not pending
    // A constant dataset resets to the span the editor opened on, not to a range with no width.
    const double lo = visivo::fields::openedRange(this->datasetRange[0], this->datasetRange[1])[0];
    ui->lineMin->setText(QString::number(lo));
    this->refLineMin->point1->setCoords(lo, 0);
    this->refLineMin->point2->setCoords(lo, 1);
    ui->plot->replot();
}

void LUTCustomizerWidget::resetMax()
{
    m_rangeEdited = true;
    m_maxEnd = RangeEnd::Reset;
    this->clearRangeProblem();
    const double hi = visivo::fields::openedRange(this->datasetRange[0], this->datasetRange[1])[1];
    ui->lineMax->setText(QString::number(hi));
    this->refLineMax->point1->setCoords(hi, 0);
    this->refLineMax->point2->setCoords(hi, 1);
    ui->plot->replot();
}

QCPItemStraightLine *LUTCustomizerWidget::referenceLineAt(int px) const
{
    // The nearer of the two within a few pixels; on a tie (the lines on one
    // pixel) the side of the press picks: left takes Min, right takes Max.
    constexpr double kGrab = 6.0;
    const auto pixelOf = [this](const QCPItemStraightLine *line) {
        return ui->plot->xAxis->coordToPixel(line->point1->coords().x());
    };
    const double dMin = px - pixelOf(this->refLineMin);
    const double dMax = px - pixelOf(this->refLineMax);
    const bool nearMin = std::abs(dMin) <= kGrab;
    const bool nearMax = std::abs(dMax) <= kGrab;
    if (nearMin && nearMax) {
        if (std::abs(std::abs(dMin) - std::abs(dMax)) < 0.5)
            return dMax > 0 ? this->refLineMax : this->refLineMin;
        return std::abs(dMin) < std::abs(dMax) ? this->refLineMin : this->refLineMax;
    }
    return nearMin ? this->refLineMin : nearMax ? this->refLineMax : nullptr;
}

void LUTCustomizerWidget::pickReferenceLine(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    QCPItemStraightLine *line = referenceLineAt(event->pos().x());
    if (!line)
        return;   // away from both: the press pans the plot
    // Before the plot hands the press on: no pan starts under the line.
    this->selectedLine = line;
    ui->plot->setInteraction(QCP::iRangeDrag, false);
    line->setSelected(true);
    ui->plot->replot();
}

void LUTCustomizerWidget::moveReferenceLine(QMouseEvent *event)
{
    if (!this->selectedLine || event->buttons() == Qt::NoButton) {
        // Hovering: show that a line can be taken.
        if (event->buttons() == Qt::NoButton) {
            if (referenceLineAt(event->pos().x()))
                ui->plot->setCursor(Qt::SizeHorCursor);
            else
                ui->plot->unsetCursor();
        }
        return;
    }

    this->m_lineDragged = true;   // a live editor applies it when the button is released
    this->m_rangeEdited = true;
    (this->selectedLine == this->refLineMin ? this->m_minEnd : this->m_maxEnd) = RangeEnd::Typed;
    double x = ui->plot->xAxis->pixelToCoord(event->pos().x());

    // Enforce Min < Max: prevent the two markers from crossing
    if (this->selectedLine == this->refLineMin) {
        const double maxX = this->refLineMax->point1->coords().x();
        x = std::min(x, maxX - 1e-10);
        ui->lineMin->setText(QString::number(x));
    } else {
        const double minX = this->refLineMin->point1->coords().x();
        x = std::max(x, minX + 1e-10);
        ui->lineMax->setText(QString::number(x));
    }

    this->selectedLine->point1->setCoords(x, 0);
    this->selectedLine->point2->setCoords(x, 1);
    ui->plot->replot();
}

void LUTCustomizerWidget::deselectReferenceLine()
{
    this->selectedLine = nullptr;
    ui->plot->setInteraction(QCP::iRangeDrag, true);
    ui->plot->deselectAll();
    ui->plot->replot();
}

void LUTCustomizerWidget::updateReferenceLines()
{
    const double minX = ui->lineMin->text().toDouble();
    const double maxX = ui->lineMax->text().toDouble();
    this->refLineMin->point1->setCoords(minX, 0);
    this->refLineMin->point2->setCoords(minX, 1);
    this->refLineMax->point1->setCoords(maxX, 0);
    this->refLineMax->point2->setCoords(maxX, 1);
    ui->plot->replot();
}

void LUTCustomizerWidget::updateLut()
{
    if (!this->lut) {
        return;
    }
    double minValue = ui->lineMin->text().toDouble();
    double maxValue = ui->lineMax->text().toDouble();
    if (!std::isfinite(minValue) || !std::isfinite(maxValue)) {
        return;
    }
    if (minValue >= maxValue) {
        // Never a silent no-op. A host with an auto end moves it when only one end was set by
        // this edit; otherwise the range is refused and the user told why.
        const bool bothSet = this->m_minEnd == RangeEnd::Typed && this->m_maxEnd == RangeEnd::Typed;
        const bool oneSet = this->m_minEnd != RangeEnd::Untouched
                || this->m_maxEnd != RangeEnd::Untouched;
        const auto mode = static_cast<LutScale::Mode>(std::clamp(ui->comboScale->currentIndex(), 0, 4));
        if (this->m_hostMovesCrossedEnd && oneSet && !bothSet) {
            if (mode == LutScale::Mode::Log && !(maxValue > 0.0)) {
                this->showRangeProblem(u"A log scale needs a Max above zero."_s);
                return;
            }
            this->m_requested[0] = minValue;
            this->m_requested[1] = maxValue;
            this->m_scaleMode = mode;
            this->m_gamma = this->gammaSpin ? this->gammaSpin->value() : this->m_gamma;
            // The colour map, stretch and exponent chosen with this edit still apply: the table
            // takes them over the range it holds, and the host then settles the range.
            const double *held = this->lut->GetTableRange();
            LutScale::build(this->lut, ui->comboLut->currentText().toStdString(), this->m_scaleMode,
                            held[0], held[1], this->m_gamma);
            this->clearRangeProblem();
            this->m_rangeCrossed = true;
            this->m_crossedRefusal.clear();
            emit this->lutUpdated();
            this->m_rangeCrossed = false;
            if (!this->m_crossedRefusal.isEmpty()) {
                this->showRangeProblem(this->m_crossedRefusal);
                this->m_crossedRefusal.clear();
                return;   // nothing was applied: what was typed stays for the user to correct
            }
            this->m_rangeEdited = false;
            this->m_minEnd = this->m_maxEnd = RangeEnd::Untouched;
            this->showLutRange();   // the host moved the other end
            return;
        }
        this->showRangeProblem(
                mode == LutScale::Mode::Log && !(maxValue > 0.0)
                        ? u"A log scale needs a Max above zero."_s
                : bothSet ? u"Min and Max cross: Min must be below Max. Change one of them."_s
                          : u"Min must be below Max."_s);
        return;
    }
    this->clearRangeProblem();
    this->m_scaleMode = static_cast<LutScale::Mode>(std::clamp(ui->comboScale->currentIndex(), 0, 4));
    this->m_gamma = this->gammaSpin ? this->gammaSpin->value() : this->m_gamma;

    if (this->m_scaleMode == LutScale::Mode::Log) {
        // Dataset-aware positive floor (more accurate than a generic epsilon)
        // so the log range starts at the smallest real positive sample.
        const double positiveFloor = this->positiveFloor();
        if (positiveFloor > 0.0) {
            const double typedMin = minValue;
            maxValue = std::max(maxValue, positiveFloor);
            minValue = std::max(minValue, positiveFloor);
            // The Min the floor replaced comes back when the scale leaves Log.
            this->m_logFloor.applied(typedMin, minValue > typedMin
                                                       ? QString::number(minValue).toDouble()
                                                       : typedMin);
            // The fields show the range applied, not one the floor replaced
            // (the colour bars read the applied one).
            ui->lineMin->setText(QString::number(minValue));
            ui->lineMax->setText(QString::number(maxValue));
            this->updateReferenceLines();
        } else if (!(maxValue > 0.0)) {
            this->showRangeProblem(u"A log scale needs a Max above zero."_s);
            return;
        }
        // No positive sample here (a cube drawn only on the backend, with no
        // preview): the typed range, floored by LutScale as any log range.
    } else if (const auto back = this->m_logFloor.restore(minValue); back && *back < maxValue) {
        // Back from Log with the floor still in the field: the Min the view had.
        minValue = *back;
        ui->lineMin->setText(QString::number(minValue));
        this->updateReferenceLines();
    }

    // build() forces a fresh linear colormap fill before stretching, so repeated
    // Apply clicks (or a mode change without a colormap change) never compound.
    LutScale::build(this->lut, ui->comboLut->currentText().toStdString(), this->m_scaleMode,
                    minValue, maxValue, this->m_gamma);
    emit this->lutUpdated();
    this->m_rangeEdited = false;   // the host has read it
    this->m_minEnd = this->m_maxEnd = RangeEnd::Untouched;
}

void LUTCustomizerWidget::buttonClicked(QAbstractButton *btn)
{
    const auto role = ui->buttonBox->buttonRole(btn);
    if (role == QDialogButtonBox::ApplyRole) {
        this->updateLut();
    } else if (role == QDialogButtonBox::RejectRole) {
        // Close is the host's to answer: the dialog closes, the panel hides.
        emit this->closeRequested();
    }
}

void LUTCustomizerWidget::setPanelMode()
{
    this->setLiveApply();
    this->setWideLayout();
    auto *popOut = ui->buttonBox->addButton(u"Open in window"_s, QDialogButtonBox::ActionRole);
    popOut->setToolTip(u"Show the colour map editor in its own window instead of this panel"_s);
    QObject::connect(popOut, &QAbstractButton::clicked, this,
                     &LUTCustomizerWidget::popOutRequested);
}

void LUTCustomizerWidget::setLiveApply()
{
    if (this->m_live) {
        return;
    }
    this->m_live = true;
    // A live editor has nothing to apply; its Close stays (a panel is hidden
    // with it as well as with its toggle).
    if (auto *apply = ui->buttonBox->button(QDialogButtonBox::Apply)) {
        apply->setVisible(false);
    }
    // Every control that edits the stretch re-applies it as it is changed. The
    // fields wait for the edit to finish (a half-typed number is not a range);
    // a drag of a reference line applies on release, not on every pixel.
    const auto apply = [this]() {
        if (!this->m_initialising) {
            this->updateLut();
        }
    };
    QObject::connect(ui->comboLut, &QComboBox::activated, this, apply);
    QObject::connect(ui->comboScale, &SegmentedToggle::currentIndexChanged, this, apply);
    // A half-typed exponent ("2." on the way to "2.5") is not a value to apply:
    // the spin box reports on Enter, on leaving the field and on its arrows.
    this->gammaSpin->setKeyboardTracking(false);
    QObject::connect(this->gammaSpin, &QDoubleSpinBox::valueChanged, this, apply);
    QObject::connect(ui->lineMin, &QLineEdit::editingFinished, this, apply);
    QObject::connect(ui->lineMax, &QLineEdit::editingFinished, this, apply);
    QObject::connect(ui->btnResetMin, &QToolButton::clicked, this, apply);
    QObject::connect(ui->btnResetMax, &QToolButton::clicked, this, apply);
    QObject::connect(ui->plot, &QCustomPlot::mouseRelease, this, [this, apply]() {
        if (this->m_lineDragged) {
            this->m_lineDragged = false;
            apply();
        }
    });
}

void LUTCustomizerWidget::setWideLayout()
{
    // Plot beside the controls: a panel under the view is wide and short.
    if (auto *box = qobject_cast<QBoxLayout *>(this->layout())) {
        box->setDirection(QBoxLayout::LeftToRight);
        box->setStretch(0, 3);
        box->setStretch(1, 2);
    }
    ui->plot->setMinimumSize(QSize(240, 120));
    if (this->m_hint) {
        this->m_hint->setWordWrap(true);
    }
}
