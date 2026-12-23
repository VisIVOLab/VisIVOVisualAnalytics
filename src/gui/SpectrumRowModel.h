#ifndef SPECTRUMROWMODEL_H
#define SPECTRUMROWMODEL_H

// Pure rules of the cube window's spectrum row (#843): the full-width pane under the 1 / 2 / 4
// pane grid that holds the live spectrum and the kept ones. Header-only and free of Qt Widgets
// and VTK so the rules can be unit-tested: how the row's height starts and is remembered, how
// its curves are grouped into plots (Layered / Tabs, and the units that are never drawn on one
// axis), which curve of a plot the Inspector's controls act on, and the token the saved layout
// keeps. One plot is on show at a time: a plot is a tab of the row, as in the 2-D window's Results
// row, so plots are never stacked. The widget side is vtkWindowCube_SpectrumRow.cpp (the row's chrome is PaneGrid's).

#include <QHash>
#include <QList>
#include <QString>
#include <QVector>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>

namespace visivo::spectrumrow {

/// How the row draws its curves: Layered puts the spectra that can share an axis in one plot
/// (the others get a tab each), Tabs gives every spectrum a tab of its own.
enum class Mode { Layered, Tabs };

inline QString modeLabel(Mode m) { return m == Mode::Tabs ? QStringLiteral("Tabs") : QStringLiteral("Layered"); }

inline QString modeToken(Mode m) { return m == Mode::Tabs ? QStringLiteral("tabs") : QStringLiteral("layered"); }

/// An unknown or empty token reads as Layered, the default. "split", what a layout saved
/// before Tabs wrote, is one plot per spectrum too: it reads as Tabs.
inline Mode modeFromToken(const QString &token)
{
    const QString t = token.trimmed();
    return t.compare(QStringLiteral("tabs"), Qt::CaseInsensitive) == 0
                    || t.compare(QStringLiteral("split"), Qt::CaseInsensitive) == 0
            ? Mode::Tabs
            : Mode::Layered;
}

// ── Height ────────────────────────────────────────────────────────────────────

/// The row starts at a quarter of the grid's height.
constexpr double kDefaultFraction = 0.25;
/// Never shorter than this (px): the row's own bar, a tab strip and a stats line take about
/// 110 of it, and the plot needs the rest for its title, tick labels and axis title; a row
/// dragged shut would read as a bug rather than as closed.
constexpr int kMinRowHeight = 200;
/// Never taller than this share of the grid: the panes above must stay usable, and they
/// give up the same height whichever layout they are in.
constexpr double kMaxFraction = 0.6;

/// A fraction that can be kept: a finite number inside the limits, else the default.
inline double sanitisedFraction(double fraction)
{
    if (!std::isfinite(fraction) || fraction <= 0.0)
        return kDefaultFraction;
    return std::clamp(fraction, 0.05, kMaxFraction);
}

/// The row's height (px) for a grid @p gridHeight tall (the panes and the row together) and
/// the share the user left it at. 0 for a grid that is not laid out yet. @p minHeight is the
/// floor: the common one, or a taller one when what the row holds needs more to stay readable.
inline int rowHeightFor(int gridHeight, double fraction, int minHeight = kMinRowHeight)
{
    if (gridHeight <= 0)
        return 0;
    const int wanted = int(std::lround(double(gridHeight) * sanitisedFraction(fraction)));
    const int most = std::max(1, int(std::lround(double(gridHeight) * kMaxFraction)));
    // The floor yields to the ceiling: a very short window must still have its panes.
    return std::min(std::max(wanted, minHeight), most);
}

/// The share to remember when the user dragged the divider so the row is @p rowHeight tall in
/// a grid @p gridHeight tall; @p previous when there is nothing to measure.
inline double fractionAfterDrag(int rowHeight, int gridHeight, double previous)
{
    if (gridHeight <= 0 || rowHeight <= 0)
        return sanitisedFraction(previous);
    return sanitisedFraction(double(rowHeight) / double(gridHeight));
}

// ── Plots ─────────────────────────────────────────────────────────────────────

/// One curve of the row, as far as the grouping is concerned. @p x and @p y name the axes
/// (the spectral axis, the unit of the value) in a form that compares equal when the two
/// curves can share an axis, and @p live marks the preview a running tool is drawing.
struct Curve
{
    QString id;
    QString x;
    QString y;
    bool live{ false };
    QString label;   ///< the spectrum's name, for its tab
    QString unit;    ///< the unit of its values as written ("Jy/beam"), for the tab of a unit group
};

/// The dataset z position of each of @p count channels of a spectrum that starts at @p origin and
/// steps by @p spacing (a cut of the cube; the whole cube is 0 and 1). The spectral axis maps
/// these positions to its own values.
inline QVector<double> channelPositions(int count, double origin, double spacing)
{
    QVector<double> out(std::max(count, 0));
    for (int i = 0; i < out.size(); ++i)
        out[i] = origin + i * spacing;
    return out;
}

/// The index of the entry of @p key nearest to @p value, -1 when @p key is empty or @p value is
/// not a number. A kept spectrum has one key per channel, so this is the channel under a click
/// on a plot whose own axis is not the cube's current one.
inline int nearestIndex(const QVector<double> &key, double value)
{
    if (key.isEmpty() || !std::isfinite(value))
        return -1;
    int best = 0;
    double bestDistance = std::abs(key[0] - value);
    for (int i = 1; i < key.size(); ++i) {
        const double d = std::abs(key[i] - value);
        if (d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

/// A unit written in any case, folded to one spelling so "Jy/Beam" and "Jy/beam" are one unit.
/// The case of an SI prefix on a base unit is kept ("MJy/sr" is not "mJy/sr": they differ by
/// 10^9), so only the other letters are lower-cased.
inline QString foldUnitCase(const QString &unit)
{
    static const QHash<QString, QString> baseUnits{
        { QStringLiteral("jy"), QStringLiteral("Jy") }, { QStringLiteral("hz"), QStringLiteral("Hz") },
        { QStringLiteral("pc"), QStringLiteral("pc") }, { QStringLiteral("k"), QStringLiteral("K") },
        { QStringLiteral("w"), QStringLiteral("W") },   { QStringLiteral("ev"), QStringLiteral("eV") },
        { QStringLiteral("yr"), QStringLiteral("yr") } };
    QString out;
    qsizetype i = 0;
    while (i < unit.size()) {
        if (!unit[i].isLetter()) {
            out += unit[i++];
            continue;
        }
        qsizetype end = i;
        while (end < unit.size() && unit[end].isLetter())
            ++end;
        const QString word = unit.mid(i, end - i);
        const QChar first = word[0];
        const bool bigPrefix = first == QLatin1Char('M') || first == QLatin1Char('G')
                || first == QLatin1Char('T');
        const QString base = word.size() > 1 && bigPrefix ? baseUnits.value(word.mid(1).toLower())
                                                          : QString();
        out += !base.isEmpty() ? QString(first) + base : word.toLower();
        i = end;
    }
    return out;
}

/// What is in the last pair of parentheses of an axis title ("Intensity (Jy/beam)" ->
/// "Jy/beam"), as written and trimmed: for showing. Empty when the title names none.
inline QString writtenUnitOfAxisTitle(const QString &title)
{
    const qsizetype close = title.lastIndexOf(QLatin1Char(')'));
    const qsizetype open = close > 0 ? title.lastIndexOf(QLatin1Char('('), close) : -1;
    if (open < 0 || close < open)
        return {};
    return title.mid(open + 1, close - open - 1).trimmed();
}

/// The unit of a value axis title for comparing ("Intensity (Jy/beam)" -> "jy/beam"), empty
/// when the title names none ("Mean value"). Folded by foldUnitCase, so "Jy/Beam" and
/// "Jy/beam" are one unit but "MJy/sr" and "mJy/sr" are two.
inline QString unitOfAxisTitle(const QString &title)
{
    return foldUnitCase(writtenUnitOfAxisTitle(title));
}

/// @p title with the unit in its last pair of parentheses replaced by @p newUnit ("Mean value
/// (mK)" -> "Mean value (K)"); a title that names none is returned as it is.
inline QString retitleUnit(const QString &title, const QString &newUnit)
{
    const qsizetype close = title.lastIndexOf(QLatin1Char(')'));
    const qsizetype open = close > 0 ? title.lastIndexOf(QLatin1Char('('), close) : -1;
    if (open < 0 || close < open)
        return title;
    return title.left(open + 1) + newUnit + title.mid(close);
}

/// The x key of a curve: the spectral axis its title names, or the cube's own when it names none.
/// Plots on one key share an x axis, and the channel cursor is drawn only on the key that is the
/// cube's current one.
inline QString curveX(const QString &xTitle, const QString &cubeAxis)
{
    return xTitle.isEmpty() ? cubeAxis : xTitle;
}

/// The y key of a curve: the unit the product was recorded in (when it says), else the unit its
/// value-axis title names, else the cube's own.
inline QString curveY(const QString &recordedUnit, const QString &yTitle, const QString &cubeUnit)
{
    const QString unit = !recordedUnit.isEmpty() ? recordedUnit : unitOfAxisTitle(yTitle);
    return unit.isEmpty() ? cubeUnit : unit;
}

/// Show as changed the brightness unit by @p factor (new = old x factor), from @p fromUnit to
/// @p toUnit as written ("mK", "K"). A spectrum recorded in the old unit (by its recorded unit, else
/// its title, else the cube's own) is brought to the new one: values, value-axis title and recorded
/// unit. One recorded in another unit is left alone. True when it was rescaled.
inline bool rescaleRecorded(QVector<double> &values, QString &yTitle, QString &recordedUnit,
                            double factor, const QString &fromUnit, const QString &toUnit)
{
    const QString from = foldUnitCase(fromUnit);
    if (from.isEmpty() || !(factor > 0.0) || !std::isfinite(factor)
        || curveY(recordedUnit, yTitle, from) != from)
        return false;
    for (double &v : values)
        v *= factor;
    yTitle = retitleUnit(yTitle, toUnit);
    if (!recordedUnit.isEmpty())
        recordedUnit = foldUnitCase(toUnit);
    return true;
}

/// What a plot of the row is, for comparing the layout a set of curves would have with the one on
/// screen: the products it draws (main curve first, the rest in any order) and its x key.
struct PlotSig
{
    QStringList ids;
    QString primary;
    QString x;
};

/// The plot that keeps the focus when the plots are laid out again: the one that now holds the
/// spectrum (@p focusedId) the focused plot had as its main curve, else (it left) the plot now at
/// the old index, clamped. A tab removed before the focused one shifts every index after it, so
/// the index alone would move the focus to a neighbour.
inline int focusPlotOf(const QList<PlotSig> &plots, const QString &focusedId, int oldIndex)
{
    if (plots.isEmpty())
        return 0;
    if (!focusedId.isEmpty())
        for (int i = 0; i < plots.size(); ++i)
            if (plots[i].ids.contains(focusedId))
                return i;
    return std::clamp(oldIndex, 0, int(plots.size()) - 1);
}

/// The least a lone plot is made to be tall when the user squeezes the row (px): it scrolls then.
constexpr int kMinLonePlotHeight = 124;
/// What the plot that shows the x axis needs on top of that, for the tick labels and the title.
constexpr int kXAxisAllowance = 40;
/// The curve (the plot area between the axes) a spectrum is given when the row opens (px).
constexpr int kMinCurveHeight = 110;
/// What a lone plot spends around its plot area: the title, the tick labels and the axis title.
constexpr int kPlotFurniture = 100;
/// What a stacked plot spends around its plot area (a one-line title; its x axis, when it
/// shows one, is kXAxisAllowance on top).
constexpr int kStackedFurniture = 20;

/// The height (px) a lone plot is opened at, its own header and footer not counted.
constexpr int kLonePlotHeight = kMinCurveHeight + kPlotFurniture;

/// The plot area (px) left in a plot widget @p plotHeight tall.
inline int curveHeightIn(int plotHeight, bool stacked, bool showsX)
{
    const int furniture = stacked ? kStackedFurniture + (showsX ? kXAxisAllowance : 0) : kPlotFurniture;
    return std::max(0, plotHeight - furniture);
}

/// How many value ticks a plot area @p areaHeight tall can carry without the labels touching
/// (one per ~30 px), never more than the @p base the plot has when it is roomy, never fewer
/// than two.
inline int yTickCountFor(int areaHeight, int base)
{
    return std::clamp(areaHeight / 30, 2, std::max(2, base));
}

/// Whether the value ticks are written short ("1.5e+05" rather than "150000") on a plot area
/// @p areaHeight tall: the long form is a handful of characters wider and, on a short axis, is
/// what makes neighbouring labels print over each other.
inline bool shortTickLabels(int areaHeight) { return areaHeight < 200; }

/// The colours the kept spectra take, in order, as r, g, b (ProfileWidget::pinColour wraps
/// after the last).
inline constexpr std::array<std::array<int, 3>, 8> kPinPalette{ {
        { 255, 158, 32 },    // orange
        { 53, 196, 106 },    // green
        { 226, 86, 200 },    // magenta
        { 229, 208, 32 },    // yellow
        { 64, 208, 208 },    // cyan
        { 229, 80, 60 },     // red
        { 150, 130, 255 },   // violet
        { 120, 200, 120 },   // lime
} };

/// The colour of the fit's total curve as r, g, b: the plot's ink (white on a dark plot, near
/// black on a light one), which no kept spectrum takes. An orange one was read as the first
/// kept spectrum (#1026).
inline std::array<int, 3> fitTotalRgb(bool darkPlot)
{
    return darkPlot ? std::array<int, 3>{ 240, 240, 240 } : std::array<int, 3>{ 25, 25, 25 };
}

/// Whether the legend stands beside a plot @p plotHeight tall rather than inside it: inside, on
/// a short plot, it covers the curves. Two thresholds so the room the legend takes cannot flip
/// the answer back.
inline bool legendBesidePlot(int plotHeight, bool wasBeside)
{
    constexpr int kEnterBelow = 300;
    constexpr int kLeaveAbove = 340;
    return wasBeside ? plotHeight < kLeaveAbove : plotHeight < kEnterBelow;
}

/// The row's own floor (px): what its bar, the hint line, the plot's header and the first plot
/// (@p firstPlotHeight, its x axis counted) need, never less than the common floor.
inline int rowFloorFor(int barHeight, int hintHeight, int chromeHeight, int firstPlotHeight)
{
    return std::max(kMinRowHeight, barHeight + hintHeight + chromeHeight + firstPlotHeight);
}

/// The value axis title of a stacked plot, as short as it can be: the unit in the last pair of
/// parentheses ("Intensity (Jy/beam)" -> "Jy/beam", case kept), or the whole title when it has
/// none. A rotated "Intensity (Jy/beam)" is longer than a plot a few dozen pixels tall.
inline QString shortYLabel(const QString &title)
{
    const qsizetype close = title.lastIndexOf(QLatin1Char(')'));
    const qsizetype open = close > 0 ? title.lastIndexOf(QLatin1Char('('), close) : -1;
    if (open < 0 || close < open)
        return title;
    const QString unit = title.mid(open + 1, close - open - 1).trimmed();
    return unit.isEmpty() ? title : unit;
}

/// The curves of the row as plots: each plot is a list of indexes into @p curves, in the
/// order the curves were added, and each is a tab of the row. Layered puts every curve in one
/// plot, except that curves that cannot share an axis (another unit of the value, or another
/// spectral axis) are never drawn on one: they go to a tab of their own, even here. Tabs gives
/// each curve its own tab.
inline QList<QList<int>> plotGroups(const QList<Curve> &curves, Mode mode)
{
    QList<QList<int>> groups;
    for (int i = 0; i < curves.size(); ++i) {
        if (mode == Mode::Layered) {
            bool placed = false;
            for (QList<int> &g : groups) {
                const Curve &first = curves[g.first()];
                if (first.x == curves[i].x && first.y == curves[i].y) {
                    g.push_back(i);
                    placed = true;
                    break;
                }
            }
            if (placed)
                continue;
        }
        groups.push_back({ i });
    }
    return groups;
}

/// True when Layered had to give tabs to what it was asked to layer: the row shows more than
/// one plot for the units' sake, not the user's. Drives the row's header text.
inline bool tabbedByUnits(const QList<Curve> &curves, Mode mode)
{
    return mode == Mode::Layered && plotGroups(curves, mode).size() > 1;
}

/// The curve of a plot the Inspector's controls (fit, smoothing, export) act on, and the
/// one drawn as the plot's main curve: the live preview when the plot has one (it is what
/// the running tool is about), else the first added. Index into @p group's entries, -1 for an
/// empty group.
inline int primaryOfGroup(const QList<Curve> &curves, const QList<int> &group)
{
    if (group.isEmpty())
        return -1;
    for (int k = 0; k < group.size(); ++k)
        if (curves[group[k]].live)
            return k;
    return 0;
}

/// The name of the tab of plot @p group among @p groups. In Tabs it is the spectrum's own name.
/// In Layered a lone plot holds everything, so it has no unit to name: its main curve's name,
/// or the count when it layers several; when the units split the curves, a tab is named by its
/// unit ("Jy/beam"), with the spectral axis added when two tabs share a unit and the count
/// of spectra when it holds several.
inline QString groupTitle(const QList<Curve> &curves, const QList<QList<int>> &groups, int group,
                          Mode mode)
{
    if (group < 0 || group >= groups.size() || groups[group].isEmpty())
        return {};
    const QList<int> &g = groups[group];
    const Curve &main = curves[g[std::max(0, primaryOfGroup(curves, g))]];
    const QString own = main.label.isEmpty() ? main.id : main.label;
    if (mode == Mode::Tabs)
        return own;
    const QString count = g.size() > 1 ? QStringLiteral(" (%1)").arg(g.size()) : QString();
    if (groups.size() == 1)
        return g.size() > 1 ? QStringLiteral("%1 spectra").arg(g.size()) : own;
    QString title = main.unit.isEmpty() ? own : main.unit;
    if (!main.unit.isEmpty())
        for (int other = 0; other < groups.size(); ++other)
            if (other != group && !groups[other].isEmpty()
                && curves[groups[other].first()].unit == main.unit) {
                title += QStringLiteral(" \u00B7 ") + main.x;   // the same unit on another axis
                break;
            }
    return title + count;
}

/// The titles of all the plots' tabs, in the order of the plots.
inline QStringList tabTitles(const QList<Curve> &curves, const QList<QList<int>> &groups, Mode mode)
{
    QStringList out;
    for (int g = 0; g < groups.size(); ++g)
        out << groupTitle(curves, groups, g, mode);
    return out;
}

/// What the row's grouping depends on in the cube's own spectral axis: its title and unit.
inline QString axisKey(const QString &title, const QString &unit)
{
    return title + QLatin1Char('|') + unit;
}

/// Whether the plots have to be laid out again because the cube's spectral axis is another one
/// than the one they were grouped under. The axis UI refreshes on every slice (animation, drag),
/// so this is the gate that keeps those from rebuilding the row and resetting its zoom.
inline bool regroupNeeded(const QString &groupedUnder, const QString &now) { return groupedUnder != now; }

/// The index of the plot holding curve @p id, -1 if it is in none.
inline int groupOf(const QList<Curve> &curves, const QList<QList<int>> &groups, const QString &id)
{
    for (int g = 0; g < groups.size(); ++g)
        for (int i : groups[g])
            if (curves[i].id == id)
                return g;
    return -1;
}

inline QList<PlotSig> plotSignatures(const QList<Curve> &curves, const QList<QList<int>> &groups)
{
    QList<PlotSig> out;
    for (const QList<int> &g : groups) {
        PlotSig s;
        const int primaryAt = primaryOfGroup(curves, g);
        for (int i : g)
            s.ids << curves[i].id;
        s.ids.sort();
        if (primaryAt >= 0) {
            s.primary = curves[g[primaryAt]].id;
            s.x = curves[g[primaryAt]].x;
        }
        out << s;
    }
    return out;
}

/// True when the plots on screen already are @p wanted. A curve whose axis title changed (the
/// live spectrum, drawn again on another spectral axis) is NOT the same plot: its x key, which
/// the channel cursor is tied to, is stale.
inline bool layoutMatches(const QList<PlotSig> &onScreen, const QList<PlotSig> &wanted)
{
    if (onScreen.size() != wanted.size())
        return false;
    for (int i = 0; i < wanted.size(); ++i) {
        QStringList have = onScreen[i].ids, want = wanted[i].ids;
        have.sort();
        want.sort();
        if (have != want || onScreen[i].primary != wanted[i].primary
            || onScreen[i].x != wanted[i].x)
            return false;
    }
    return true;
}

/// Distinct curve colours of a layered plot (hex), the live preview's blue first. Cycles.
inline QString curveColour(int index)
{
    static const char *const kColours[] = { "#00AAFF", "#FF9F1C", "#2EC4B6", "#E71D36",
                                            "#C77DFF", "#9BC53D", "#F4D35E", "#EE6C93" };
    constexpr int n = int(sizeof(kColours) / sizeof(kColours[0]));
    return QString::fromLatin1(kColours[((index % n) + n) % n]);
}

// ── What the header says ──────────────────────────────────────────────────────

/// The probe's live spectrum is following the mouse, held at its pixel by a click, or already
/// kept as a product.
enum class ProbeState { Live, Held, Kept };

/// The header text of the live probe spectrum, the same for a pane's qualifier and the row's.
/// "Held" is the frozen probe: the word "pinned" is left to Keep (+), which keeps a curve.
inline QString probeStateText(ProbeState state, int px, int py, const QString &keptAs = QString())
{
    const QString pixel = QStringLiteral("pixel (%1, %2)").arg(px).arg(py);
    switch (state) {
    case ProbeState::Live:
        return pixel + QStringLiteral("  \u00B7  \U0001F7E2 live");
    case ProbeState::Kept:
        return pixel + QStringLiteral("  \u00B7  \U0001F4BE saved as %1").arg(keptAs);
    case ProbeState::Held:
        break;
    }
    return QStringLiteral("\U0001F512 held at %1  \u00B7  click the slice to resume tracking").arg(pixel);
}

/// Which live curve a row holds or acts on: the probe's spectrum of a pixel, or the selected
/// region's.
enum class LiveKind { None, Probe, Region };

/// What Keep (+) in the row header keeps right now.
struct KeepChoice
{
    LiveKind kind{ LiveKind::None };   ///< None: the button is off
    bool enabled() const { return kind != LiveKind::None; }
};

/// The curve Keep (+) acts on. It keeps a LIVE curve that the row shows, never a spectrum that
/// is already kept (that would copy it) and never an old probe whose curve is not on screen.
///  - @p selectedLive: the live kind the selected plot draws as its main curve, None for a kept one.
///  - @p probeInRow / @p probeHasCurve: the live probe spectrum is in the row, and there is a
///    probed curve that is not kept yet (a kept one is not offered again).
///  - @p regionInRow / @p regionKeepable: the live region spectrum is in the row, and its region
///    can be analysed now and its spectrum is not already kept.
/// The selected plot's own live curve wins; otherwise the probe, then the region.
inline KeepChoice keepChoice(LiveKind selectedLive, bool probeInRow, bool probeHasCurve,
                             bool regionInRow, bool regionKeepable)
{
    const bool probe = probeInRow && probeHasCurve;
    const bool region = regionInRow && regionKeepable;
    if (selectedLive == LiveKind::Region && region)
        return { LiveKind::Region };
    if (selectedLive == LiveKind::Probe && probe)
        return { LiveKind::Probe };
    if (probe)
        return { LiveKind::Probe };
    if (region)
        return { LiveKind::Region };
    return {};
}

/// The same numbers: blank channels (NaN) match each other, and a rounding of the last digits
/// does not make a different curve (a unit switch rescales the kept copy by a factor).
inline bool sameCurve(const QVector<double> &a, const QVector<double> &b)
{
    // Blank channels are NaN and NaN != NaN; a unit switch rescales the kept copy by a factor, so
    // a fresh reading is equal only to rounding.
    if (a.size() != b.size())
        return false;
    for (qsizetype i = 0; i < a.size(); ++i) {
        const bool na = std::isnan(a[i]), nb = std::isnan(b[i]);
        if (na != nb)
            return false;
        if (!na && std::abs(a[i] - b[i]) > 1e-6 * std::max(std::abs(a[i]), std::abs(b[i])))
            return false;
    }
    return true;
}

/// Whether a kept product (taken at @p keptPx, @p keptPy with @p keptValues) is the curve probed
/// at @p px, @p py: the same pixel and the same numbers. Keep (+) is off for such a curve, however
/// often and in whatever order pixels are probed (pixel A kept, B probed, A again: still kept),
/// and a product that is removed stops counting.
inline bool isKeptCopy(int px, int py, const QVector<double> &values, int keptPx, int keptPy,
                       const QVector<double> &keptValues)
{
    return px >= 0 && py >= 0 && px == keptPx && py == keptPy && sameCurve(values, keptValues);
}

/// The one line shown while the row holds a single live curve: how to get a second one. Empty
/// when the row has more than one curve or the one it has is a kept product.
inline QString keepHint(int curveCount, LiveKind onlyCurve)
{
    if (curveCount != 1)
        return {};
    switch (onlyCurve) {
    case LiveKind::Probe:
        return QStringLiteral("Keep this spectrum (+), then click another pixel to compare. "
                              "Region spectra are added too.");
    case LiveKind::Region:
        return QStringLiteral("Keep this region's spectrum (+), then select another region to compare. "
                              "Pixel spectra are added too.");
    case LiveKind::None:
        break;
    }
    return {};
}

// ── Saved layout ──────────────────────────────────────────────────────────────

/// What the saved layout keeps of the row: whether it was open, its share of the grid and
/// how it draws. The spectra themselves are session products and are not saved.
struct State
{
    bool open{ false };
    double fraction{ kDefaultFraction };
    Mode mode{ Mode::Layered };

    bool operator==(const State &o) const
    {
        return open == o.open && std::abs(fraction - o.fraction) < 1e-6 && mode == o.mode;
    }
};

/// "open|0.25|split". Empty for the default state of a closed row, so a layout that never
/// had a row reads exactly as one saved before the row existed.
inline QString encodeState(const State &s)
{
    if (!s.open && s.mode == Mode::Layered && std::abs(sanitisedFraction(s.fraction) - kDefaultFraction) < 1e-6)
        return {};
    return QStringLiteral("%1|%2|%3")
            .arg(s.open ? QStringLiteral("open") : QStringLiteral("closed"),
                 QString::number(sanitisedFraction(s.fraction), 'f', 4), modeToken(s.mode));
}

/// The state of a token; anything missing or garbled reads as the default (closed, a
/// quarter, Layered), which is also what a layout saved before the row gives.
inline State decodeState(const QString &token)
{
    const QStringList parts = token.split(QLatin1Char('|'));
    bool ok = false;
    const double f = parts.size() == 3 ? parts[1].toDouble(&ok) : 0.0;
    if (!ok)
        return State{};   // a token we did not write: all of it is the default, not half of it
    State s;
    s.open = parts[0] == QStringLiteral("open");
    s.fraction = sanitisedFraction(f);
    s.mode = modeFromToken(parts[2]);
    return s;
}

} // namespace visivo::spectrumrow

#endif // SPECTRUMROWMODEL_H
