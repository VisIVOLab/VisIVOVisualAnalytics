#include "VolumeColorbar.h"

#include <QEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include "ColourBarColumn.h"
#include "ColourBarLayout.h"

#include <algorithm>
#include <cmath>

namespace {
using visivo::colourbar::kPad;
using visivo::colourbar::kSwatchWidth;
using visivo::colourbar::kTickLength;
constexpr int kMargin = visivo::colourbar::kColumnMargin;   // from the host's right edge
constexpr int kTop = 44;        // clear of a view's header controls, when it floats
}

VolumeColorbar::VolumeColorbar(QWidget *parent)
    : QWidget(parent)
{
    static quint64 made = 0;
    m_serial = ++made;
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_TranslucentBackground);
    setFont(barFont());   // for a style sheet that leaves it alone; drawing uses barFont() itself
}

QFont VolumeColorbar::barFont()
{
    // The application's own face (Lato, bundled) at the size its style sheet gives
    // the views' text; a pixel size, so a picture saved at another scale draws the
    // same letters the screen does.
    QFont f(QStringLiteral("Lato"));
    f.setStyleHint(QFont::SansSerif);
    f.setPixelSize(13);
    return f;
}

void VolumeColorbar::attachTo(QWidget *host)
{
    if (!host)
        return;
    if (host == parentWidget()) {
        // Made as the host's child: it follows the host's size from now on.
        host->installEventFilter(this);
        reposition();
        return;
    }
    if (QWidget *current = parentWidget())
        current->removeEventFilter(this);
    const bool shown = !isHidden();
    setParent(host);
    host->installEventFilter(this);
    setVisible(shown);   // setParent() hides a widget
    reposition();
}

void VolumeColorbar::setLook(const Look &look)
{
    const bool slim = m_look.slim;   // the pane's decision (fitToPane), not the source's
    m_look = look;
    m_look.slim = slim;
    reposition();   // the width follows the longest label
    update();
}

void VolumeColorbar::setColours(const QVector<QColor> &colours)
{
    m_look.colours = colours;
    update();
}

void VolumeColorbar::setFromScale(const std::function<double(double)> &valueAt,
                                  const std::function<void(double, double *)> &colourAt)
{
    constexpr int kColours = 256;
    QVector<QColor> colours;
    colours.reserve(kColours);
    for (int i = 0; i < kColours; ++i) {
        double rgb[3] = { 0.0, 0.0, 0.0 };
        colourAt(valueAt(static_cast<double>(i) / (kColours - 1)), rgb);
        colours << QColor::fromRgbF(std::clamp(rgb[0], 0.0, 1.0), std::clamp(rgb[1], 0.0, 1.0),
                                    std::clamp(rgb[2], 0.0, 1.0));
    }
    setColours(colours);
    setTicks(visivo::colourbar::scaleTicks(valueAt));
}

void VolumeColorbar::setTicks(const QVector<QPair<double, QString>> &ticks)
{
    if (ticks == m_look.ticks)
        return;
    m_look.ticks = ticks;
    reposition();   // the width follows the longest label
    update();
}

void VolumeColorbar::setTitle(const QString &title)
{
    if (title == m_look.title)
        return;
    m_look.title = title;
    reposition();
    update();
}

void VolumeColorbar::setNote(const QString &note)
{
    if (note == m_look.note)
        return;
    m_look.note = note;
    reposition();
    update();
}

void VolumeColorbar::setThreshold(std::optional<double> position, const QString &caption)
{
    const QString shown = position ? caption : QString();
    const bool resize = shown != m_look.thresholdCaption;
    m_look.threshold = position;
    m_look.thresholdCaption = shown;
    if (resize)
        reposition();
    update();
}

bool VolumeColorbar::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == parentWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
        reposition();
    return QWidget::eventFilter(obj, event);
}

void VolumeColorbar::setRightOffset(int pixels)
{
    if (pixels == m_rightOffset)
        return;
    m_rightOffset = pixels;
    reposition();
}

int VolumeColorbar::widthFor(const QFontMetrics &fm, const Look &look)
{
    int labels = 0;
    if (look.slim) {
        for (const int i : visivo::colourbar::slimTickIndices(look.ticks.size()))
            labels = std::max(labels, fm.horizontalAdvance(look.ticks[i].second));
        return visivo::colourbar::slimBarWidth(labels);
    }
    for (const auto &tick : look.ticks)
        labels = std::max(labels, fm.horizontalAdvance(tick.second));
    return visivo::colourbar::barWidth(
            labels, fm.horizontalAdvance(look.title), fm.horizontalAdvance(look.note),
            fm.horizontalAdvance(look.thresholdCaption),
            // Room for any caption only where a threshold is marked, so that bar
            // keeps its width as the value moves; the others are as wide as their text.
            look.threshold ? fm.horizontalAdvance(visivo::colourbar::widestThresholdCaption()) : 0);
}

QRect VolumeColorbar::placement(const QSize &host, const QFontMetrics &fm, const Look &look,
                                int rightOffset, std::optional<QPair<int, int>> span)
{
    const int w = widthFor(fm, look);
    const int margin = look.slim ? visivo::colourbar::kSlimMargin : kMargin;
    const auto [top, height] = visivo::colourbar::verticalExtent(host.height(), span, kTop);
    return { host.width() - w - margin - rightOffset, top, w, height };
}

void VolumeColorbar::setSlim(bool slim)
{
    if (slim == m_look.slim)
        return;
    m_look.slim = slim;
    reposition();
    update();
}

void VolumeColorbar::setCramped(bool cramped)
{
    if (cramped == m_cramped)
        return;
    m_cramped = cramped;
    update();
}

void VolumeColorbar::setVerticalSpan(std::optional<QPair<int, int>> topAndHeight)
{
    if (topAndHeight == m_span)
        return;
    m_span = topAndHeight;
    reposition();
}

void VolumeColorbar::reposition()
{
    QWidget *p = parentWidget();
    if (!p)
        return;
    // A bar made after the host's gutter was levelled (a field added later) takes
    // the span the host holds, so every bar in the gutter is as tall as the image.
    std::optional<QPair<int, int>> span = m_span;
    if (!span)
        span = ColourBarColumn::spanOf(p);
    setGeometry(placement(p->size(), QFontMetrics(barFont()), m_look, m_rightOffset, span));
    raise();   // above the render surface
    // In a column the strip is as wide as its bars.
    if (auto *column = qobject_cast<ColourBarColumn *>(p))
        column->refit();
}

void VolumeColorbar::paintEvent(QPaintEvent *)
{
    if (m_cramped)
        return;
    QPainter painter(this);
    painter.setFont(barFont());
    paint(painter, rect(), QFontMetrics(barFont(), painter.device()), m_look);
}

void VolumeColorbar::paint(QPainter &painter, const QRect &rect, const QFontMetrics &fm,
                           const Look &look)
{
    if (look.colours.isEmpty())
        return;
    painter.save();
    painter.translate(rect.topLeft());
    const int height = rect.height();
    painter.setRenderHint(QPainter::Antialiasing);
    // No box behind the bar: the image and cube viewers' colour bars (VTK's
    // scalar bar) are drawn straight on the view, and this one matches them
    // (issue #159). Instead every light stroke (labels, ticks, outline) has a
    // dark halo under it, so the bar reads on a white background as well as
    // on the usual dark one: a still saved on white keeps its scale.
    const QColor textColour(235, 235, 235);
    const QColor halo(0, 0, 0, 190);
    const auto label = [&painter, textColour, halo](int x, int y, const QString &text) {
        painter.setPen(halo);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx != 0 || dy != 0)
                    painter.drawText(x + dx, y + dy, text);
        painter.setPen(textColour);
        painter.drawText(x, y, text);
    };
    // A light line on a wider dark one.
    const auto haloLine = [&painter, halo](const QPointF &a, const QPointF &b, const QColor &c,
                                           double width) {
        painter.setPen(QPen(halo, width + 2.0, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(a, b);
        painter.setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(a, b);
    };

    // The slim bar keeps the strip and three ticks only.
    const bool slim = look.slim;
    const int kPad = slim ? visivo::colourbar::kSlimPad : ::kPad;
    const QString title = slim ? QString() : look.title;
    const QString note = slim ? QString() : look.note;
    const QString caption = slim ? QString() : look.thresholdCaption;
    const int titleHeight = (title.isEmpty() ? 0 : fm.height() + 4)
            + (note.isEmpty() ? 0 : fm.height() + 2);
    const int captionHeight = caption.isEmpty() ? 0 : fm.height() + 4;
    const int top = kPad + titleHeight + fm.ascent() / 2;
    const int bottom = height - kPad - captionHeight - fm.ascent() / 2;
    const int span = std::max(1, bottom - top);
    const auto yAt = [&](double position) {
        return bottom - static_cast<int>(std::lround(std::clamp(position, 0.0, 1.0) * span));
    };

    // The bar, one row per pixel; under the threshold, dimmed.
    const int n = look.colours.size();
    for (int y = top; y <= bottom; ++y) {
        const double u = static_cast<double>(bottom - y) / span;
        QColor c = look.colours[std::clamp(static_cast<int>(std::lround(u * (n - 1))), 0, n - 1)];
        if (look.threshold && u < *look.threshold)
            c = QColor(c.red() / 4, c.green() / 4, c.blue() / 4);
        painter.fillRect(kPad, y, kSwatchWidth, 1, c);
    }
    painter.setPen(QPen(halo, 3.0));
    painter.drawRect(kPad, top, kSwatchWidth, span);
    painter.setPen(QColor(255, 255, 255, 160));
    painter.drawRect(kPad, top, kSwatchWidth, span);

    if (!title.isEmpty())
        label(kPad, kPad + fm.ascent(), title);
    if (!note.isEmpty())
        label(kPad, kPad + fm.ascent() + (title.isEmpty() ? 0 : fm.height() + 2), note);
    if (!caption.isEmpty())
        label(kPad, height - kPad - fm.descent(), caption);
    const int tickX = kPad + kSwatchWidth;
    QVector<int> shown;
    if (slim)
        shown = visivo::colourbar::slimTickIndices(look.ticks.size());
    else
        for (int i = 0; i < look.ticks.size(); ++i)
            shown << i;
    for (const int i : shown) {
        const auto &[position, text] = look.ticks[i];
        const int y = yAt(position);
        haloLine(QPointF(tickX, y), QPointF(tickX + kTickLength, y), textColour, 1.0);
        label(tickX + kTickLength + 4, y + fm.ascent() / 2 - 1, text);
    }

    if (look.threshold) {
        // The threshold across the bar, with a notch on its left.
        const int y = yAt(*look.threshold);
        haloLine(QPointF(kPad - 3, y), QPointF(kPad + kSwatchWidth + 1, y), QColor(255, 255, 255),
                 1.5);
        QPainterPath notch;
        notch.moveTo(kPad - 3, y - 3);
        notch.lineTo(kPad, y);
        notch.lineTo(kPad - 3, y + 3);
        notch.closeSubpath();
        painter.fillPath(notch, QColor(255, 255, 255));
    }
    painter.restore();
}
