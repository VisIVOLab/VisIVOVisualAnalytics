#include "vtkWindowImage.h"

#include "ImageLayerController.h"
#include "LayerListModel.h"
#include "PixelHistogramWidget.h"
#include "ResultPlotRow.h"
#include "ui_vtkWindowImage.h"
#include "vtk/LutScale.h"

#include <vtkImageData.h>
#include <vtkLookupTable.h>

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

void vtkWindowImage::showHistogramPanel()
{
    if (m_histogramWindow && m_plotRow && m_plotRow->contains(m_histogramWindow)) {
        m_plotRow->raisePlot(m_histogramWindow);
        return;
    }
    if (!this->layers)
        return;
    const int master = this->layers->getMasterIndex();
    std::vector<double> values = sampleValues(this->layers->getImageData(master));
    if (values.empty()) {
        this->statusBar()->showMessage(u"Pixel Histogram: the image has no finite pixels."_s, 5000);
        return;
    }
    if (!(values.back() > values.front())) {
        this->statusBar()->showMessage(u"Pixel Histogram: every pixel has the same value."_s, 5000);
        return;
    }
    // The colour range as it is, or the data's when the image has none yet.
    auto *lut = this->layers->getLookupTable(master);
    const double *range = lut ? lut->GetTableRange() : nullptr;
    const double low = range && range[1] > range[0] ? range[0] : values.front();
    const double high = range && range[1] > range[0] ? range[1] : values.back();
    // The pixels are in the unit the window shows (#856): the axis says which.
    auto *panel = new PixelHistogramWidget(std::move(values), this->shownBunit(), low, high);
    // The markers are the colour range: it follows them while they move.
    QObject::connect(panel, &PixelHistogramWidget::rangeEdited, this,
                     [this](double lo, double hi, bool finished) {
        if (!this->layers || !(hi > lo))
            return;
        const int index = this->layers->getMasterIndex();
        auto *table = this->layers->getLookupTable(index);
        if (!table)
            return;
        // Through LutScale: dragging across zero on a log stretch would otherwise hand VTK a
        // range it rejects.
        LutScale::setRange(table, this->layers->scaleMode(index), lo, hi);
        table->Build();
        if (finished)
            this->markDisplayStateAdjusted("histogram drag");
        this->vtkRender();
    });
    m_histogramWindow = panel;
    this->addResultPlot(panel, u"Pixel histogram"_s, u"histogram"_s);
}

void vtkWindowImage::fillHistogram(PixelHistogramWidget *panel, bool keepMarkers)
{
    if (!panel || !this->layers)
        return;
    const int master = this->layers->getMasterIndex();
    std::vector<double> values = sampleValues(this->layers->getImageData(master));
    if (values.size() < 2 || !(values.back() > values.front()))
        return;
    auto *lut = this->layers->getLookupTable(master);
    const double *range = lut ? lut->GetTableRange() : nullptr;
    double low = keepMarkers ? panel->low() : values.front();
    double high = keepMarkers ? panel->high() : values.back();
    if (!keepMarkers && range && range[1] > range[0]) {
        low = range[0];
        high = range[1];
    }
    panel->setSample(std::move(values), this->shownBunit(), low, high);
}

void vtkWindowImage::syncHistogramPanel(bool resample)
{
    if (!m_histogramWindow || !this->layers)
        return;
    if (resample) {
        this->fillHistogram(m_histogramWindow, /*keepMarkers=*/false);
        return;
    }
    auto *lut = this->layers->getLookupTable(this->layers->getMasterIndex());
    const double *range = lut ? lut->GetTableRange() : nullptr;
    if (range && range[1] > range[0])
        m_histogramWindow->setMarkers(range[0], range[1]);
}
