#include "PixelHistogramWidget.h"

#include "qcustomplot.h"
#include "theme/VisivoTheme.h"

#include <vtkImageData.h>

#include <QCheckBox>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QSharedPointer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace hist = visivo::histogram;

namespace {
constexpr int kBins = 256;
constexpr qint64 kThrottleMs = 40;
const QColor kLowColour(220, 50, 50);
const QColor kHighColour(50, 180, 50);

QCPItemLine *makeMarkerLine(QCustomPlot *plot, const QColor &colour)
{
    auto *line = new QCPItemLine(plot);
    line->setPen(QPen(colour, 2, Qt::DashLine));
    // Across the whole plot whatever the y scale (log counts have no zero to start from): x
    // is a value, y a share of the plot's height.
    for (QCPItemPosition *p : { line->start, line->end }) {
        p->setTypeX(QCPItemPosition::ptPlotCoords);
        p->setTypeY(QCPItemPosition::ptAxisRectRatio);
        p->setAxes(plot->xAxis, plot->yAxis);
        p->setAxisRect(plot->axisRect());
    }
    return line;
}

QCPItemText *makeMarkerLabel(QCustomPlot *plot, const QColor &colour)
{
    auto *label = new QCPItemText(plot);
    label->position->setTypeX(QCPItemPosition::ptPlotCoords);
    label->position->setTypeY(QCPItemPosition::ptAxisRectRatio);
    label->position->setAxes(plot->xAxis, plot->yAxis);
    label->position->setAxisRect(plot->axisRect());
    label->setColor(colour);
    label->setPadding(QMargins(4, 2, 4, 2));
    return label;
}
}   // namespace

PixelHistogramWidget::PixelHistogramWidget(std::vector<double> sorted, const QString &unit,
                                           double low, double high, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(6);

    m_info = new QLabel(this);
    m_info->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    m_info->hide();
    layout->addWidget(m_info);

    m_plot = new QCustomPlot(this);
    // The plot takes the room, the controls what they need.
    m_plot->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_plot->setMinimumHeight(90);
    layout->addWidget(m_plot, 1);

    m_bars = new QCPBars(m_plot->xAxis, m_plot->yAxis);
    m_bars->setPen(QPen(QColor(70, 130, 180)));
    m_bars->setBrush(QColor(70, 130, 180, 120));
    m_plot->yAxis->setLabel(u"Count"_s);

    // It should look like the rest of the application, not like a white sheet.
    const QColor ink = QColor(QString::fromLatin1(VisivoTheme::kOnSurface()));
    const QColor muted = QColor(QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()));
    const QColor panel = QColor(QString::fromLatin1(VisivoTheme::kSurface()));
    m_plot->setBackground(QBrush(panel));
    for (QCPAxis *axis : { m_plot->xAxis, m_plot->yAxis, m_plot->xAxis2, m_plot->yAxis2 }) {
        axis->setBasePen(QPen(muted));
        axis->setTickPen(QPen(muted));
        axis->setSubTickPen(QPen(muted));
        axis->setTickLabelColor(ink);
        axis->setLabelColor(ink);
        axis->grid()->setPen(QPen(QColor(muted.red(), muted.green(), muted.blue(), 60), 1,
                                  Qt::DotLine));
    }
    m_plot->axisRect()->setBackground(QBrush(panel));

    m_lowLine = makeMarkerLine(m_plot, kLowColour);
    m_highLine = makeMarkerLine(m_plot, kHighColour);
    m_lowApplied = makeMarkerLine(m_plot, kLowColour);
    m_highApplied = makeMarkerLine(m_plot, kHighColour);
    for (QCPItemLine *line : { m_lowApplied.data(), m_highApplied.data() }) {
        QPen pen = line->pen();
        pen.setStyle(Qt::DotLine);
        pen.setWidth(1);
        line->setPen(pen);
        line->setVisible(false);
    }
    m_lowLabel = makeMarkerLabel(m_plot, kLowColour);
    m_highLabel = makeMarkerLabel(m_plot, kHighColour);

    auto *controls = new QWidget(this);
    auto *cl = new QHBoxLayout(controls);
    cl->setContentsMargins(4, 0, 4, 0);
    m_robust = new QCheckBox(u"Clip to 0.5–99.5 %"_s, controls);
    m_robust->setToolTip(u"Bin over the robust range instead of the full min..max, so a few "
                         u"bright pixels do not flatten the histogram. The view widens to keep both "
                         u"markers on the plot."_s);
    m_log = new QCheckBox(u"Log counts"_s, controls);
    m_log->setChecked(true);
    m_rangeLabel = new QLabel(controls);
    cl->addWidget(m_robust);
    cl->addWidget(m_log);
    cl->addStretch(1);
    cl->addWidget(m_rangeLabel);
    layout->addWidget(controls, 0);

    QObject::connect(m_robust, &QCheckBox::toggled, this, [this](bool) { this->rebin(); });
    QObject::connect(m_log, &QCheckBox::toggled, this, [this](bool) { this->rebin(); });

    // Press on a marker to take it; drag; the colour range follows.
    QObject::connect(m_plot, &QCustomPlot::mousePress, this, [this](QMouseEvent *event) {
        if (event->button() != Qt::LeftButton || !sampleUsable()
            || !m_plot->axisRect()->rect().contains(event->pos()))
            return;
        m_moved = false;
        m_pressPx = event->pos().x();
        m_pastThreshold = false;
        const QCPRange axis = m_plot->xAxis->range();
        // Where the markers are drawn: one the clip leaves out stands at the edge (#948).
        m_dragging = hist::markerAt(m_plot->xAxis->pixelToCoord(event->pos().x()),
                                    hist::shownMarker(m_range.low, axis.lower, axis.upper),
                                    hist::shownMarker(m_range.high, axis.lower, axis.upper),
                                    hist::pickTolerance(axis.size()));
    });
    QObject::connect(m_plot, &QCustomPlot::mouseMove, this, [this](QMouseEvent *event) {
        if (!sampleUsable())
            return;
        const double x = m_plot->xAxis->pixelToCoord(event->pos().x());
        if (m_dragging == hist::Marker::None) {
            // Say a marker can be taken.
            const QCPRange axis = m_plot->xAxis->range();
            const bool over = m_plot->axisRect()->rect().contains(event->pos())
                    && hist::markerAt(x, hist::shownMarker(m_range.low, axis.lower, axis.upper),
                                      hist::shownMarker(m_range.high, axis.lower, axis.upper),
                                      hist::pickTolerance(axis.size()))
                            != hist::Marker::None;
            m_plot->setCursor(over ? Qt::SplitHCursor : Qt::ArrowCursor);
            return;
        }
        // A press with a little jitter takes nothing along: the marker moves after a few pixels.
        if (!m_pastThreshold) {
            if (std::abs(event->pos().x() - m_pressPx) < hist::kDragStartPx)
                return;
            m_pastThreshold = true;
        }
        const hist::Range before = m_range;
        // Inside what is on screen: a marker pulled past the clipped view could not be taken
        // again. (Untick the clip to reach the full range.) A marker the clip leaves out, drawn
        // at the edge, moves only once the pointer is inside the view.
        m_range = hist::draggedRangeInView(m_dragging, x, m_range, m_bins.vmin, m_bins.vmax,
                                           hist::minMarkerGap(m_dataMin, m_dataMax),
                                           m_plot->xAxis->range().lower, m_plot->xAxis->range().upper);
        m_moved = m_moved || m_range.low != before.low || m_range.high != before.high;
        this->placeMarkers();
        m_plot->replot(QCustomPlot::rpQueuedReplot);
        this->emitRange(false);
    });
    QObject::connect(m_plot, &QCustomPlot::mouseRelease, this, [this](QMouseEvent *) {
        if (m_dragging == hist::Marker::None)
            return;
        m_dragging = hist::Marker::None;
        // A press and release on a marker that did not move changes nothing.
        if (m_moved)
            this->emitRange(true);
        m_moved = false;
    });

    // The range the colour map has: the robust range is the starting view unless a marker
    // would sit outside it (there would be nothing on screen to drag).
    m_range = { low, high };
    this->setSample(std::move(sorted), unit, low, high);
}

bool PixelHistogramWidget::sampleUsable() const
{
    return m_dataMax > m_dataMin && !m_bins.counts.isEmpty();
}

void PixelHistogramWidget::setSample(std::vector<double> sorted, const QString &unit, double low,
                                     double high)
{
    m_values = std::move(sorted);   // the old sample is freed here
    m_unit = unit;
    m_dragging = hist::Marker::None;
    if (m_values.size() < 2 || !(m_values.back() > m_values.front())) {
        m_dataMin = m_dataMax = 0.0;
        m_bins = {};
        m_bars->data()->clear();
        // No sample, no range: the markers and the data range of the layer before go too (#920).
        m_rangeLabel->setText(u"no finite range"_s);
        m_plot->xAxis->setLabel(hist::axisTitle(m_unit));   // nor the unit of the one before
        this->placeMarkers();
        m_plot->replot();
        return;
    }
    m_dataMin = m_values.front();
    m_dataMax = m_values.back();
    m_robustMin = hist::percentile(m_values, 0.005);
    m_robustMax = hist::percentile(m_values, 0.995);
    m_robustUsable = m_robustMax > m_robustMin;
    m_range = { low, high };
    // The markers must be reachable: either outside the robust range, start on the full one.
    const bool inside = low >= m_robustMin && high <= m_robustMax;
    {
        const QSignalBlocker block(m_robust);
        m_robust->setEnabled(m_robustUsable);
        m_robust->setChecked(m_robustUsable && inside);
    }
    m_rangeLabel->setText(u"data %1 … %2"_s.arg(m_dataMin, 0, 'g', 4).arg(m_dataMax, 0, 'g', 4));
    this->rebin();
}

void PixelHistogramWidget::setMarkers(double low, double high)
{
    if (dragging() || !(high > low))
        return;
    m_range = { low, high };
    // A range outside the clipped view would leave the markers off the plot with nothing to
    // grab: widen the view to hold them (the clip keeps dropping the far outliers).
    if (m_robust->isChecked() && m_robustUsable) {
        // Rebin when the view must widen to hold them, or may narrow back to the clip.
        const hist::Range span = hist::binningRange(true, m_robustMin, m_robustMax, m_dataMin,
                                                    m_dataMax, m_range);
        if (span.low != m_bins.vmin || span.high != m_bins.vmax) {
            this->rebin();
            return;
        }
    }
    this->placeMarkers();
    m_plot->replot();
}

void PixelHistogramWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_plot && sampleUsable())
        QTimer::singleShot(0, this, [this]() {
            if (m_plot) {
                this->placeMarkers();
                m_plot->replot();
            }
        });
}

void PixelHistogramWidget::setApplied(double low, double high)
{
    m_applied = { low, high };
    m_hasApplied = std::isfinite(low) && std::isfinite(high);
    this->placeMarkers();
    m_plot->replot(QCustomPlot::rpQueuedReplot);
}

void PixelHistogramWidget::setInfoText(const QString &text)
{
    m_info->setText(text);
    m_info->setVisible(!text.isEmpty());
}

void PixelHistogramWidget::rebin()
{
    if (m_values.empty() || !(m_dataMax > m_dataMin))
        return;
    const bool robust = m_robust->isChecked() && m_robustUsable;
    // With the clip on, the markers stay on the plot: the view is widened to hold them (#948).
    const hist::Range span = hist::binningRange(robust, m_robustMin, m_robustMax, m_dataMin,
                                                m_dataMax, m_range);
    m_bins = hist::binValues(m_values, span.low, span.high, kBins);
    m_bars->setWidth(m_bins.binWidth * 0.92);
    m_bars->setData(m_bins.centers, m_bins.counts);
    m_plot->xAxis->setLabel(hist::axisTitle(m_unit));
    m_plot->xAxis->setRange(m_bins.vmin, m_bins.vmax);
    const double top = m_bins.maxCount();
    if (m_log->isChecked()) {
        m_plot->yAxis->setScaleType(QCPAxis::stLogarithmic);
        m_plot->yAxis->setTicker(QSharedPointer<QCPAxisTicker>(new QCPAxisTickerLog));
        m_plot->yAxis->setRange(0.5, top * 1.6);
    } else {
        m_plot->yAxis->setScaleType(QCPAxis::stLinear);
        m_plot->yAxis->setTicker(QSharedPointer<QCPAxisTicker>(new QCPAxisTicker));
        m_plot->yAxis->setRange(0, top * 1.05);
    }
    this->placeMarkers();
    m_plot->replot();
}

void PixelHistogramWidget::placeMarkers()
{
    // Nothing to mark on a sample with no range: the lines and their texts are hidden.
    const bool usable = sampleUsable();
    for (QCPItemLine *line : { m_lowLine.data(), m_highLine.data() })
        line->setVisible(usable);
    for (QCPItemText *label : { m_lowLabel.data(), m_highLabel.data() })
        label->setVisible(usable);
    if (!usable) {
        m_lowApplied->setVisible(false);
        m_highApplied->setVisible(false);
        return;
    }
    const QCPRange axis = m_plot->xAxis->range();
    // Where the colour map differs from the marker, the map's own end is shown too.
    const double tol = hist::minMarkerGap(m_dataMin, m_dataMax);
    const auto text = [&](hist::Marker which, double marker, double applied) {
        QString t = hist::markerLabel(which, marker);
        if (m_hasApplied && std::fabs(applied - marker) > tol)
            t += QStringLiteral("  (colour map from %1)").arg(applied, 0, 'g', 5);
        return t;
    };
    const QString lowText = text(hist::Marker::Low, m_range.low, m_applied.low);
    const QString highText = text(hist::Marker::High, m_range.high, m_applied.high);
    // The room each text takes along the axis, and one row's height as a share of the plot:
    // labels that would meet go on two rows.
    const QFontMetricsF fm(m_lowLabel->font());
    const double plotWidth = std::max(1.0, double(m_plot->axisRect()->width()));
    const double plotHeight = std::max(1.0, double(m_plot->axisRect()->height()));
    const double perPixel = axis.size() / plotWidth;
    const double pad = 12.0;   // the label's own padding and a gap
    const double lowWidth = (fm.horizontalAdvance(lowText) + pad) * perPixel;
    const double highWidth = (fm.horizontalAdvance(highText) + pad) * perPixel;
    const double rowStep = (fm.height() + 6.0) / plotHeight;
    // A marker the clip leaves out stands at the edge of the plot, with its real value in the label.
    const double lowAt = hist::shownMarker(m_range.low, axis.lower, axis.upper);
    const double highAt = hist::shownMarker(m_range.high, axis.lower, axis.upper);
    const auto rows = hist::labelRows(lowAt, highAt, lowWidth, highWidth, axis.lower, axis.upper);
    const auto place = [&](QCPItemLine *line, QCPItemText *label, const QString &t, double x,
                           int row) {
        line->start->setCoords(x, 1.0);   // bottom of the plot
        line->end->setCoords(x, 0.0);     // top
        label->position->setCoords(x, 0.01 + rowStep * row);
        label->setText(t);
        // The label starts at its line and runs inward, so no edge cuts it.
        const bool right = hist::labelSide(x, axis.lower, axis.upper) == hist::LabelSide::RunsRight;
        label->setPositionAlignment(Qt::AlignTop | (right ? Qt::AlignLeft : Qt::AlignRight));
    };
    place(m_lowLine, m_lowLabel, lowText, lowAt, rows.first);
    place(m_highLine, m_highLabel, highText, highAt, rows.second);
    const auto showApplied = [&](QCPItemLine *line, double marker, double applied) {
        const bool differs = m_hasApplied && std::fabs(applied - marker) > tol;
        line->setVisible(differs);
        if (!differs)
            return;
        const double at = hist::shownMarker(applied, axis.lower, axis.upper);
        line->start->setCoords(at, 1.0);
        line->end->setCoords(at, 0.0);
    };
    showApplied(m_lowApplied, m_range.low, m_applied.low);
    showApplied(m_highApplied, m_range.high, m_applied.high);
}

void PixelHistogramWidget::emitRange(bool finished)
{
    if (!finished && m_throttle.isValid() && m_throttle.elapsed() < kThrottleMs)
        return;
    m_throttle.restart();
    if (m_range.low == m_lastEmitted.low && m_range.high == m_lastEmitted.high && !finished)
        return;
    m_lastEmitted = m_range;
    emit rangeEdited(m_range.low, m_range.high, finished);
}

std::vector<double> PixelHistogramWidget::sampleOf(vtkImageData *image, int *stride)
{
    std::vector<double> values;
    if (stride)
        *stride = 1;
    if (!image)
        return values;
    int extent[6];
    image->GetExtent(extent);
    const int width = extent[1] - extent[0] + 1;
    const int height = extent[3] - extent[2] + 1;
    if (width <= 0 || height <= 0)
        return values;
    const qint64 pixels = static_cast<qint64>(width) * height;
    const int step = std::max(1, static_cast<int>(std::sqrt(static_cast<double>(pixels) / 500000.0)));
    if (stride)
        *stride = step;
    values.reserve(static_cast<std::size_t>(pixels / std::max(1, step * step)));
    for (int y = extent[2]; y <= extent[3]; y += step) {
        for (int x = extent[0]; x <= extent[1]; x += step) {
            const double v = image->GetScalarComponentAsDouble(x, y, 0, 0);
            if (std::isfinite(v))
                values.push_back(v);
        }
    }
    std::sort(values.begin(), values.end());
    return values;
}
