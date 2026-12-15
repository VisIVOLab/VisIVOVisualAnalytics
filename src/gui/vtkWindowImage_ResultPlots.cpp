#include "vtkWindowImage.h"

#include "ImageLayerController.h"
#include "LayerListModel.h"
#include "PixelHistogramWidget.h"
#include "ProductOrigin.h"
#include "RegionTreeRows.h"
#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"
#include "ToolResultDialog.h"
#include "app/ProductRegistry.h"
#include "ui_vtkWindowImage.h"
#include "vtk/LutScale.h"

#include <vtkImageData.h>
#include <vtkLookupTable.h>

#include <QAction>
#include <QLineEdit>
#include <QSplitter>
#include <QStatusBar>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Qt::StringLiterals;

// ── Result plots (#862) ──────────────────────────────────────────────────────
// The tools of this window that draw a plot (row / column profile, profile along a path,
// extracted spectrum, pixel histogram, power spectrum) put it in the row under the image
// (ResultPlotRow), as the cube window puts its spectra in its spectrum row. Their code stays
// with the tool; this file is the row itself and the histogram.

void vtkWindowImage::buildPlotRow(QSplitter *outer)
{
    if (m_plotRow || !outer)
        return;
    m_plotRow = new ResultPlotRow(outer, this);
    m_plotRow->setOfferProvider([this]() { return this->plotOffers(); });
    // A plot that opens or closes (its tab's X, a pop-out closed) changes the
    // boxes of the product rows that own plots (#883).
    QObject::connect(m_plotRow, &ResultPlotRow::countChanged, this,
                     [this](int) { this->refreshProductChecks(); });
}

QList<visivo::resultrow::PlotOffer> vtkWindowImage::plotOffers()
{
    using visivo::resultrow::PlotOffer;
    const bool haveImage = this->layers && this->layers->rowCount() > 0;
    const QString noImage = u"no image"_s;
    QList<PlotOffer> offers;

    // The tools of the Tools menu that draw a plot: arming one is how its plot opens, so the
    // menu runs the same action and the two cannot disagree.
    PlotOffer histogram;
    histogram.title = u"Pixel histogram"_s;
    histogram.openKey = u"histogram"_s;
    histogram.reason = haveImage ? QString() : noImage;
    histogram.open = [this]() { this->showHistogramPanel(); };
    offers << histogram;

    PlotOffer profile;
    profile.title = u"Row / column profile"_s;
    profile.openKey = u"probe-profile"_s;
    profile.reason = !haveImage ? noImage
            : ResultPlotRow::reasonOf(ui->actionProfile, u"not for this image"_s);
    // Closing the plot's tab switches the probe off, so it is never on without its plot.
    profile.open = [this]() { ui->actionProfile->setChecked(true); };
    offers << profile;

    if (m_actPathProfile) {
        PlotOffer path;
        path.title = u"Profile along a path"_s;
        path.openKey = u"path-profile:"_s;
        path.several = true;   // one plot per path
        path.reason = !haveImage ? noImage
                : ResultPlotRow::reasonOf(m_actPathProfile, u"not available now"_s);
        path.open = [this]() {
            if (m_actPathProfile->isChecked())
                this->refreshToolSettingsPanel(/*reveal=*/true);
            else
                m_actPathProfile->setChecked(true);
            this->statusBar()->showMessage(
                    u"Profile: draw a line, or click the vertices of a polyline, on the image."_s, 6000);
        };
        offers << path;
    }

    if (m_actAngularPower) {
        PlotOffer power;
        power.title = u"Angular power spectrum"_s;
        power.openKey = u"power-spectrum:"_s;
        power.several = true;   // each run is a product of its own
        power.reason = !haveImage ? noImage
                : ResultPlotRow::reasonOf(m_actAngularPower, u"not available now"_s);
        power.open = [this]() {
            if (m_actAngularPower->isChecked())
                this->refreshToolSettingsPanel(/*reveal=*/true);
            else
                m_actAngularPower->setChecked(true);
            this->statusBar()->showMessage(
                    u"Angular power spectrum: set the bins in the Inspector and press Run."_s, 6000);
        };
        offers << power;
    }

    // A dynamic spectrum (time x frequency) has two plots of its own.
    if (m_dynamicSpectrumMode) {
        PlotOffer spectrum;
        spectrum.title = u"Extracted spectrum"_s;
        spectrum.openKey = u"spectrum:"_s;
        spectrum.several = true;
        spectrum.reason = haveImage ? QString() : noImage;
        spectrum.open = [this]() { this->extractSpectrum2D(); };
        offers << spectrum;

        PlotOffer pulse;
        pulse.title = u"Pulse profile"_s;
        pulse.openKey = u"pulse-profile"_s;
        const auto *period = this->findChild<QLineEdit *>(u"dynspecPeriodEdit"_s);
        pulse.reason = !haveImage ? noImage
                : (period && period->text().toDouble() > 0.0 ? QString() : u"set a period first"_s);
        pulse.open = [this]() { this->runDynspecPulseProfile(); };
        offers << pulse;
    }
    return offers;
}

void vtkWindowImage::addResultPlot(QWidget *plot, const QString &title, const QString &key)
{
    if (!plot)
        return;
    if (m_plotRow) {
        m_plotRow->addPlot(plot, title, key);
        return;
    }
    plot->setWindowTitle(title);
    plot->show();
}

void vtkWindowImage::showRegionStatistics(int regionId, const QString &title,
                                          const QVariantMap &record)
{
    // The same result window the other tools show, as a page of the row (it drops its Close
    // button and its side-sheet placement when hosted).
    auto *dialog = new ToolResultDialog(this);
    dialog->applyRecord(record);
    this->addResultPlot(dialog, title, visivo::resultrow::regionStatisticsKey(regionId));
    this->refreshRegionStatisticsTabs();   // a measurement of an earlier shape is marked at once
}

void vtkWindowImage::refreshRegionStatisticsTabs()
{
    if (!m_plotRow)
        return;
    for (const QString &key : m_plotRow->openKeys()) {
        const int id = visivo::resultrow::regionIdOfStatisticsKey(key);
        const visivo::regions::Region *now = id >= 0 ? this->m_regions.find(id) : nullptr;
        QWidget *tab = now ? m_plotRow->plotForKey(key) : nullptr;
        if (!tab)
            continue;   // a deleted region's tab goes with its product
        m_plotRow->setPlotTitle(tab, u"%1 stats"_s.arg(now->name));
        const AnalysisProduct p = ProductRegistry::instance().product(
                this->scopedProductId(u"region-%1"_s.arg(id)));
        const bool stale = !p.productId.isEmpty()
                && visivo::regions::geometryChangedSince(*now, visivo::originListRegion(p.origin));
        if (auto *dialog = qobject_cast<ToolResultDialog *>(tab))
            dialog->setStaleNote(stale ? u"The region was moved or resized after this measurement: "
                                         u"these numbers are of the earlier shape. Analyse it again."_s
                                       : QString());
    }
}

// ── Pixel histogram ──────────────────────────────────────────────────────────

namespace {

/// The finite values of the displayed image, sorted: every pixel up to about half a million,
/// a regular sub-sample beyond.
std::vector<double> sampleValues(vtkImageData *imageData)
{
    std::vector<double> values;
    if (!imageData)
        return values;
    int extent[6];
    imageData->GetExtent(extent);
    const int width = extent[1] - extent[0] + 1;
    const int height = extent[3] - extent[2] + 1;
    if (width <= 0 || height <= 0)
        return values;
    const qint64 pixels = static_cast<qint64>(width) * height;
    const int stride = std::max(1, static_cast<int>(std::sqrt(static_cast<double>(pixels) / 500000.0)));
    values.reserve(static_cast<std::size_t>(pixels / std::max(1, stride * stride)));
    for (int y = extent[2]; y <= extent[3]; y += stride) {
        for (int x = extent[0]; x <= extent[1]; x += stride) {
            const double v = imageData->GetScalarComponentAsDouble(x, y, 0, 0);
            if (std::isfinite(v))
                values.push_back(v);
        }
    }
    std::sort(values.begin(), values.end());
    return values;
}

}   // namespace

int vtkWindowImage::histogramLayer() const
{
    if (!this->layers)
        return -1;
    // The layer the colour bar and the settings are on: the histogram follows it.
    const int active = this->layerController ? this->layerController->activeLayer() : -1;
    return active >= 0 && active < this->layers->rowCount() ? active : this->layers->getMasterIndex();
}

void vtkWindowImage::showHistogramPanel()
{
    if (m_histogramWindow && m_plotRow && m_plotRow->contains(m_histogramWindow)) {
        m_plotRow->raisePlot(m_histogramWindow);
        return;
    }
    if (!this->layers)
        return;
    const int layer = this->histogramLayer();
    std::vector<double> values = sampleValues(this->layers->getImageData(layer));
    if (values.empty()) {
        this->statusBar()->showMessage(u"Pixel Histogram: the image has no finite pixels."_s, 5000);
        return;
    }
    if (!(values.back() > values.front())) {
        this->statusBar()->showMessage(u"Pixel Histogram: every pixel has the same value."_s, 5000);
        return;
    }
    // The colour range as it is, or the data's when the image has none yet.
    auto *lut = this->layers->getLookupTable(layer);
    const double *range = lut ? lut->GetTableRange() : nullptr;
    const double low = range && range[1] > range[0] ? range[0] : values.front();
    const double high = range && range[1] > range[0] ? range[1] : values.back();
    // The pixels are in the unit the window shows (#856): the axis says which.
    auto *panel = new PixelHistogramWidget(std::move(values), this->layerValueUnit(layer), low, high);
    m_histogramLayer = layer;
    // The markers are the colour range: it follows them while they move.
    QObject::connect(panel, &PixelHistogramWidget::rangeEdited, this,
                     [this](double lo, double hi, bool finished) {
        if (!this->layers || !(hi > lo) || !m_histogramWindow)
            return;
        const int index = m_histogramLayer;
        if (index < 0 || index >= this->layers->rowCount())
            return;
        auto *table = this->layers->getLookupTable(index);
        if (!table)
            return;
        // Through LutScale: dragging across zero on a log stretch would otherwise hand VTK a
        // range it rejects (it floors the low end).
        LutScale::setRange(table, this->layers->scaleMode(index), lo, hi);
        table->Build();
        const double *now = table->GetTableRange();
        m_histogramWindow->setApplied(now[0], now[1]);
        if (finished)
            this->markDisplayStateAdjusted("histogram drag");
        this->vtkRender();
    });
    m_histogramWindow = panel;
    panel->setApplied(low, high);
    this->addResultPlot(panel, u"Pixel histogram"_s, u"histogram"_s);
}

void vtkWindowImage::fillHistogram(PixelHistogramWidget *panel, bool keepMarkers)
{
    if (!panel || !this->layers)
        return;
    const int layer = this->histogramLayer();
    std::vector<double> values = sampleValues(this->layers->getImageData(layer));
    if (values.size() < 2 || !(values.back() > values.front())) {
        // A constant or all-NaN layer has no histogram: the panel must not keep the previous
        // layer's, whose markers would then edit this layer's range (#920).
        panel->setSample({}, this->layerValueUnit(layer), 0.0, 0.0);
        m_histogramLayer = -1;
        return;
    }
    auto *lut = this->layers->getLookupTable(layer);
    const double *range = lut ? lut->GetTableRange() : nullptr;
    double low = keepMarkers ? panel->low() : values.front();
    double high = keepMarkers ? panel->high() : values.back();
    if (!keepMarkers && range && range[1] > range[0]) {
        low = range[0];
        high = range[1];
    }
    m_histogramLayer = layer;
    panel->setSample(std::move(values), this->layerValueUnit(layer), low, high);
    panel->setApplied(low, high);
}

void vtkWindowImage::syncHistogramPanel(bool resample)
{
    if (!m_histogramWindow || !this->layers)
        return;
    const int layer = this->histogramLayer();
    // Another layer is on: count its pixels and show its colour range.
    if (resample || layer != m_histogramLayer) {
        this->fillHistogram(m_histogramWindow, /*keepMarkers=*/false);
        return;
    }
    auto *lut = this->layers->getLookupTable(layer);
    const double *range = lut ? lut->GetTableRange() : nullptr;
    if (!range || !(range[1] > range[0]))
        return;
    // A logarithmic stretch floors a low end at or below zero: the map then differs from the
    // markers the user set, and the markers stay where they were put. Only a range changed
    // elsewhere (the colour-map editor) moves them.
    const auto expected = LutScale::rangeFor(this->layers->scaleMode(layer), m_histogramWindow->low(),
                                             m_histogramWindow->high());
    if (!LutScale::sameRange(range, expected))
        m_histogramWindow->setMarkers(range[0], range[1]);
    m_histogramWindow->setApplied(range[0], range[1]);
}
