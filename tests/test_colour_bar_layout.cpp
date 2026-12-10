#include "TestColourBarLayout.h"

#include "gui/ColourBarLayout.h"

#include <QtTest>

#include <cmath>

using namespace Qt::Literals::StringLiterals;
namespace cb = visivo::colourbar;

void TestColourBarLayout::barIsAsWideAsItsWidestText()
{
    const int reserve = 100;
    // Labels wider than the title: the strip, the tick and the labels.
    QCOMPARE(cb::barWidth(60, 20, 0, 0, reserve),
             std::max(cb::kPad + cb::kSwatchWidth + cb::kTickLength + 4 + 60 + cb::kPad,
                      cb::kPad + reserve + cb::kPad));
    // A long title widens the bar past the reserved caption.
    QCOMPARE(cb::barWidth(10, 400, 0, 0, reserve), cb::kPad + 400 + cb::kPad);
    // So does a note.
    QCOMPARE(cb::barWidth(10, 20, 300, 0, reserve), cb::kPad + 300 + cb::kPad);
}

void TestColourBarLayout::barKeepsRoomForTheLongestCaption()
{
    // The width does not change with the caption's own text, as long as that is
    // shorter than the reserve: the bar does not shift as the threshold moves.
    QCOMPARE(cb::barWidth(30, 10, 0, 40, 120), cb::barWidth(30, 10, 0, 90, 120));
    QCOMPARE(cb::barWidth(30, 10, 0, 0, 120), cb::barWidth(30, 10, 0, 90, 120));
}

void TestColourBarLayout::captionWithoutBarIsOneRowPerSentence()
{
    // The statement of a view with no colour bar (#732): the sentence, then the kernel.
    const QString note = QStringLiteral(
            "SPH reconstruction (kernel width, 3-D light) \u00B7 kernel: cubic spline M4 (assumed)");
    const QStringList rows = cb::captionRows(note);
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.at(0), QStringLiteral("SPH reconstruction (kernel width, 3-D light)"));
    QCOMPARE(rows.at(1), QStringLiteral("kernel: cubic spline M4 (assumed)"));
    // A sentence without a kernel is one row; no note, no row.
    QCOMPARE(cb::captionRows(QStringLiteral("visual smoothing (Gaussian, adaptive width)")).size(), 1);
    QVERIFY(cb::captionRows(QString()).isEmpty());
}

void TestColourBarLayout::slimCaptionWrapsAtSpaces()
{
    // One pixel per character: rows break at spaces, never wider than the limit, and a word
    // longer than the limit stays whole.
    const auto advance = [](const QString &text) { return int(text.size()); };
    const QStringList rows = cb::wrapRows(
            { QStringLiteral("SPH reconstruction (kernel, physical units)"),
              QStringLiteral("kernel: Wendland C6") },
            20, advance);
    QCOMPARE(rows, QStringList({ QStringLiteral("SPH reconstruction"),
                                 QStringLiteral("(kernel, physical"), QStringLiteral("units)"),
                                 QStringLiteral("kernel: Wendland C6") }));
    for (const QString &row : rows)
        QVERIFY(row.size() <= 20);
    QCOMPARE(cb::wrapRows({ QStringLiteral("antidisestablishment x") }, 5, advance),
             QStringList({ QStringLiteral("antidisestablishment"), QStringLiteral("x") }));
    QVERIFY(cb::wrapRows({}, 20, advance).isEmpty());
}

void TestColourBarLayout::captionGivesWayInANarrowView()
{
    // A 300 px caption strip, 140 px wrapped (#733): whole beside a wide single view, wrapped in
    // a half- or quarter-window pane, gone from a very narrow one.
    QCOMPARE(cb::captionFit(1300.0, 300.0, 140.0), cb::BarFit::Full);
    QCOMPARE(cb::captionFit(640.0, 300.0, 140.0), cb::BarFit::Slim);
    QCOMPARE(cb::captionFit(400.0, 300.0, 140.0), cb::BarFit::Hidden);
    // Never more than a quarter of the view.
    QCOMPARE(cb::captionFit(1199.0, 300.0, 140.0), cb::BarFit::Slim);
    // Not laid out yet: whole, until the view has a width.
    QCOMPARE(cb::captionFit(0.0, 300.0, 140.0), cb::BarFit::Full);
}

void TestColourBarLayout::barWithACaptionGivesWayInANarrowView()
{
    // A bar whose caption is a 325 px row (#734), 160 px with the caption wrapped, 80 px slim:
    // whole beside a wide view, then the caption wrapped, then the slim bar, then not at all.
    using F = cb::StripForm;
    QCOMPARE(cb::stripForm(1600.0, 325.0, 160.0, 80.0), F::Whole);
    // A 2-pane layout on a 1300 px window: a 650 px view allows 162 px.
    QCOMPARE(cb::stripForm(650.0, 325.0, 160.0, 80.0), F::Wrapped);
    // The 400 px view that left 73 px of picture (#734) allows 100 px: the slim bar.
    QCOMPARE(cb::stripForm(400.0, 325.0, 160.0, 80.0), F::Slim);
    QCOMPARE(cb::stripForm(300.0, 325.0, 160.0, 80.0), F::Hidden);
    // The edge of the quarter is inside it.
    QCOMPARE(cb::stripForm(640.0, 325.0, 160.0, 80.0), F::Wrapped);
    QCOMPARE(cb::stripForm(639.0, 325.0, 160.0, 80.0), F::Slim);
    // Never more than a quarter of the view, whatever the form.
    for (const double view : { 320.0, 400.0, 500.0, 650.0, 900.0, 1300.0, 1400.0 }) {
        const F f = cb::stripForm(view, 325.0, 160.0, 80.0);
        const double taken = f == F::Whole ? 325.0 : f == F::Wrapped ? 160.0 : f == F::Slim ? 80.0 : 0.0;
        QVERIFY2(taken <= cb::kCaptionShare * view, qPrintable(QString::number(view)));
    }
    // Not laid out yet: whole.
    QCOMPARE(cb::stripForm(0.0, 325.0, 160.0, 80.0), F::Whole);
    // A caption alone is the same rule with its wrapped form as its slim one.
    QCOMPARE(cb::captionFit(650.0, 325.0, 160.0), cb::BarFit::Slim);
}

void TestColourBarLayout::columnIsEmptyWithoutBars()
{
    // No bar, no strip: the data has the whole view.
    QCOMPARE(cb::columnWidth({}), 0);
}

void TestColourBarLayout::columnHoldsBarsSideBySide()
{
    const int one = cb::columnWidth({ 90 });
    QCOMPARE(one, cb::kDataGap + 90 + cb::kColumnMargin);
    // Two bars: both widths and one gap between them.
    const int two = cb::columnWidth({ 90, 110 });
    QCOMPARE(two, cb::kDataGap + 90 + cb::kBarGap + 110 + cb::kColumnMargin);
    QVERIFY(two > one);
    // Three, as the main bar and two fields.
    QCOMPARE(cb::columnWidth({ 90, 90, 90 }),
             cb::kDataGap + 270 + 2 * cb::kBarGap + cb::kColumnMargin);
}

void TestColourBarLayout::offsetsStartAtTheEdge()
{
    const QVector<int> widths{ 90, 110, 80 };
    const QVector<int> offsets = cb::offsetsFromRight(widths);
    QCOMPARE(offsets.size(), 3);
    QCOMPARE(offsets[0], 0);
    QCOMPARE(offsets[1], 90 + cb::kBarGap);
    QCOMPARE(offsets[2], 90 + cb::kBarGap + 110 + cb::kBarGap);
    // The last bar's reach is what the column is as wide as (less its gaps to
    // the data and the margin).
    QCOMPARE(cb::columnWidth(widths), cb::kDataGap + offsets[2] + 80 + cb::kColumnMargin);
}

void TestColourBarLayout::ticksAreFiveLabelledQuarters()
{
    const auto ticks = cb::scaleTicks([](double u) { return 10.0 * u; });
    QCOMPARE(ticks.size(), 5);
    QCOMPARE(ticks[0].first, 0.0);
    QCOMPARE(ticks[2].first, 0.5);
    QCOMPARE(ticks[4].first, 1.0);
    QCOMPARE(ticks[0].second, u"0"_s);
    QCOMPARE(ticks[2].second, u"5"_s);
    QCOMPARE(ticks[4].second, u"10"_s);
}

void TestColourBarLayout::ticksFollowTheScale()
{
    // A log bar over 1..10000: each label is its value, the position is the
    // quarter of the bar, and the labels are the one notation of tickLabels().
    const auto ticks = cb::scaleTicks([](double u) { return std::pow(10.0, 4.0 * u); });
    QCOMPARE(ticks.size(), 5);
    QVector<double> values;
    for (const auto &tick : ticks)
        values << std::pow(10.0, 4.0 * tick.first);
    QStringList expected = visivo::tickLabels(values);
    for (int i = 0; i < 5; ++i)
        QCOMPARE(ticks[i].second, expected[i]);
    QCOMPARE(ticks[0].second.toDouble(), 1.0);
    QCOMPARE(ticks[4].second.toDouble(), 10000.0);
    // A power scale (the bar's colours at t^2): the value at the middle is a quarter
    // of the way, not the half.
    const auto power = cb::scaleTicks([](double u) { return u * u * 8.0; });
    QCOMPARE(power[2].second.toDouble(), 2.0);
}

void TestColourBarLayout::thresholdCaptionSaysWhenOutsideTheRange()
{
    QCOMPARE(cb::thresholdCaption(0.25, 0.0, 1.0), u"threshold 0.25"_s);
    QCOMPARE(cb::thresholdCaption(-2.0, 0.0, 1.0), u"threshold -2 < Min"_s);
    QCOMPARE(cb::thresholdCaption(3.0, 0.0, 1.0), u"threshold 3 > Max"_s);
}

void TestColourBarLayout::aThresholdTakenFromMinIsNotBelowIt()
{
    // The default mask starts the threshold at the colour range's Min (#769): the
    // field keeps it as a float, Min is a double, and either side of it by a
    // float step must read as inside the bar. A real offset still reads outside.
    const double lo = -0.0623912345678;
    const double hi = 3.7;
    for (const double t : { double(float(lo)), double(std::nextafter(float(lo), -1.f)),
                            double(std::nextafter(float(lo), 1.f)) })
        QCOMPARE(cb::thresholdCaption(t, lo, hi), cb::thresholdCaption(lo, lo, hi));
    QVERIFY(!cb::thresholdCaption(double(std::nextafter(float(lo), -1.f)), lo, hi).contains(u"Min"_s));
    QVERIFY(cb::thresholdCaption(lo - 1e-3, lo, hi).endsWith(u"< Min"_s));
    QVERIFY(cb::thresholdCaption(hi + 1e-3, hi - 1., hi).endsWith(u"> Max"_s));
    // A wide range does not widen the slack at the other end.
    QCOMPARE(cb::thresholdCaption(0.0, 1.0, 1e8), u"threshold 0 < Min"_s);
    QCOMPARE(cb::thresholdCaption(1e8 + 100., -1.0, 1e8), u"threshold 1e+08 > Max"_s);
}

void TestColourBarLayout::slimBarKeepsTheStripAndThreeTicks()
{
    // No title, note or caption: the strip, its ticks and a little padding.
    QCOMPARE(cb::slimBarWidth(50),
             cb::kSlimPad + cb::kSwatchWidth + cb::kTickLength + 4 + 50 + cb::kSlimPad);
    QVERIFY(cb::slimBarWidth(50) < cb::barWidth(50, 20, 0, 0, 120));
    QCOMPARE(cb::slimColumnWidth({}), 0);
    QCOMPARE(cb::slimColumnWidth({ 80 }), cb::kSlimGap + 80 + cb::kSlimMargin);
    QVERIFY(cb::slimColumnWidth({ 80 }) < cb::columnWidth({ 80 }));
    // Five ticks keep the two ends and the middle; fewer are kept as they are.
    QCOMPARE(cb::slimTickIndices(5), QVector<int>({ 0, 2, 4 }));
    QCOMPARE(cb::slimTickIndices(2), QVector<int>({ 0, 1 }));
    QCOMPARE(cb::slimTickIndices(0), QVector<int>());
}

void TestColourBarLayout::aShortBarShedsRowsBeforeItsStrip()
{
    // Fixed 20 px, title 17, note 32, caption 17, a strip wanted at least 64 px.
    // With room (a tall bar) nothing goes: the bar is as it was.
    auto rows = cb::rowsThatKeepSwatch(300, 20, 17, 32, 17, 64);
    QVERIFY(rows.title && rows.note && rows.caption);
    // 130 px: the strip would be 44, so the caption goes (strip 61: still short), then the note.
    rows = cb::rowsThatKeepSwatch(130, 20, 17, 32, 17, 64);
    QVERIFY(rows.title);
    QVERIFY(!rows.note);
    QVERIFY(!rows.caption);
    // Just short by the caption alone: only the caption goes.
    rows = cb::rowsThatKeepSwatch(140, 20, 17, 32, 17, 64);
    QVERIFY(rows.title && rows.note);
    QVERIFY(!rows.caption);
    // Very short: the title goes last.
    rows = cb::rowsThatKeepSwatch(80, 20, 17, 32, 17, 64);
    QVERIFY(!rows.title && !rows.note && !rows.caption);
    // A row the bar does not have is never "shed" to make room: nothing to drop.
    rows = cb::rowsThatKeepSwatch(60, 20, 17, 0, 0, 64);
    QVERIFY(!rows.title);
    // What stays always leaves at least the wanted strip, when dropping can give it.
    for (int h = 90; h <= 320; h += 5) {
        const auto r = cb::rowsThatKeepSwatch(h, 20, 17, 32, 17, 64);
        const int strip = h - 20 - (r.title ? 17 : 0) - (r.note ? 32 : 0) - (r.caption ? 17 : 0);
        QVERIFY2(strip >= 64, qPrintable(QString::number(h)));
    }
}

void TestColourBarLayout::ticksThinOutOnAShortBar()
{
    // Five ticks at the quarters, a label needing 16 px: a bar of 200 px keeps all,
    // one of 60 px (15 px between ticks) the ends and the middle, 30 px the ends,
    // 10 px the first.
    const QVector<double> at{ 0.0, 0.25, 0.5, 0.75, 1.0 };
    QCOMPARE(cb::ticksThatFit(at, 200, 16), QVector<int>({ 0, 1, 2, 3, 4 }));
    QCOMPARE(cb::ticksThatFit(at, 64, 16), QVector<int>({ 0, 1, 2, 3, 4 }));
    QCOMPARE(cb::ticksThatFit(at, 60, 16), QVector<int>({ 0, 2, 4 }));
    QCOMPARE(cb::ticksThatFit(at, 30, 16), QVector<int>({ 0, 4 }));
    QCOMPARE(cb::ticksThatFit(at, 10, 16), QVector<int>({ 0 }));
    QCOMPARE(cb::ticksThatFit({}, 100, 16), QVector<int>());
    // Whatever is kept never has two labels closer than the gap.
    for (int span = 0; span <= 300; span += 7) {
        const QVector<int> keep = cb::ticksThatFit(at, span, 16);
        for (int k = 1; k < keep.size(); ++k)
            QVERIFY((at[keep[k]] - at[keep[k - 1]]) * span >= 16);
    }
}

void TestColourBarLayout::everyBarOfAGutterSpansTheImage()
{
    // A span given to a bar is its extent, exactly, whatever the host's height or
    // the bar's own text: two bars given the image's span coincide (issue #682).
    const std::optional<QPair<int, int>> image = QPair<int, int>(224, 573);
    for (const int host : { 400, 810, 1200 }) {
        const auto first = cb::verticalExtent(host, image);
        const auto second = cb::verticalExtent(host, image);
        QVERIFY(first.first == 224 && first.second == 573);
        QVERIFY(second == first);
    }
    // A negative height is none at all.
    const std::optional<QPair<int, int>> negative = QPair<int, int>(10, -5);
    QCOMPARE(cb::verticalExtent(500, negative).second, 0);
    // Without a span: 10 % to 90 % of the host, clear of the header controls.
    const auto plain = cb::verticalExtent(1000, std::nullopt);
    QCOMPARE(plain.first, 100);
    QCOMPARE(plain.first + plain.second, 900);
    QVERIFY(cb::verticalExtent(300, std::nullopt).first >= 44);
}

void TestColourBarLayout::wideEnoughPaneKeepsTheFullBar()
{
    const auto plan = cb::planPaneGutter(500.0, 136.0, 112.0, 93.0);
    QCOMPARE(plan.fit, cb::BarFit::Full);
    QCOMPARE(plan.right, 112.0);
    QVERIFY(plan.left >= cb::kAxisMinPx && plan.left <= 136.0);
}

void TestColourBarLayout::narrowPaneKeepsAxisLabelsAndSlimsTheBar()
{
    // 2 panes beside the Inspector: a slice 255 px wide (the case found in #693).
    const auto plan = cb::planPaneGutter(255.0, 136.0, 112.0, 93.0);
    QCOMPARE(plan.fit, cb::BarFit::Slim);
    QCOMPARE(plan.right, 93.0);
    // The axis labels are reserved first: never under what they need.
    QVERIFY(plan.left >= cb::kAxisMinPx);
    // The picture keeps its room.
    QVERIFY(255.0 - plan.left - plan.right >= cb::kMinDataPx);
}

void TestColourBarLayout::tooNarrowPaneHidesTheBar()
{
    const auto plan = cb::planPaneGutter(200.0, 136.0, 112.0, 93.0);
    QCOMPARE(plan.fit, cb::BarFit::Hidden);
    QVERIFY(plan.left >= cb::kAxisMinPx);
    QVERIFY(200.0 - plan.left - plan.right >= cb::kMinDataPx);
    QCOMPARE(cb::hiddenBarHint(), u"colour bar hidden: pane too narrow"_s);
    // Axes hidden (a thin 12 px column): the bar still fits at this width.
    const auto bare = cb::planPaneGutter(255.0, 12.0, 112.0, 93.0);
    QCOMPARE(bare.fit, cb::BarFit::Full);
    QCOMPARE(bare.left, 12.0);
}

void TestColourBarLayout::aBottomReserveKeepsTheBarClearOfTheSlider()
{
    // The 3-D view's channel slider runs along the bottom of the view and its
    // strip (48 px with its margins): the bar, caption included, ends above it at
    // every pane height, and a tall pane keeps its 10 %-90 % extent.
    const int reserve = 48;
    for (const int host : { 240, 300, 380, 600, 1000 }) {
        const auto [top, height] = cb::verticalExtent(host, std::nullopt, 44, reserve);
        QVERIFY2(top + height <= host - reserve, qPrintable(QString::number(host)));
    }
    QCOMPARE(cb::verticalExtent(1000, std::nullopt, 44, reserve),
             cb::verticalExtent(1000, std::nullopt));
    // A span is the caller's: the reserve does not move it.
    const std::optional<QPair<int, int>> span = QPair<int, int>(50, 400);
    QCOMPARE(cb::verticalExtent(500, span, 44, reserve), (QPair<int, int>(50, 400)));
}

void TestColourBarLayout::theIsoLegendKeepsTheRowsThatFit()
{
    using visivo::isolegend::rowsThatFit;
    // Room for all: every row.
    QCOMPARE(rowsThatFit(3, 100, 16), 3);
    QCOMPARE(rowsThatFit(3, 48, 16), 3);
    // Eight levels in a small pane (room for 5 rows): 4 rows and the "+N more" line,
    // so the legend never reaches the slider below it.
    QCOMPARE(rowsThatFit(8, 80, 16), 4);
    QVERIFY((rowsThatFit(8, 80, 16) + 1) * 16 <= 80);
    // Room for the "+N more" line only: that line alone.
    QCOMPARE(rowsThatFit(8, 16, 16), 0);
    // Not even that line: the legend is not drawn (-1), so it never reaches the slider.
    QCOMPARE(rowsThatFit(8, 10, 16), -1);
    QCOMPARE(rowsThatFit(8, -40, 16), -1);
    // No levels: nothing to fit.
    QCOMPARE(rowsThatFit(0, 100, 16), 0);
}

void TestColourBarLayout::the3dBarFollowsWhatIsColoured()
{
    // Volume mode with a volume on screen: the volume's bar (threshold caption and all).
    cb::Bar3dState s;
    s.volumeRangeKnown = true;
    s.sliceRangeKnown = true;
    s.cuttingPlaneShown = true;
    QCOMPARE(cb::bar3dContent(s), cb::Bar3dContent::Volume);
    // Isosurface mode (#840): a surface is one colour, but the cutting plane is coloured by the
    // map, so its bar stands in the volume's place.
    s.isosurfaceDrawn = true;
    QCOMPARE(cb::bar3dContent(s), cb::Bar3dContent::CuttingPlane);
    // The plane switched off: nothing coloured by the map is left.
    s.cuttingPlaneShown = false;
    QCOMPARE(cb::bar3dContent(s), cb::Bar3dContent::None);
    // The volume layer switched off, the plane on: the plane's bar, in either representation.
    s.cuttingPlaneShown = true;
    s.isosurfaceDrawn = false;
    s.rendering3dShown = false;
    QCOMPARE(cb::bar3dContent(s), cb::Bar3dContent::CuttingPlane);
    // The plane has no range yet: no bar rather than an empty one.
    s.sliceRangeKnown = false;
    QCOMPARE(cb::bar3dContent(s), cb::Bar3dContent::None);
}

void TestColourBarLayout::the3dBarIsDecidedOncePerState()
{
    // View > Colour Bars off, or a view that waits for its session: no bar in any mode, so a
    // path that shows it for a moment has nothing to show (#840).
    for (const bool iso : { false, true }) {
        cb::Bar3dState s;
        s.volumeRangeKnown = true;
        s.sliceRangeKnown = true;
        s.cuttingPlaneShown = true;
        s.isosurfaceDrawn = iso;
        QVERIFY(cb::bar3dContent(s) != cb::Bar3dContent::None);
        s.barsShown = false;
        QCOMPARE(cb::bar3dContent(s), cb::Bar3dContent::None);
        s.barsShown = true;
        s.viewDrawn = false;
        QCOMPARE(cb::bar3dContent(s), cb::Bar3dContent::None);
    }
}

void TestColourBarLayout::labelReserveDoesNotFollowTheChannel()
{
    const auto px = [](const QString &t) { return int(t.size()); };
    // The reserve comes from the cube's whole range: it is the same whatever channel is on screen.
    const QString whole = cb::labelReserve(-1.5, 3.2, px);
    QVERIFY(!whole.isEmpty());
    // The labels of two channels of that cube ("-0.988" and "-1.23" are two widths) never
    // exceed the reserve, so the bar is as wide for one as for the other.
    for (const double lo : { -0.988, -1.23, -0.0099 }) {
        const QStringList labels = visivo::tickLabels({ lo, lo / 2, 0.0, 0.5, 1.0 });
        for (const QString &label : labels)
            QVERIFY2(px(label) <= px(whole), qPrintable(label));
    }
    // A bar's width is its widest text: with the reserve it is one number for both channels.
    const int reserved = px(whole);
    QCOMPARE(cb::barWidth(std::max(reserved, px(QStringLiteral("-0.988"))), 10, 0, 0, 0),
             cb::barWidth(std::max(reserved, px(QStringLiteral("-1.23"))), 10, 0, 0, 0));
}

void TestColourBarLayout::labelReserveCoversTheExponentForm()
{
    const auto px = [](const QString &t) { return int(t.size()); };
    // A cube of tiny values writes its labels as "-9.88e-05": the reserve has room for that.
    QCOMPARE(px(cb::labelReserve(-1.2e-4, 3.4e-4, px)), px(QStringLiteral("-1.20e-04")));
    // Non-negative data has no sign to make room for.
    QCOMPARE(px(cb::labelReserve(0.0, 3.4e-4, px)), px(QStringLiteral("3.40e-04")));
    // A range with a thousand or more: the decimals the spacing needs.
    QVERIFY(px(cb::labelReserve(0.0, 12345.0, px)) >= px(QStringLiteral("12345.000")));
    // No range: no reserve.
    QVERIFY(cb::labelReserve(std::nan(""), 1.0, px).isEmpty());
}

void TestColourBarLayout::widerLabelOnlyGrows()
{
    const auto px = [](const QString &t) { return int(t.size()); };
    QString kept;
    for (const QString &label : { u"-0.988"_s, u"-1.23"_s, u"0.5"_s })
        kept = cb::widerLabel(kept, label, px);
    // The widest it has had stays, whatever channel is on screen now.
    QCOMPARE(kept, u"-0.988"_s);
    QCOMPARE(cb::widerLabel(kept, u"-9.88e-05"_s, px), u"-9.88e-05"_s);
}
