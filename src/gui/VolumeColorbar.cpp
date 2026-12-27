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
constexpr int kMinSwatchLines = 4;   // the colour strip keeps this many text lines of height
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

void VolumeColorbar::shareRows(const QVector<Look *> &looks, const QFontMetrics &fm)
{
    bool title = false, note = false, caption = false;
    int titleRows = 0, noteRows = 0, captionRows = 0;
    for (const Look *l : looks) {
        if (l->slim)
            continue;
        title = title || !l->title.isEmpty();
        note = note || !l->note.isEmpty();
        titleRows = std::max<int>(titleRows, titleLines(fm, *l).size());
        noteRows = std::max<int>(noteRows, noteLines(fm, *l).size());
        caption = caption || !l->thresholdCaption.isEmpty();
        captionRows = std::max<int>(captionRows, thresholdLines(fm, *l).size());
    }
    for (Look *l : looks) {
        l->reserveTitle = title;
        l->reserveNote = note;
        l->reserveCaption = caption;
        l->reserveTitleRows = titleRows;
        l->reserveNoteRows = noteRows;
        l->reserveCaptionRows = captionRows;
    }
}

QColor VolumeColorbar::inkFor(const QColor &background)
{
    const QColor light(235, 235, 235), dark(32, 32, 32);
    if (!background.isValid())
        return light;
    // The ink with the higher WCAG contrast against the strip: relative luminance
    // from linearised sRGB, so a mid grey gets the ink that reads best on it.
    const auto luminance = [](const QColor &c) {
        const auto lin = [](double v) {
            return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
    };
    const auto contrast = [](double a, double b) {
        return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
    };
    const double bg = luminance(background);
    return contrast(bg, luminance(dark)) >= contrast(bg, luminance(light)) ? dark : light;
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
    const QString slimName = m_look.slimName;   // the column's, from the strip's other titles
    m_look = look;
    m_look.slim = slim;
    m_look.slimName = slimName;
    updateToolTip();
    reposition();   // the width follows the longest label
    refresh();
}

void VolumeColorbar::setColours(const QVector<QColor> &colours)
{
    m_look.colours = colours;
    refresh();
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
    refresh();
}

void VolumeColorbar::setLabelReserve(const QString &text)
{
    if (text == m_look.labelReserve)
        return;
    m_look.labelReserve = text;
    reposition();
    refresh();
}

void VolumeColorbar::setTitle(const QString &title)
{
    if (title == m_look.title)
        return;
    m_look.title = title;
    updateToolTip();
    reposition();
    refresh();
}

void VolumeColorbar::setFullTitle(const QString &title, const QString &fileName)
{
    if (title == m_look.fullTitle && fileName == m_look.fileName)
        return;
    m_look.fullTitle = title;
    m_look.fileName = fileName;
    updateToolTip();
    if (m_look.slim) {   // the column's short names are made from it
        reposition();
        refresh();
    }
}

void VolumeColorbar::setSlimName(const QString &name)
{
    if (name == m_look.slimName)
        return;
    m_look.slimName = name;
    updateToolTip();
    if (m_look.slim) {   // only a slim bar writes it
        reposition();
        refresh();
    }
}

void VolumeColorbar::updateToolTip()
{
    // Only in a side column (a ColourBarColumn that is not an overlay): the bar then stands in
    // a gutter with nothing to click on. A bar attached straight to a view, or in an overlay
    // column (the 3-D views, whose column is transparent to the mouse as a whole), gets no
    // tooltip and is left as its owner made it.
    const auto *column = qobject_cast<const ColourBarColumn *>(parentWidget());
    const bool named = m_look.slim && !m_look.slimName.isEmpty() && column && !column->isOverlay();
    QString whole = m_look.fullTitle.isEmpty() ? m_look.title : m_look.fullTitle;
    if (!m_look.fileName.isEmpty() && m_look.fileName != whole)
        whole += QLatin1Char('\n') + m_look.fileName;
    setToolTip(named ? whole : QString());
    if (named && !m_tooltipTakesMouse && testAttribute(Qt::WA_TransparentForMouseEvents)) {
        m_tooltipTakesMouse = true;
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
    } else if (!named && m_tooltipTakesMouse) {
        m_tooltipTakesMouse = false;
        setAttribute(Qt::WA_TransparentForMouseEvents, true);   // as it was before we took it
    }
}

void VolumeColorbar::setSlimNote(bool on)
{
    if (on == m_look.slimNote)
        return;
    m_look.slimNote = on;
    reposition();
    refresh();
}

void VolumeColorbar::setNote(const QString &note)
{
    if (note == m_look.note)
        return;
    m_look.note = note;
    reposition();
    refresh();
}

void VolumeColorbar::setThreshold(std::optional<double> position, const QString &caption)
{
    const QString shown = position ? caption : QString();
    const bool resize = shown != m_look.thresholdCaption;
    m_look.threshold = position;
    m_look.thresholdCaption = shown;
    if (resize)
        reposition();
    refresh();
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

int VolumeColorbar::labelsWidth(const QFontMetrics &fm, const Look &look)
{
    int labels = look.labelReserve.isEmpty() ? 0 : fm.horizontalAdvance(look.labelReserve);
    // A slim bar keeps every tick that fits its height (#959), so its labels may be any of them.
    for (const auto &tick : look.ticks)
        labels = std::max(labels, fm.horizontalAdvance(tick.second));
    // A full bar keeps the room of the worst-case label whatever its own are, so every pane's
    // bar has the same width and its strip the same distance from the edge (#993).
    if (!look.slim && !look.snug)
        labels = std::max(labels, fm.horizontalAdvance(visivo::colourbar::worstCaseTickLabel()));
    return labels;
}

namespace {
int widestRow(const QFontMetrics &fm, const QStringList &rows)
{
    int widest = 0;
    for (const QString &row : rows)
        widest = std::max(widest, fm.horizontalAdvance(row));
    return widest;
}
}   // namespace

int VolumeColorbar::widthFor(const QFontMetrics &fm, const Look &look)
{
    if (look.captionOnly())
        return ::kPad + widestRow(fm, captionLines(fm, look)) + ::kPad;
    const int labels = labelsWidth(fm, look);
    if (look.slim)
        return visivo::colourbar::slimBarWidth(
                labels, look.slimNote ? widestRow(fm, noteLines(fm, look)) : 0,
                fm.horizontalAdvance(slimNameRow(fm, look)));
    // The text rows wrap at the bar's own width (#846), so the column is as wide as the strip
    // and its labels need unless a single word is wider.
    const auto advance = [&fm](const QString &text) { return fm.horizontalAdvance(text); };
    const int captionReserve = look.threshold
            ? widestRow(fm, visivo::colourbar::wrapRows({ visivo::colourbar::widestThresholdCaption() },
                                                        visivo::colourbar::textLimitPx(labels), advance))
            : 0;
    const int natural = visivo::colourbar::barWidth(
            labels, widestRow(fm, titleLines(fm, look)), widestRow(fm, noteLines(fm, look)),
            widestRow(fm, thresholdLines(fm, look)),
            // Room for any caption only where a threshold is marked, so that bar
            // keeps its width as the value moves; the others are as wide as their text.
            captionReserve);
    // Never narrower than the widest row the text may wrap to, so the width does not depend on
    // which text a bar has (a title, a note, a caption): every pane's bar is one width (#993).
    return look.snug ? natural : std::max(natural, 2 * ::kPad + visivo::colourbar::textLimitPx(labels));
}

QStringList VolumeColorbar::captionLines(const QFontMetrics &fm, const Look &look)
{
    return visivo::colourbar::wrapRows(
            visivo::colourbar::captionRows(look.note),
            look.slim ? visivo::colourbar::kSlimCaptionPx : visivo::colourbar::kCaptionWrapPx,
            [&fm](const QString &text) { return fm.horizontalAdvance(text); });
}

QStringList VolumeColorbar::noteLines(const QFontMetrics &fm, const Look &look)
{
    if (look.note.isEmpty())
        return {};
    int limit = visivo::colourbar::textLimitPx(labelsWidth(fm, look));
    if (look.noteWrapped)
        limit = std::min(limit, visivo::colourbar::kSlimCaptionPx);
    return visivo::colourbar::wrapRows(visivo::colourbar::captionRows(look.note), limit,
                                       [&fm](const QString &text) { return fm.horizontalAdvance(text); });
}

QString VolumeColorbar::slimNameRow(const QFontMetrics &fm, const Look &look)
{
    return fm.elidedText(look.slimName, Qt::ElideMiddle, visivo::colourbar::kSlimCaptionPx);
}

QStringList VolumeColorbar::titleLines(const QFontMetrics &fm, const Look &look)
{
    if (look.title.isEmpty())
        return {};
    return visivo::colourbar::wrapRows({ look.title },
                                       visivo::colourbar::textLimitPx(labelsWidth(fm, look)),
                                       [&fm](const QString &text) { return fm.horizontalAdvance(text); });
}

int VolumeColorbar::reservedCaptionRows(const QFontMetrics &fm, const Look &look)
{
    // The rows the widest threshold caption takes at this bar's wrap width.
    const auto advance = [&fm](const QString &text) { return fm.horizontalAdvance(text); };
    return int(visivo::colourbar::wrapRows({ visivo::colourbar::widestThresholdCaption() },
                                           visivo::colourbar::textLimitPx(labelsWidth(fm, look)), advance)
                       .size());
}

QStringList VolumeColorbar::thresholdLines(const QFontMetrics &fm, const Look &look)
{
    if (look.thresholdCaption.isEmpty())
        return {};
    // A bar with a threshold keeps the rows of the widest caption, so it does not change height
    // as the value moves.
    const QString widest = visivo::colourbar::widestThresholdCaption();
    const auto advance = [&fm](const QString &text) { return fm.horizontalAdvance(text); };
    const int limit = visivo::colourbar::textLimitPx(labelsWidth(fm, look));
    QStringList rows = visivo::colourbar::wrapRows({ look.thresholdCaption }, limit, advance);
    if (look.threshold) {
        const QStringList reserve = visivo::colourbar::wrapRows({ widest }, limit, advance);
        while (rows.size() < reserve.size())
            rows << QString();
    }
    return rows;
}

VolumeColorbar::Look VolumeColorbar::inForm(Look look, visivo::colourbar::StripForm form)
{
    namespace cb = visivo::colourbar;
    // A caption alone wraps through `slim`; a bar keeps its colours and ticks and wraps its note.
    look.slim = form == cb::StripForm::Slim || (look.captionOnly() && form == cb::StripForm::Wrapped);
    look.noteWrapped = form == cb::StripForm::Wrapped && !look.captionOnly();
    return look;
}

visivo::colourbar::StripForm VolumeColorbar::stripFormFor(const QFontMetrics &fm, const Look &look,
                                                          double viewWidth)
{
    namespace cb = visivo::colourbar;
    // The strip each form takes, measured on a copy: the column's width around the bar's.
    const auto strip = [&](cb::StripForm form) {
        const Look shaped = inForm(look, form);
        const int width = widthFor(fm, shaped);
        return shaped.slim ? cb::slimColumnWidth({ width }) : cb::columnWidth({ width });
    };
    return cb::stripForm(viewWidth, strip(cb::StripForm::Whole), strip(cb::StripForm::Wrapped),
                         strip(cb::StripForm::Slim));
}

QRect VolumeColorbar::placement(const QSize &host, const QFontMetrics &fm, const Look &look,
                                int rightOffset, std::optional<QPair<int, int>> span,
                                int bottomReserve)
{
    const int w = widthFor(fm, look);
    const int margin = look.slim ? visivo::colourbar::kSlimMargin : kMargin;
    const auto [top, height] = visivo::colourbar::verticalExtent(host.height(), span,
                                                                 visivo::colourbar::kPaneBarTop, bottomReserve);
    return { host.width() - w - margin - rightOffset, top, w, height };
}

void VolumeColorbar::setSlim(bool slim)
{
    if (slim == m_look.slim)
        return;
    m_look.slim = slim;
    updateToolTip();
    reposition();
    refresh();
}

void VolumeColorbar::setNoteWrapped(bool wrapped)
{
    if (wrapped == m_look.noteWrapped)
        return;
    m_look.noteWrapped = wrapped;
    reposition();
    refresh();
}

void VolumeColorbar::setCramped(bool cramped)
{
    if (cramped == m_cramped)
        return;
    m_cramped = cramped;
    refresh();
}

void VolumeColorbar::setVerticalSpan(std::optional<QPair<int, int>> topAndHeight)
{
    if (topAndHeight == m_span)
        return;
    m_span = topAndHeight;
    reposition();
}

void VolumeColorbar::refresh()
{
    update();
    refreshSiblings();
}

void VolumeColorbar::refreshSiblings()
{
    if (const QWidget *host = parentWidget())
        for (QObject *child : host->children())
            if (auto *bar = qobject_cast<VolumeColorbar *>(child); bar && bar != this)
                bar->update();
}

VolumeColorbar::~VolumeColorbar()
{
    // The bars left in the strip share rows with this one: they lay out again
    // without it (a title, note or caption only this bar had frees its row).
    refreshSiblings();
}

bool VolumeColorbar::event(QEvent *event)
{
    switch (event->type()) {
    case QEvent::Hide:
    case QEvent::Show:
    case QEvent::ParentAboutToChange:   // the strip it leaves
    case QEvent::ParentChange:          // the strip it joins
        if (event->type() == QEvent::ParentChange)
            updateToolTip();   // a side column gives the tooltip, anything else does not
        refreshSiblings();
        break;
    default:
        break;
    }
    return QWidget::event(event);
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
    setGeometry(placement(p->size(), QFontMetrics(barFont()), m_look, m_rightOffset, span,
                          ColourBarColumn::bottomReserveOf(p)));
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
    // Written on the strip it stands in: its ink follows that background, and
    // its rows match those of the other bars standing beside it.
    Look look = m_look;
    if (const auto *column = qobject_cast<ColourBarColumn *>(parentWidget()))
        look.background = column->background();
    QVector<Look> siblings;
    if (const QWidget *host = parentWidget())
        for (QObject *child : host->children())
            if (const auto *bar = qobject_cast<VolumeColorbar *>(child); bar && bar != this
                && !bar->isHidden() && !bar->m_cramped && !bar->m_look.colours.isEmpty())
                siblings << bar->m_look;
    QVector<Look *> all{ &look };
    for (Look &l : siblings)
        all << &l;
    const QFontMetrics fm(barFont(), painter.device());
    shareRows(all, fm);
    paint(painter, rect(), fm, look);
}

void VolumeColorbar::paint(QPainter &painter, const QRect &rect, const QFontMetrics &fm,
                           const Look &look)
{
    if (look.captionOnly()) {
        // No bar: the note alone, at the top of the strip as a bar's title is, in the same ink.
        painter.save();
        painter.translate(rect.topLeft());
        painter.setPen(inkFor(look.background));
        int y = ::kPad + fm.ascent();
        for (const QString &row : captionLines(fm, look)) {
            painter.drawText(::kPad, y, row);
            y += fm.height() + 2;
        }
        painter.restore();
        return;
    }
    if (look.colours.isEmpty())
        return;
    painter.save();
    painter.translate(rect.topLeft());
    const int height = rect.height();
    painter.setRenderHint(QPainter::Antialiasing);
    // The bar stands on the plain background of its strip, never over the data,
    // so it needs no box, no halo and no bevel: the labels, ticks and outline
    // are one plain ink, light on a dark view and dark on a light one. Every
    // viewer's bar, on screen and in a saved picture, is drawn by this code
    // and so reads the same (#682).
    const QColor textColour = inkFor(look.background);
    QColor outline = textColour;
    outline.setAlpha(160);
    const auto label = [&painter, textColour](int x, int y, const QString &text) {
        painter.setPen(textColour);
        painter.drawText(x, y, text);
    };
    const auto line = [&painter](const QPointF &a, const QPointF &b, const QColor &c, double width) {
        painter.setPen(QPen(c, width, Qt::SolidLine, Qt::FlatCap));
        painter.drawLine(a, b);
    };

    // The slim bar keeps the strip, the ticks that fit and, above them, a short name and the unit.
    const bool slim = look.slim;
    const int kPad = slim ? visivo::colourbar::kSlimPad : ::kPad;
    const QString slimName = slim ? slimNameRow(fm, look) : QString();
    const QStringList titleRows = slim ? (slimName.isEmpty() ? QStringList() : QStringList{ slimName })
                                       : titleLines(fm, look);
    const QStringList noteRows = slim && !look.slimNote ? QStringList() : noteLines(fm, look);
    const QStringList captionRows = slim ? QStringList() : thresholdLines(fm, look);
    bool titleRow = slim ? !titleRows.isEmpty() : (!titleRows.isEmpty() || look.reserveTitle);
    bool noteRow = (!slim && (!noteRows.isEmpty() || look.reserveNote)) || (slim && !noteRows.isEmpty());
    // The caption band stands under every full bar, empty or not, so that the colour strips of
    // all the panes end at the same place (#993).
    bool captionRow = !slim && (!look.snug || !captionRows.isEmpty() || look.reserveCaption);
    // A bar in a short host (a small pane, three fields) sheds its rows rather than
    // shrink the colours to a dash and print its labels over each other. Rows are
    // shared by every bar of a strip, so they all shed the same ones and stay level.
    const int lineHeight = fm.height() + 2;
    const int fullTitleCount = titleRow ? std::max<int>({ 1, int(titleRows.size()), look.reserveTitleRows }) : 0;
    const int fullNoteCount = noteRow ? std::max<int>({ 1, int(noteRows.size()), look.reserveNoteRows }) : 0;
    const int fullCaptionCount = captionRow
            ? std::max<int>({ 1, int(captionRows.size()), look.reserveCaptionRows,
                              look.snug ? 0 : reservedCaptionRows(fm, look) })
            : 0;
    // A block of n rows is n - 1 line steps and the last row's own height.
    const auto blockPx = [&](int rows) { return rows > 0 ? (rows - 1) * lineHeight + fm.height() + 4 : 0; };
    const auto kept = visivo::colourbar::rowsThatKeepSwatch(
            height, 2 * kPad + 2 * (fm.ascent() / 2), blockPx(fullTitleCount),
            fullNoteCount * lineHeight, blockPx(fullCaptionCount), kMinSwatchLines * lineHeight);
    titleRow = titleRow && kept.title;
    noteRow = noteRow && kept.note;
    captionRow = captionRow && kept.caption;
    const int titleCount = titleRow ? fullTitleCount : 0;
    const int noteCount = noteRow ? fullNoteCount : 0;
    const int captionCount = captionRow ? fullCaptionCount : 0;
    const int titleHeight = blockPx(titleCount) + noteCount * lineHeight;
    const int captionHeight = blockPx(captionCount);
    const int top = kPad + titleHeight + fm.ascent() / 2;
    const int bottom = height - kPad - captionHeight - fm.ascent() / 2;
    const int span = std::max(1, bottom - top);
    const auto yAt = [&](double position) {
        return bottom - static_cast<int>(std::lround(std::clamp(position, 0.0, 1.0) * span));
    };

    // The bar, one row per pixel; under the threshold, dimmed.
    const int n = look.colours.size();
    // Without antialiasing: at a fractional scale (a movie frame, a display at 125 %) the soft
    // edges of neighbouring rows do not add up to a full pixel, and the ground shows in stripes.
    painter.setRenderHint(QPainter::Antialiasing, false);
    for (int y = top; y <= bottom; ++y) {
        const double u = static_cast<double>(bottom - y) / span;
        QColor c = look.colours[std::clamp(static_cast<int>(std::lround(u * (n - 1))), 0, n - 1)];
        if (look.threshold && u < *look.threshold)
            c = QColor(c.red() / 4, c.green() / 4, c.blue() / 4);
        painter.fillRect(kPad, y, kSwatchWidth, 1, c);
    }
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(outline, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(kPad, top, kSwatchWidth, span);

    for (int i = 0; titleRow && i < titleRows.size(); ++i)
        label(kPad, kPad + fm.ascent() + i * lineHeight, titleRows[i]);
    for (int i = 0; noteRow && i < noteRows.size(); ++i)
        label(kPad, kPad + fm.ascent() + (titleCount + i) * lineHeight, noteRows[i]);
    // The caption sits at the foot of the bar, its last row on the bottom line: the blank rows
    // that only reserve room (thresholdLines) are above it, not under it.
    QStringList written = captionRows;
    written.removeAll(QString());
    for (int i = 0; captionRow && i < written.size(); ++i)
        label(kPad, height - kPad - fm.descent() - (written.size() - 1 - i) * lineHeight, written[i]);
    const int tickX = kPad + kSwatchWidth;
    // The ticks that fit the bar's height without their labels overprinting: a bar
    // in a small pane is short, and then keeps three (ticksThatFit falls back to them).
    QVector<double> positions;
    for (const auto &tick : look.ticks)
        positions << tick.first;
    QVector<int> shown = visivo::colourbar::ticksThatFit(positions, span, fm.height() + 2);
    for (const int i : shown) {
        const auto &[position, text] = look.ticks[i];
        const int y = yAt(position);
        line(QPointF(tickX, y), QPointF(tickX + kTickLength, y), textColour, 1.0);
        label(tickX + kTickLength + 4, y + fm.ascent() / 2 - 1, text);
    }

    if (look.threshold) {
        // The threshold across the bar, with a notch on its left.
        const int y = yAt(*look.threshold);
        line(QPointF(kPad - 3, y), QPointF(kPad + kSwatchWidth + 1, y), textColour, 1.5);
        QPainterPath notch;
        notch.moveTo(kPad - 3, y - 3);
        notch.lineTo(kPad, y);
        notch.lineTo(kPad - 3, y + 3);
        notch.closeSubpath();
        painter.fillPath(notch, textColour);
    }
    painter.restore();
}
