#include "XyPlotWidget.h"

#include "qcustomplot/qcustomplot.h"

#include <QMouseEvent>
#include <QVBoxLayout>
#include <QWheelEvent>

using namespace Qt::StringLiterals;
namespace xy = visivo::xyplot;

namespace {

/// A legend entry that is not wider than it needs to be: the legend takes room from the
/// plot, so a long name is cut.
QString legendName(const QString &name)
{
    constexpr int kLongest = 38;
    return name.size() <= kLongest ? name : name.left(kLongest - 1) + QChar(0x2026);
}

void setScale(QCPAxis *axis, bool logarithmic)
{
    if (logarithmic) {
        axis->setScaleType(QCPAxis::stLogarithmic);
        axis->setTicker(QSharedPointer<QCPAxisTickerLog>::create());
        axis->setNumberFormat(u"eb"_s);
        axis->setNumberPrecision(0);
    } else {
        axis->setScaleType(QCPAxis::stLinear);
        axis->setTicker(QSharedPointer<QCPAxisTicker>::create());
        axis->setNumberFormat(u"gb"_s);
        axis->setNumberPrecision(6);
    }
}

}   // namespace

/// The colours of the curves, one after the other (twelve that tell apart; the black-hole
/// histories draw with the same list).
QColor XyPlotWidget::curveColour(int i)
{
    static const QColor palette[] = { QColor(u"#1f77b4"_s), QColor(u"#d62728"_s),
                                      QColor(u"#2ca02c"_s), QColor(u"#9467bd"_s),
                                      QColor(u"#ff7f0e"_s), QColor(u"#8c564b"_s),
                                      QColor(u"#e377c2"_s), QColor(u"#17becf"_s),
                                      QColor(u"#bcbd22"_s), QColor(u"#7f7f7f"_s),
                                      QColor(u"#393b79"_s), QColor(u"#843c39"_s) };
    return palette[i % 12];
}

XyPlotWidget::XyPlotWidget(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_plot = new QCustomPlot(this);
    m_plot->setMinimumHeight(220);
    m_plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    m_plot->axisRect()->setRangeDrag(Qt::Horizontal | Qt::Vertical);
    m_plot->axisRect()->setRangeZoom(Qt::Horizontal | Qt::Vertical);
    layout->addWidget(m_plot);

    // The legend in a column of its own to the right of the axes, so that it never covers
    // the curves, on screen and in the exported figure.
    auto *legendColumn = new QCPLayoutGrid;
    m_plot->plotLayout()->addElement(0, 1, legendColumn);
    legendColumn->setMargins(QMargins(6, 0, 4, 4));
    legendColumn->addElement(0, 0, m_plot->legend);
    legendColumn->addElement(1, 0, new QCPLayoutElement(m_plot));
    legendColumn->setRowStretchFactor(0, 0.001);
    m_plot->plotLayout()->setColumnStretchFactor(1, 0.001);
    m_plot->legend->setVisible(true);
    m_plot->legend->setBrush(Qt::NoBrush);
    m_plot->legend->setBorderPen(Qt::NoPen);
    QFont legendFont = font();
    legendFont.setPointSizeF(std::max(8.0, legendFont.pointSizeF() - 1.0));
    m_plot->legend->setFont(legendFont);

    QObject::connect(m_plot, &QCustomPlot::mouseWheel, this, [this]() { emit viewChangedByUser(); });
    QObject::connect(m_plot, &QCustomPlot::mouseMove, this, [this](QMouseEvent *event) {
        if (event->buttons() & Qt::LeftButton)
            emit viewChangedByUser();
    });
}

int XyPlotWidget::curveCount() const
{
    return m_plot->graphCount();
}

void XyPlotWidget::setStyle(xy::Style style)
{
    m_style = style;
    this->applyStyle();
    m_plot->replot();
}

void XyPlotWidget::applyStyle()
{
    for (int i = 0; i < m_plot->graphCount(); ++i) {
        QCPGraph *graph = m_plot->graph(i);
        const QColor colour = XyPlotWidget::curveColour(i);
        graph->setPen(QPen(colour, 1.6));
        graph->setLineStyle(m_style == xy::Style::Points ? QCPGraph::lsNone : QCPGraph::lsLine);
        graph->setScatterStyle(
                m_style == xy::Style::Line
                        ? QCPScatterStyle::ssNone
                        : QCPScatterStyle(QCPScatterStyle::ssDisc, colour,
                                          m_style == xy::Style::Points ? 5.0 : 4.0));
    }
}

void XyPlotWidget::setData(const QVector<xy::Series> &series, const xy::Axes &axes, bool rescaleNow)
{
    const bool scaleChanged = (m_plot->xAxis->scaleType() == QCPAxis::stLogarithmic) != axes.logX ||
            (m_plot->yAxis->scaleType() == QCPAxis::stLogarithmic) != axes.logY ||
            m_plot->xAxis->rangeReversed() != axes.reverseX;
    m_plot->clearGraphs();
    setScale(m_plot->xAxis, axes.logX);
    setScale(m_plot->yAxis, axes.logY);
    m_plot->xAxis->setRangeReversed(axes.reverseX);
    m_plot->xAxis->setLabel(axes.xLabel);
    m_plot->yAxis->setLabel(axes.yLabel);
    for (const xy::Series &s : series) {
        QCPGraph *graph = m_plot->addGraph();
        // Not "already sorted": redshift falls as the run goes on, and a log can be rewound.
        graph->setData(s.x, s.y, false);
        graph->setName(legendName(s.name));
    }
    this->applyStyle();
    if (rescaleNow || scaleChanged || m_plot->graphCount() == 0)
        this->rescale();
    else
        m_plot->replot();
}

void XyPlotWidget::rescale()
{
    if (m_plot->graphCount() > 0) {
        m_plot->rescaleAxes();
        // A little room round the curves.
        m_plot->xAxis->scaleRange(1.03);
        m_plot->yAxis->scaleRange(1.06);
    }
    m_plot->replot();
}

bool XyPlotWidget::savePng(const QString &path, int width, int height)
{
    return m_plot->savePng(path, width, height, 1.0, -1);
}

bool XyPlotWidget::savePdf(const QString &path, const QString &title)
{
    return m_plot->savePdf(path, 0, 0, QCP::epNoCosmetic, u"VisIVO Visual Analytics"_s, title);
}
