// The cube viewer's row of results (#948) — partial class of vtkWindowCube.
//
// The noise estimate and the numbers a Session Data row reopens used to open as free windows
// (ToolResultDialog placed as a side sheet). The image window already keeps such numbers as tabs
// of a row under its image (ResultPlotRow, #862); the cube uses the same row, so one widget and
// one logic path hold a tool's result in both viewers: one tab per product (a second run
// replaces it), a pop-out button, closing the tab frees the dialog.
//
// The row sits under the spectrum row, in a splitter of its own: ResultPlotRow wants an outer
// splitter with exactly the view and itself, and the spectrum row has its own height rules.

#include "vtkWindowCube.h"

#include "PixelHistogramWidget.h"
#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"

#include <vtkTrivialProducer.h>
#include <vtkImageData.h>

#include <QAction>
#include <QSplitter>
#include <QTimer>

using namespace Qt::StringLiterals;

void vtkWindowCube::buildResultRow(QSplitter *outer)
{
    if (m_resultRow || !outer)
        return;
    m_resultRow = new ResultPlotRow(outer, this);
    m_resultTabs.setRow(m_resultRow);
    // A region's statistics tab measured on an earlier channel is measured again once it is on
    // show; until then it says so.
    QObject::connect(m_resultRow, &ResultPlotRow::currentPlotChanged, this, [this](QWidget *tab) {
        if (tab && !m_regionStatsChannelNote.isEmpty())
            this->refreshChannelRegionStats(tab);
    });
    // What the Results menu opens besides the tabs that are open: as in the image window.
    m_resultRow->setOfferProvider([this]() { return this->resultOffers(); });
    // A result that opens or closes (its tab's X) changes the boxes of the product rows that
    // own results.
    QObject::connect(m_resultRow, &ResultPlotRow::countChanged, this,
                     [this](int) { this->refreshProductChecks(); });
}

void vtkWindowCube::addResultPlot(QWidget *result, const QString &title, const QString &key)
{
    if (!result)
        return;
    if (m_resultRow) {
        m_resultRow->addPlot(result, title, key);
        return;
    }
    result->setWindowTitle(title);
    result->show();
}

QWidget *vtkWindowCube::recordedResultTab(const QString &productId) const
{
    return m_resultRow ? m_resultRow->plotForKey(visivo::resultrow::resultKey(productId)) : nullptr;
}

void vtkWindowCube::closeRecordedResult(const QString &productId)
{
    if (m_resultRow)
        m_resultRow->closeKey(visivo::resultrow::resultKey(productId));
}

QList<visivo::resultrow::PlotOffer> vtkWindowCube::resultOffers()
{
    using visivo::resultrow::PlotOffer;
    QList<PlotOffer> offers;

    // The plots of the Tools menu, opened by the action the menu runs, so the two cannot
    // disagree about when a plot can be opened.
    auto *slice = vtkImageData::SafeDownCast(
            this->remoteSliceDisplaySource ? this->remoteSliceDisplaySource->GetOutputDataObject(0)
                                           : nullptr);
    vtkImageData *counted = this->histogramSource().image;   // the pane the histogram reads
    PlotOffer histogram;
    histogram.title = u"Pixel histogram"_s;
    histogram.openKey = u"histogram"_s;
    histogram.reason = visivo::resultrow::sliceHistogramReason(
            counted && counted->GetNumberOfPoints() > 0,
            ResultPlotRow::reasonOf(m_actSliceHistogram, u"not available now"_s));
    histogram.open = [this]() { this->showSliceHistogramPanel(); };
    offers << histogram;

    // The numbers of a region, for the slice or map on screen: Analyse Region, which also
    // keeps the region's spectrum. One tab per region, so the offer stays.
    PlotOffer stats;
    stats.title = u"Region statistics"_s;
    stats.openKey = u"result:"_s;
    stats.several = true;
    stats.reason = visivo::resultrow::regionStatsReason(
            this->m_regions.selected() != nullptr,
            ResultPlotRow::reasonOf(m_actAnalyseRegion, u"not available now"_s));
    stats.open = [this]() {
        if (m_actAnalyseRegion && m_actAnalyseRegion->isEnabled())
            m_actAnalyseRegion->trigger();
    };
    offers << stats;
    return offers;
}

void vtkWindowCube::scheduleChannelResults()
{
    // A scrub or a Play delivers a channel every few milliseconds, and the statistics read the
    // whole map for the noise: one pass once the channel rests.
    if (!m_channelResultsTimer) {
        m_channelResultsTimer = new QTimer(this);
        m_channelResultsTimer->setSingleShot(true);
        m_channelResultsTimer->setInterval(150);
        QObject::connect(m_channelResultsTimer, &QTimer::timeout, this, [this]() {
            this->syncSliceHistogram(/*resample=*/true);
            this->refreshChannelRegionStats();
        });
    }
    m_channelResultsTimer->start();
}
