#pragma once

// ColourBarLayout.h
// The numbers behind the one colour bar every viewer draws (VolumeColorbar):
// how wide a bar is, how wide the column that holds several of them is, which
// values it labels and what its threshold caption says. Widget-free, so the
// rules can be unit-tested; VolumeColorbar and ColourBarColumn only apply them.

#include "ColourBarTicks.h"

#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

namespace visivo::colourbar {

inline constexpr int kPad = 8;          ///< around a bar's own text
inline constexpr int kSwatchWidth = 14; ///< the colour strip
inline constexpr int kTickLength = 4;
inline constexpr int kBarGap = 6;       ///< between two bars side by side
inline constexpr int kColumnMargin = 12;///< from the column's outer (right) edge
inline constexpr int kDataGap = 10;     ///< from the data to the first bar

// Text that does not widen the column (#846). A bar's title, note and threshold caption wrap
// at the width the bar's own strip and labels take, but never at less than this, so a long
// description ("visual smoothing (Gaussian, uniform width)") becomes a few short rows beside a
// narrow bar instead of a wide empty column.
inline constexpr int kTextWrapPx = 100;
inline constexpr int kCaptionWrapPx = 160;   ///< a caption-only strip (no bar): its rows wrap here

// The slim bar a narrow pane shows in place of the full one: no title, note or
// caption, three ticks, tighter padding and gaps.
inline constexpr int kSlimPad = 4;
inline constexpr int kSlimGap = kDataGap;   ///< from the data to a slim bar: the same gap
inline constexpr int kSlimMargin = 4;   ///< from the column's outer edge, slim
inline constexpr int kAxisMinPx = 88;   ///< a Y axis column that still reads its labels
inline constexpr int kMinDataPx = 64;   ///< the least width the picture itself keeps

/// The widest caption a threshold can need ("threshold -8.88e-88 < Min"), so a
/// bar does not change width as its value or the blend mode changes.
inline QString widestThresholdCaption()
{
    return QStringLiteral("threshold -8.88e-88 < Min");
}

/// The widest a text row of a bar may be before it wraps (#846): the strip and its tick labels
/// are the bar's own width, text longer than that goes to the next row, down to kTextWrapPx.
inline int textLimitPx(int labelsPx)
{
    return std::max(kTextWrapPx, kSwatchWidth + kTickLength + 4 + labelsPx);
}

/// What the 3-D view's own bar shows (issue #840): the volume's colours, the colours of the
/// cutting plane (the slice, through the slice's map and range), or nothing.
enum class Bar3dContent { None, Volume, CuttingPlane };

/// What is on the 3-D view and coloured by the map, as far as its bar is concerned.
struct Bar3dState
{
    bool barsShown = true;          ///< View > Colour Bars
    bool viewDrawn = true;          ///< false while the view waits for its session
    bool rendering3dShown = true;   ///< the volume / surfaces layer is on
    bool isosurfaceDrawn = false;   ///< a surface (one colour) stands where the volume was
    bool volumeRangeKnown = false;
    bool cuttingPlaneShown = false; ///< the plane is on (Layers)
    bool sliceRangeKnown = false;   ///< the slice's map has a range to show
};

/// THE decision, taken in one place so that no two paths disagree (a later one hiding what an
/// earlier one showed): the volume's bar while the volume is drawn; else, when a surface or
/// nothing stands in its place, the cutting plane's bar if the plane is on, because the plane
/// is coloured by the map in every representation.
inline Bar3dContent bar3dContent(const Bar3dState &s)
{
    if (!s.barsShown || !s.viewDrawn)
        return Bar3dContent::None;
    if (s.rendering3dShown && !s.isosurfaceDrawn && s.volumeRangeKnown)
        return Bar3dContent::Volume;
    if (s.cuttingPlaneShown && s.sliceRangeKnown)
        return Bar3dContent::CuttingPlane;
    return Bar3dContent::None;
}

/// The label text a bar keeps room for (issue #841), so that its width does not follow the
/// range of the channel on screen: the widest of the labels of `lo`..`hi` (as tickLabels writes
/// them) and of the exponent form that any narrower range inside it can fall to. `advance`
/// measures a text in pixels. The sign is counted only when the range has negative values.
inline QString labelReserve(double lo, double hi, const std::function<int(const QString &)> &advance)
{
    if (!(std::isfinite(lo) && std::isfinite(hi)))
        return {};
    QVector<double> quarters;
    for (const double u : { 0.0, 0.25, 0.5, 0.75, 1.0 })
        quarters << lo + u * (hi - lo);
    QStringList candidates = tickLabels(quarters);
    for (const double v : { lo, hi })
        candidates << QString::number(v, 'e', 2);
    // Written out above a thousand, with the decimals the spacing needs (up to three).
    const double largest = std::max(std::abs(lo), std::abs(hi));
    if (largest >= 1e3 && largest < 1e5)
        candidates << QString::number(lo < 0.0 ? -largest : largest, 'f', 3);
    QString widest;
    int widestPx = -1;
    for (const QString &text : std::as_const(candidates)) {
        const int px = advance(text);
        if (px > widestPx) {
            widest = text;
            widestPx = px;
        }
    }
    return widest;
}

/// The label text a bar keeps room for when it will show several ranges in turn (the image
/// window's layers, #855): the widest of each range's labelReserve, so the width does not
/// change when the layer on screen does. Empty with no range.
inline QString labelReserveOver(const QList<std::pair<double, double>> &ranges,
                                const std::function<int(const QString &)> &advance)
{
    QString widest;
    for (const auto &range : ranges) {
        const QString candidate = labelReserve(range.first, range.second, advance);
        if (!candidate.isEmpty() && (widest.isEmpty() || advance(candidate) > advance(widest)))
            widest = candidate;
    }
    return widest;
}

/// The wider of two label texts: a bar with no range to reserve for keeps the widest labels it
/// has had (reset when its quantity or scale changes), so it does not shrink between channels.
inline QString widerLabel(const QString &kept, const QString &candidate,
                          const std::function<int(const QString &)> &advance)
{
    return advance(candidate) > advance(kept) ? candidate : kept;
}

/// The width of one bar: the strip and its tick labels, or the longest of its
/// title, note and threshold caption when one of those is wider. All are text
/// widths in pixels; `captionReserve` is the width of widestThresholdCaption().
inline int barWidth(int labelsPx, int titlePx, int notePx, int captionPx, int captionReserve)
{
    return std::max({ kPad + kSwatchWidth + kTickLength + 4 + labelsPx + kPad,
                      kPad + titlePx + kPad, kPad + notePx + kPad, kPad + captionPx + kPad,
                      kPad + captionReserve + kPad });
}

/// The rows of the caption a view shows when it has no colour bar (the sentence on how its
/// particles are drawn and the kernel statement after it, joined by " · "): one row each, so
/// the strip beside the view stays narrow.
inline QStringList captionRows(const QString &note)
{
    QStringList rows = note.split(QStringLiteral(" \u00B7 "), Qt::SkipEmptyParts);
    for (QString &row : rows)
        row = row.trimmed();
    return rows;
}

/// The width of a slim bar: the strip and its tick labels, or the wider of its unit line
/// (`notePx`, the widest row of the note; 0 for none, #948) and its short name (`namePx`, 0 for
/// none, #959) when it keeps them.
inline int slimBarWidth(int labelsPx, int notePx = 0, int namePx = 0)
{
    return std::max(kSlimPad + kSwatchWidth + kTickLength + 4 + labelsPx + kSlimPad,
                    kSlimPad + std::max(notePx, namePx) + kSlimPad);
}

/// The short names a slim column's bars keep above their unit (#959): each title without the
/// prefix every bar's title shares ("Hi-GAL Mosaic 160 um", "Hi-GAL Mosaic 250 um" become
/// "160 um", "250 um"). The prefix is cut at a word boundary, so "250" and "2500" are not cut
/// to "0". Titles that are all alike, or a title that is only the shared prefix, keep the whole
/// title. A column of fewer than two bars has no name at all: the name tells bars apart, and a
/// lone bar widened by a title could push a narrow pane from slim to hidden. Empty titles stay
/// empty and do not count towards the prefix.
inline QStringList slimNames(const QStringList &titles)
{
    if (titles.size() < 2)
        return QStringList(titles.size(), QString());
    QStringList names = titles;
    QStringList used;
    for (const QString &t : titles)
        if (!t.trimmed().isEmpty())
            used << t.trimmed();
    if (used.size() < 2)
        return names;
    // Bars that all say the same ("Jy/beam" twice) have nothing that differs to show.
    if (std::all_of(used.cbegin(), used.cend(), [&used](const QString &t) { return t == used.first(); }))
        return names;
    int common = used.first().size();
    for (const QString &t : std::as_const(used)) {
        int n = 0;
        while (n < common && n < t.size() && t[n] == used.first()[n])
            ++n;
        common = n;
    }
    // Back to just after the last separator inside the shared text.
    int cut = 0;
    for (int i = common; i > 0; --i) {
        const QChar before = used.first()[i - 1];
        if (before == u' ' || before == u'_' || before == u'-' || before == u'/' || before == u':') {
            cut = i;
            break;
        }
    }
    if (cut == 0)
        return names;
    for (QString &name : names) {
        const QString rest = name.trimmed().mid(cut).trimmed();
        if (!name.trimmed().isEmpty() && !rest.isEmpty())
            name = rest;
    }
    return names;
}

/// The width of the column that holds slim `widths` side by side; 0 for none.
inline int slimColumnWidth(const QVector<int> &widths)
{
    if (widths.isEmpty())
        return 0;
    int total = 0;
    for (const int w : widths)
        total += w;
    total += kBarGap * (static_cast<int>(widths.size()) - 1);
    return kSlimGap + total + kSlimMargin;
}

/// Which of `count` ticks a slim bar keeps: the two ends and the middle.
inline QVector<int> slimTickIndices(int count)
{
    QVector<int> keep;
    if (count <= 3) {
        for (int i = 0; i < count; ++i)
            keep << i;
        return keep;
    }
    keep << 0 << count / 2 << count - 1;
    return keep;
}

/// Which of the ticks (at `positions`, 0 bottom to 1 top) a bar `spanPx` tall can
/// label without two labels touching: all of them if each is `minGapPx` clear of
/// the next, else the two ends and the middle (as a slim bar keeps), else the two
/// ends, else the first. A bar in a small pane is short, and five labels on it
/// overprint each other.
inline QVector<int> ticksThatFit(const QVector<double> &positions, int spanPx, int minGapPx)
{
    const int count = static_cast<int>(positions.size());
    QVector<int> all;
    for (int i = 0; i < count; ++i)
        all << i;
    QVector<QVector<int>> candidates{ all, slimTickIndices(count) };
    if (count > 2)
        candidates << QVector<int>{ 0, count - 1 };
    for (const QVector<int> &keep : std::as_const(candidates)) {
        bool clear = true;
        for (int k = 1; k < keep.size(); ++k)
            clear = clear
                    && std::abs(positions[keep[k]] - positions[keep[k - 1]]) * spanPx >= minGapPx;
        if (clear)
            return keep;
    }
    return count > 0 ? QVector<int>{ 0 } : QVector<int>();
}

/// The text rows a bar keeps above and below its colour strip.
struct BarRows
{
    bool title = true;
    bool note = true;
    bool caption = true;
};

/// Which text rows a bar `heightPx` tall keeps so that its colour strip is still at least
/// `minSwatchPx` tall. `fixedPx` is what the strip never has (padding, half a line at each end);
/// the rows are the pixels each takes. A short bar (a small pane with three fields) sheds the
/// threshold caption first, then the note, then the title, and only as many as it must: with
/// room, every row stays and the bar is as it always was. The ticks then thin out on their own
/// (ticksThatFit).
inline BarRows rowsThatKeepSwatch(int heightPx, int fixedPx, int titlePx, int notePx,
                                  int captionPx, int minSwatchPx)
{
    BarRows rows;
    const auto swatch = [&]() {
        return heightPx - fixedPx - (rows.title ? titlePx : 0) - (rows.note ? notePx : 0)
                - (rows.caption ? captionPx : 0);
    };
    if (swatch() < minSwatchPx && captionPx > 0)
        rows.caption = false;
    if (swatch() < minSwatchPx && notePx > 0)
        rows.note = false;
    if (swatch() < minSwatchPx && titlePx > 0)
        rows.title = false;
    return rows;
}

/// Where a bar sits vertically in a host `hostHeight` tall: the `span` (top,
/// height) a 2-D view gives it so it is level with the image, exactly; else 10 %
/// to 90 % of the host (the former VBT viewer's bar), clear of `minTop` (a
/// floating view's header controls). Every bar of a gutter takes the same span,
/// so the bars of several fields start and end together.
inline QPair<int, int> verticalExtent(int hostHeight, std::optional<QPair<int, int>> span,
                                      int minTop = 44, int bottomReserve = 0)
{
    if (span)
        return { span->first, std::max(0, span->second) };
    const int top = std::max(minTop, hostHeight / 10);
    const int bottom = std::max(top + 120, hostHeight * 9 / 10);
    // A control along the host's bottom edge (the 3-D view's channel slider spans
    // the view and its strip) keeps the bar and its caption clear of it.
    const int floor = hostHeight - std::max(kColumnMargin, bottomReserve);
    return { top, std::max(0, std::min(bottom, floor) - top) };
}

/// How a pane too narrow for its bars shares its width (logical pixels).
enum class BarFit { Full, Slim, Hidden };

struct PaneGutter
{
    BarFit fit = BarFit::Full;
    double left = 0.0;    ///< the Y axis column
    double right = 0.0;   ///< what the bars take
};

// A caption-only strip (#732) beside a 3-D view: its share of the view, and the widest row
// it keeps when that share is short.
inline constexpr double kCaptionShare = 0.25;   ///< the most of a view a caption strip takes
inline constexpr int kSlimCaptionPx = 120;      ///< the widest row of a slim caption

/// `rows` broken at spaces so that no row is wider than `maxPx` as `advance` measures it; a
/// single word wider than that stays whole on its own row.
inline QStringList wrapRows(const QStringList &rows, int maxPx,
                            const std::function<int(const QString &)> &advance)
{
    QStringList out;
    for (const QString &row : rows) {
        QString line;
        for (const QString &word : row.split(u' ', Qt::SkipEmptyParts)) {
            const QString longer = line.isEmpty() ? word : line + u' ' + word;
            if (!line.isEmpty() && advance(longer) > maxPx) {
                out << line;
                line = word;
            } else {
                line = longer;
            }
        }
        if (!line.isEmpty())
            out << line;
    }
    return out;
}

/// The forms a ray-traced view's strip takes beside a view that is narrow (#733, #734): whole,
/// its caption wrapped to short rows, the slim bar (no caption at all), or not shown.
enum class StripForm { Whole, Wrapped, Slim, Hidden };

/// The form that keeps a strip within kCaptionShare of a view `viewWidth` wide, the widest first;
/// `wrappedStrip` is the strip with its caption wrapped to kSlimCaptionPx, `slimStrip` the slim
/// bar's. A view not laid out yet (no width) shows it whole until it has one.
inline StripForm stripForm(double viewWidth, double wholeStrip, double wrappedStrip,
                           double slimStrip)
{
    if (viewWidth <= 0.0)
        return StripForm::Whole;
    const double room = kCaptionShare * viewWidth;
    if (wholeStrip <= room)
        return StripForm::Whole;
    if (wrappedStrip <= room)
        return StripForm::Wrapped;
    if (slimStrip <= room)
        return StripForm::Slim;
    return StripForm::Hidden;
}

/// How a caption-only strip stands beside a view `viewWidth` wide, as a bar does in a narrow
/// pane: whole when its strip (`fullStrip`, gaps and margin included) takes no more than
/// kCaptionShare of the view, wrapped to kSlimCaptionPx (`slimStrip`) when that does, else not
/// at all. A view not laid out yet (no width) shows it whole until it has one.
inline BarFit captionFit(double viewWidth, double fullStrip, double slimStrip)
{
    switch (stripForm(viewWidth, fullStrip, slimStrip, slimStrip)) {
    case StripForm::Whole:
        return BarFit::Full;
    case StripForm::Hidden:
        return BarFit::Hidden;
    default:
        return BarFit::Slim;
    }
}

/// The text shown when the bars give way entirely.
inline QString hiddenBarHint()
{
    return QStringLiteral("colour bar hidden: pane too narrow");
}

/// A pane `paneWidth` wide that holds a Y axis column (`axisWanted`, never under
/// kAxisMinPx) and bars: the axis labels are reserved first, then the full bars
/// (`fullRoom`) if they fit, else the slim ones (`slimRoom`), else no bar. The
/// picture keeps at least kMinDataPx, or a quarter of the pane.
inline PaneGutter planPaneGutter(double paneWidth, double axisWanted, double fullRoom,
                                 double slimRoom)
{
    const double budget = paneWidth - std::max<double>(kMinDataPx, 0.25 * paneWidth);
    const double axisMin = std::min<double>(axisWanted, kAxisMinPx);
    PaneGutter g;
    if (axisMin + fullRoom <= budget) {
        g.fit = BarFit::Full;
        g.right = fullRoom;
    } else if (axisMin + slimRoom <= budget) {
        g.fit = BarFit::Slim;
        g.right = slimRoom;
    } else {
        g.fit = BarFit::Hidden;
        g.right = kSlimMargin;
    }
    g.left = std::clamp(budget - g.right, axisMin, axisWanted);
    return g;
}

/// Where each bar sits, as its distance from the column's right edge (the
/// margin not counted): the first is at 0, each next one a gap past the widths
/// of those before it. Empty widths (hidden bars) are left out by the caller.
inline QVector<int> offsetsFromRight(const QVector<int> &widths)
{
    QVector<int> offsets;
    int offset = 0;
    for (const int w : widths) {
        offsets << offset;
        offset += w + kBarGap;
    }
    return offsets;
}

/// The width of the column that holds `widths` side by side, with its margin
/// on the right and its gap to the data on the left; 0 for no bar (the data
/// then has the whole view).
inline int columnWidth(const QVector<int> &widths)
{
    if (widths.isEmpty())
        return 0;
    int total = 0;
    for (const int w : widths)
        total += w;
    total += kBarGap * (static_cast<int>(widths.size()) - 1);
    return kDataGap + total + kColumnMargin;
}

// Many bars in one strip (the image window's Blend, #881, #883): the strip takes at most
// kCaptionShare of the view; past that the bars go slim, then stand in rows one above the other.
inline constexpr int kMaxStackRows = 3;
inline constexpr int kRowGap = 14;   ///< between two rows of bars (px)

/// How the bars of one strip stand.
struct StackPlan
{
    bool slim = false;   ///< the slim form of every bar
    int rows = 1;        ///< rows one above the other
    int perRow = 0;      ///< bars in a full row (the last row may hold fewer)
    int strip = 0;       ///< the column's width this takes
};

/// The column's width for `widths` (bar widths, in order) stood in `rows` rows, `perRow` to a
/// row (the first at the right edge): the widest row, the gap to the data and the margin.
inline int stackStripWidth(const QVector<int> &widths, int rows, bool slim)
{
    if (widths.isEmpty() || rows < 1)
        return 0;
    const int perRow = (static_cast<int>(widths.size()) + rows - 1) / rows;
    int widest = 0;
    for (int first = 0; first < widths.size(); first += perRow) {
        int row = 0;
        const int last = std::min<int>(first + perRow, static_cast<int>(widths.size()));
        for (int i = first; i < last; ++i)
            row += widths[i] + (i > first ? kBarGap : 0);
        widest = std::max(widest, row);
    }
    return (slim ? kSlimGap : kDataGap) + widest + (slim ? kSlimMargin : kColumnMargin);
}

/// The form of a strip of bars beside a view `viewWidth` wide so that it takes no more than
/// `share` of it: the full bars in one row if they fit, else slim ones in one row, else full and
/// slim ones in two rows, else slim in three (the narrowest there is, kept when nothing fits).
/// `fullWidths` and `slimWidths` are each bar's width in its two forms. A view not laid out yet
/// (no width) gets the full bars in one row. Never more rows than bars.
inline StackPlan planStack(double viewWidth, const QVector<int> &fullWidths,
                           const QVector<int> &slimWidths, double share = kCaptionShare)
{
    const int count = static_cast<int>(std::min(fullWidths.size(), slimWidths.size()));
    StackPlan plan;
    if (count < 1)
        return plan;
    const auto make = [&](bool slim, int rows) {
        StackPlan p;
        p.slim = slim;
        p.perRow = (count + std::min(rows, count) - 1) / std::min(rows, count);
        p.rows = (count + p.perRow - 1) / p.perRow;   // the rows that hold a bar (4 bars in 3: 2)
        p.strip = stackStripWidth(slim ? slimWidths : fullWidths, p.rows, slim);
        return p;
    };
    if (viewWidth <= 0.0)
        return make(false, 1);
    const double room = share * viewWidth;
    const std::pair<bool, int> forms[] = { { false, 1 }, { true, 1 }, { false, 2 },
                                           { true, 2 },  { true, kMaxStackRows } };
    for (const auto &[slim, rows] : forms) {
        const StackPlan p = make(slim, rows);
        if (p.strip <= room)
            return p;
    }
    return make(true, kMaxStackRows);
}

/// Where row `row` of `rows` stands in a strip `hostHeight` tall: (top, height), the rows
/// sharing the bars' usual extent (verticalExtent) with kRowGap between them.
inline QPair<int, int> stackRowSpan(int hostHeight, int rows, int row, int minTop = 44)
{
    const QPair<int, int> whole = verticalExtent(hostHeight, std::nullopt, minTop, 0);
    if (rows <= 1)
        return whole;
    const int height = std::max(0, (whole.second - kRowGap * (rows - 1)) / rows);
    return { whole.first + row * (height + kRowGap), height };
}

/// The width a column that keeps its widest form takes (#855): `needed` is what its bars need
/// now, `widest` what it had, and it does not shrink while a bar is shown, so a picture beside
/// it does not move when the labels of a layer are narrower than the layer before (`704` after
/// `2.20e+09`). With no bar the column is empty and the next bar starts afresh.
inline int steadyColumnWidth(int needed, int widest)
{
    return needed <= 0 ? 0 : std::max(needed, widest);
}

/// The bar's ticks over `valueAt` (position 0 bottom, 1 top to value): five
/// labelled values at the quarters, in the one notation of tickLabels(). The places are even
/// along the bar for every stretch, each labelled with the data value there; where a stretch
/// bunches the values so that two ticks read alike, the later of them is left out rather than
/// written out to digits nobody reads (a power stretch, #883); the top end always keeps a tick.
inline QVector<QPair<double, QString>> scaleTicks(const std::function<double(double)> &valueAt)
{
    const QVector<double> at{ 0.0, 0.25, 0.5, 0.75, 1.0 };
    QVector<double> values;
    for (const double u : at)
        values << valueAt(u);
    const QStringList labels = tickLabels(values);
    QVector<QPair<double, QString>> ticks;
    for (int i = 0; i < at.size(); ++i) {
        if (!ticks.isEmpty() && ticks.last().second == labels[i]) {
            // The top of the bar keeps its label: it takes the place of the tick it repeats.
            if (i == at.size() - 1)
                ticks.last().first = at[i];
            continue;
        }
        ticks << qMakePair(at[i], labels[i]);
    }
    // A bar over no range at all (every value alike) keeps its one label in the middle.
    if (ticks.size() == 1)
        ticks.first().first = 0.5;
    return ticks;
}

/// "threshold 0.1", with "< Min" or "> Max" when the threshold lies outside the
/// range the bar spans (the volume is then drawn in the end colour).
///
/// The threshold lives in a float field and Min..Max in doubles: a threshold the
/// view took from Min itself (the default mask starts there, #769) reads back a
/// float step off it, and must not be called outside the bar for that. Two float
/// steps of the end it is compared with are within the bar (each end has its own,
/// so a wide range does not widen the other end's).
///
/// @p startsAtMask: the threshold is the default mask's start value (#769). The
/// mask, not a cut, selects the voxels then, and the backend's colour range is
/// clamped to the data's while the start value is the mask's own lower bound, so
/// a start value under Min is how the view begins, not something to warn about.
inline QString thresholdCaption(double threshold, double lo, double hi, bool startsAtMask = false)
{
    QString caption = QStringLiteral("threshold %1").arg(QString::number(threshold, 'g', 3));
    constexpr double kTwoFloatSteps = 2.4e-7;
    if (threshold < lo - kTwoFloatSteps * std::abs(lo)) {
        if (!startsAtMask)
            caption += QStringLiteral(" < Min");
    } else if (threshold > hi + kTwoFloatSteps * std::abs(hi))
        caption += QStringLiteral(" > Max");
    return caption;
}

// ---- the plot block of a 2-D view (#846) ------------------------------------------------------
// A pane holds the block [left axis labels | picture | gap | colour bars] horizontally and
// [picture + bottom axis labels] vertically. The block is centred in the pane, so the margins on
// opposite sides are equal and the bars stand a fixed distance from the picture, wherever the
// pane is wide or tall (the bars used to be pinned to the pane's right edge, and the picture
// centred in what was left, which left a wide empty gap between them). All numbers are in one
// unit (device pixels in the render windows), y runs up as in a renderer.

/// The room a pane keeps around its picture: the axis labels left and below, the bars' strip
/// right, a margin above.
struct PlotGutter
{
    double left = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    double top = 0.0;
};

/// Where the picture lands (the "data area").
struct PlotRect
{
    bool valid = false;
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

/// Where a picture of `imageW` x `imageH` (any unit, aspect only) lands in a pane
/// `paneW` x `paneH` with `g` around it: as large as the scarcer axis allows, centred in the
/// room the gutter leaves. The one formula the camera fit and the overlays share
/// (CubeGeom::dataAreaFor); invalid in a pane too small to hold the picture.
inline PlotRect fitInGutter(double paneW, double paneH, const PlotGutter &g, double imageW,
                            double imageH)
{
    PlotRect r;
    const double innerW = paneW - g.left - g.right;
    const double innerH = paneH - g.bottom - g.top;
    if (paneW <= 0.0 || paneH <= 0.0 || innerW < 16.0 || innerH < 16.0)
        return r;
    const double w = std::max(imageW, 1e-9);
    const double h = std::max(imageH, 1e-9);
    const double perPixel = std::max(w / (innerW - 2.0), h / (innerH - 2.0));
    r.valid = true;
    r.width = w / perPixel;
    r.height = h / perPixel;
    r.x = g.left + (innerW - r.width) / 2.0;
    r.y = g.bottom + (innerH - r.height) / 2.0;
    return r;
}

/// What is drawn beyond the picture's own edges, in the gutter's pixels: the axis column to the
/// left (labels and rotated title, as far as they are drawn), the labels and title below, and
/// half a label above (the top tick's text is centred on the picture's top edge). The gutter only
/// RESERVES room for these; it is the drawn extent that the margins of the block are made of.
struct BlockReach
{
    double left = 0.0;
    double bottom = 0.0;
    double top = 0.0;
};

/// The shift across (right is positive) that centres the block of a gutter whose labels reach
/// less (or more) than it reserves. Used on its own by the image window's panels (they move the
/// plot across by it and the gutter down by `blockDownShift`) and by `centredPlotBlock`.
/// The block is [left reach + picture + bars] across and [picture + bottom reach] down, with
/// `bottomReserve` (a control along the pane's bottom, counted in `g.bottom`) left out. The
/// shift that equalises the margins does not depend on the picture's size:
///   across  d = (left reach - g.left + g.right - barsPart) / 2
///   down    d = (g.top - (g.bottom - reserve) + bottom reach - top reach) / 2
/// and is held where the labels and bars still lie inside the pane; a pane that cannot hold
/// them is not shifted.
inline double blockAlongShift(const PlotGutter &g, double barsPart, double leftReach)
{
    const double bars = std::max(0.0, barsPart);
    const double along = (leftReach - g.left + g.right - bars) / 2.0;
    const double low = leftReach - g.left;   // the labels stay in the pane
    const double high = g.right - bars;      // the bars too
    return low <= high ? std::clamp(along, low, high) : 0.0;
}

/// The same for the vertical shift of the box (down is positive).
inline double blockDownShift(const PlotGutter &g, double bottomReach, double topReach,
                             double bottomReserve)
{
    const double down = (g.top - (g.bottom - bottomReserve) + bottomReach - topReach) / 2.0;
    const double low = bottomReach + bottomReserve - g.bottom;
    const double high = g.top - topReach;
    return low <= high ? std::clamp(down, low, high) : 0.0;
}

/// `g` moved so that the picture it frames stands at the centre of the plot block. `barsPart` is
/// what the bars take right of the picture (the gap and their stack, not the column's right
/// margin; 0 for none). The picture was centred between the axis column and the whole right
/// strip, and the strip's margin and any room beyond the bars are empty: the box between the
/// gutters keeps its size and moves by half of that, towards the bars, and by half of the top
/// margin down, so the block [axis labels + picture + bars] and [picture + bottom labels] have
/// equal margins on opposite sides. The room is not taken from the bars (a pane too narrow for
/// them keeps its gutter). `reach` is what is drawn beyond the picture (BlockReach) and
/// `bottomReserve` a control along the pane's bottom, counted in `g.bottom`, left out.
inline PlotGutter centredPlotBlock(const PlotGutter &g, double barsPart, const BlockReach &reach,
                                   double bottomReserve = 0.0)
{
    PlotGutter c = g;
    const double along = blockAlongShift(g, barsPart, reach.left);
    c.left += along;
    c.right -= along;
    const double down = blockDownShift(g, reach.bottom, reach.top, bottomReserve);
    c.bottom += down;
    c.top -= down;
    return c;
}

/// The gutter's own room taken as the labels' reach (what a pane without measured labels has).
inline PlotGutter centredPlotBlock(const PlotGutter &g, double barsPart)
{
    return centredPlotBlock(g, barsPart, { g.left, g.bottom, 0.0 });
}

/// The padding inside a bar's widget, left and right of what it draws: the colour strip starts
/// `pad` in, and its labels end `pad` before the widget's edge.
inline int barPad(bool slim)
{
    return slim ? kSlimPad : kPad;
}

/// What the bars take right of the picture, as drawn: the gap to the colour strip, then the
/// stack's `reach` less the padding at both ends (the strip starts, and the labels end, inside
/// the widget). The figure the block's margins are made of.
inline double barsPartDrawn(double gap, double reach, int pad)
{
    return std::max(gap, gap + reach - 2.0 * pad);
}

/// How far from the pane's right edge the bars' right edge stands so that the stack `reach` wide
/// (its furthest bar edge from its own right edge) begins `gap` right of the picture, which ends
/// at `imageRight`. Never negative: the bars stay in the pane. The widget of a bar starts `pad`
/// before its colour strip, so `gap` is taken from the strip: the stack stands `gap - pad` from
/// the picture.
inline double barRightInset(double paneW, double imageRight, double gap, double reach, int pad = 0)
{
    return std::max(0.0, paneW - (imageRight + std::max(0.0, gap - pad) + reach));
}

/// Whether the window's own bar (the master layer's) stands in the strip beside the image. It
/// is the bar of the plain view only: a blend has one bar per channel and the panels one per
/// panel, and the single bar beside them would repeat one of those (#916).
inline bool masterBarShown(int channelBars, int panelBars)
{
    return channelBars <= 0 && panelBars <= 0;
}

} // namespace visivo::colourbar

namespace visivo::isolegend {
/// How many of `total` level rows fit in `room` pixels of rows of `rowHeight`.
/// When not all fit, one row of the room goes to the "+N more" line; when not
/// even that line fits, -1: the legend is not drawn at all.
inline int rowsThatFit(int total, int room, int rowHeight)
{
    if (total <= 0 || rowHeight <= 0)
        return 0;
    const int fit = std::max(0, room / rowHeight);
    if (fit >= total)
        return total;
    return fit >= 1 ? fit - 1 : -1;
}

/// How much of a row the legend keeps when the strip is short of room: every column (value and
/// opacity), the value alone, or no legend at all (the levels are in the Inspector).
enum class Form { Full, Compact, Hidden };

/// The strip (bars and legend together) takes at most this share of the pane's width, so a
/// narrow pane keeps its picture.
inline constexpr double kStripShare = 0.5;

/// Where the legend stands in the colour-bar strip of a pane `paneW` wide: left of the bars,
/// which reach `barsReach` from the strip's right edge (0 with none), kBarGap clear of them.
struct Placement
{
    Form form = Form::Hidden;
    int rightOffset = 0;   ///< from the strip's right edge, past the margin, to the legend's right edge
    int width = 0;         ///< 0 when hidden
    int margin = colourbar::kColumnMargin;   ///< from the strip's right edge to the first bar
};

/// The legend's place and form: the fullest of `fullW` and `compactW` (its widths) whose strip,
/// as ColourBarColumn::widthNeeded makes it (gap to the data, reach, margin), stays within
/// kStripShare of the pane. Never over the bars: the offset starts past their reach. With `slim`
/// bars the strip keeps their tighter gap and margin, and so does the legend.
inline Placement place(int paneW, int barsReach, int fullW, int compactW, bool slim = false)
{
    const int offset = barsReach > 0 ? barsReach + colourbar::kBarGap : 0;
    const int margin = slim ? colourbar::kSlimMargin : colourbar::kColumnMargin;
    const int gap = slim ? colourbar::kSlimGap : colourbar::kDataGap;
    const int allowed = static_cast<int>(paneW * kStripShare);
    const auto stripFor = [=](int w) { return gap + offset + w + margin; };
    Placement p;
    p.margin = margin;
    if (fullW > 0 && stripFor(fullW) <= allowed) {
        p.form = Form::Full;
        p.width = fullW;
    } else if (compactW > 0 && stripFor(compactW) <= allowed) {
        p.form = Form::Compact;
        p.width = compactW;
    } else {
        return Placement{ Form::Hidden, 0, 0, margin };
    }
    p.rightOffset = offset;
    return p;
}
} // namespace visivo::isolegend
