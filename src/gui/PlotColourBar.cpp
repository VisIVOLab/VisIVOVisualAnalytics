#include "PlotColourBar.h"

#include "ColourBarLayout.h"
#include "VolumeColorbar.h"

#include <QImage>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPrintEngine>
#include <QPrinter>

#include <algorithm>
#include <cmath>

PlotColourBar::PlotColourBar(QCustomPlot *plot)
    : QObject(plot)
    , m_plot(plot)
{
    m_column = ColourBarColumn::wrap(plot);
    m_bar = new VolumeColorbar(m_column);
    m_bar->attachTo(m_column);   // follows the column's size as it fits the bar
    m_bar->hide();
    // The bar stands level with the axes, where the data is: once the plot has
    // laid itself out, and again whenever it does.
    QObject::connect(plot, &QCustomPlot::afterReplot, this, &PlotColourBar::levelWithAxes);
}

void PlotColourBar::follow(QCPColorMap *map)
{
    if (m_map)
        QObject::disconnect(m_map, nullptr, this, nullptr);
    m_map = map;
    if (map) {
        QObject::connect(map, &QCPColorMap::dataRangeChanged, this, &PlotColourBar::refresh);
        QObject::connect(map, &QCPColorMap::gradientChanged, this, &PlotColourBar::refresh);
        QObject::connect(map, &QCPColorMap::dataScaleTypeChanged, this, &PlotColourBar::refresh);
    }
    refresh();
}

void PlotColourBar::setTitle(const QString &title)
{
    m_title = title;
    if (m_bar)
        m_bar->setTitle(title);
}

void PlotColourBar::setBackground(const QColor &colour)
{
    if (m_column)
        m_column->setBackground(colour);
}

void PlotColourBar::refresh()
{
    if (!m_bar)
        return;
    if (!m_map) {
        m_bar->hide();
        return;
    }
    const QCPRange range = m_map->dataRange();
    const bool log = m_map->dataScaleType() == QCPAxis::stLogarithmic && range.lower > 0.0;
    QCPColorGradient gradient = m_map->gradient();
    VolumeColorbar::Look look;
    constexpr int kColours = 256;
    look.colours.reserve(kColours);
    for (int i = 0; i < kColours; ++i)
        look.colours << QColor::fromRgba(
                gradient.color(double(i) / (kColours - 1), QCPRange(0.0, 1.0)));
    // The bar is linear in the value (log in the log's), as the map's own scale
    // reads; the labels are the one notation of every bar.
    look.ticks = visivo::colourbar::scaleTicks([range, log](double u) {
        return log ? range.lower * std::pow(range.upper / range.lower, u)
                   : range.lower + (range.upper - range.lower) * u;
    });
    look.title = m_title;
    look.snug = true;   // beside a plot: no more room than its own text needs
    m_bar->setLook(look);
    m_bar->setVisible(m_shown);
}

void PlotColourBar::setShown(bool on)
{
    if (on == m_shown)
        return;
    m_shown = on;
    refresh();
}

ColourBarColumn::Snapshot PlotColourBar::strip(int *width) const
{
    // A bar off on screen is still the file's: shown for the reading, on no frame.
    const bool off = !m_shown && m_bar && m_map;
    if (off)
        m_bar->show();
    ColourBarColumn::Snapshot strip = m_column->snapshot();
    *width = strip.bars.isEmpty() ? 0 : m_column->reservedWidth();
    if (off)
        m_bar->hide();
    return strip;
}

void PlotColourBar::levelWithAxes()
{
    if (!m_plot || !m_column || !m_plot->axisRect())
        return;
    const QRect r = m_plot->axisRect()->rect();
    ColourBarColumn::setSpanOnAll(m_column, QPair<int, int>(r.top(), r.height()));
}

bool PlotColourBar::savePng(const QString &path, int width, int height, double scale, int quality,
                            int dpi)
{
    if (!m_plot)
        return false;
    int stripWidth = 0;
    ColourBarColumn::Snapshot strip = this->strip(&stripWidth);
    const int w = (width > 0 && height > 0) ? width : m_plot->width();
    const int h = (width > 0 && height > 0) ? height : m_plot->height();
    scale = std::max(0.1, scale);
    QImage image(QSize(int(std::lround((w + stripWidth) * scale)), int(std::lround(h * scale))),
                 QImage::Format_ARGB32_Premultiplied);
    image.fill(strip.background.isValid() ? strip.background : QColor(Qt::white));
    {
        QCPPainter painter(&image);
        painter.setMode(QCPPainter::pmNoCaching);
        painter.scale(scale, scale);
        m_plot->toPainter(&painter, w, h);
        // The plot has been laid out at this size: the bar stands level with its axes.
        const QRect axes = m_plot->axisRect() ? m_plot->axisRect()->rect() : QRect();
        strip.span = QPair<int, int>(axes.top(), axes.height());
        if (stripWidth > 0) {
            painter.translate(w, 0);
            ColourBarColumn::paint(painter, QSize(stripWidth, h), strip);
        }
    }
    if (dpi > 0) {
        const int dpm = int(std::lround(dpi / 0.0254));
        image.setDotsPerMeterX(dpm);
        image.setDotsPerMeterY(dpm);
    }
    return image.save(path, "PNG", quality);
}

bool PlotColourBar::savePdf(const QString &path, int width, int height, QCP::ExportPen pen,
                            const QString &creator, const QString &title)
{
    if (!m_plot)
        return false;
    int stripWidth = 0;
    ColourBarColumn::Snapshot strip = this->strip(&stripWidth);
    const int w = (width > 0 && height > 0) ? width : m_plot->width();
    const int h = (width > 0 && height > 0) ? height : m_plot->height();
    QPrinter printer(QPrinter::ScreenResolution);
    printer.setOutputFileName(path);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setColorMode(QPrinter::Color);
    printer.printEngine()->setProperty(QPrintEngine::PPK_Creator, creator);
    printer.printEngine()->setProperty(QPrintEngine::PPK_DocumentName, title);
    const QSize page(w + stripWidth, h);
    QPageLayout layout;
    layout.setMode(QPageLayout::FullPageMode);
    layout.setOrientation(QPageLayout::Portrait);
    layout.setMargins(QMarginsF(0, 0, 0, 0));
    layout.setPageSize(QPageSize(page, QPageSize::Point, QString(), QPageSize::ExactMatch));
    printer.setPageLayout(layout);
    QCPPainter painter;
    if (!painter.begin(&printer))
        return false;
    painter.setMode(QCPPainter::pmVectorized);
    painter.setMode(QCPPainter::pmNoCaching);
    painter.setMode(QCPPainter::pmNonCosmetic, pen == QCP::epNoCosmetic);
    painter.setWindow(QRect(QPoint(0, 0), page));
    if (strip.background.isValid() && strip.background != QColor(Qt::white) && stripWidth > 0)
        painter.fillRect(QRect(w, 0, stripWidth, h), strip.background);
    m_plot->toPainter(&painter, w, h);
    const QRect axes = m_plot->axisRect() ? m_plot->axisRect()->rect() : QRect();
    strip.span = QPair<int, int>(axes.top(), axes.height());
    if (stripWidth > 0) {
        painter.translate(w, 0);
        ColourBarColumn::paint(painter, QSize(stripWidth, h), strip);
    }
    painter.end();
    return true;
}
