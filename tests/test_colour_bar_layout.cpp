#include "TestColourBarLayout.h"

#include "gui/Bar3dPlacement.h"
#include "gui/RenderBackground.h"
#include "gui/ColourBarLayout.h"
#include "gui/RegionReadout.h"
#include "gui/WcsAxisTicks.h"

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

void TestColourBarLayout::aSteadyColumnNeverShrinksWhileABarShows()
{
    namespace cb = visivo::colourbar;
    // Stepping from a layer whose labels read 2.20e+09 to one that reads 704: the strip stays.
    const int wide = cb::columnWidth({ 70 });
    const int narrow = cb::columnWidth({ 40 });
    QVERIFY(narrow < wide);
    int held = cb::steadyColumnWidth(wide, 0);
    QCOMPARE(held, wide);
    held = cb::steadyColumnWidth(narrow, held);
    QCOMPARE(held, wide);
    // A wider one than ever seen grows it.
    const int wider = cb::columnWidth({ 90 });
    held = cb::steadyColumnWidth(wider, held);
    QCOMPARE(held, wider);
    // Without a bar the strip is gone, and the next bar starts afresh.
    held = cb::steadyColumnWidth(0, held);
    QCOMPARE(held, 0);
    QCOMPARE(cb::steadyColumnWidth(narrow, held), narrow);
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

void TestColourBarLayout::bunchedTicksOfAStretchAreDroppedNotRewritten()
{
    // Power 0.1 over 833.309..1673.3 (#883): the places stay the quarters of the bar, each
    // labelled with the value there; the second quarter reads like the first and is left out.
    const auto power = cb::scaleTicks([](double u) { return 833.309 + 840.0 * std::pow(u, 10.0); });
    QCOMPARE(power.size(), 4);
    const QVector<double> places{ 0.0, 0.5, 0.75, 1.0 };
    const QStringList labels{ u"833"_s, u"834"_s, u"881"_s, u"1673"_s };
    for (int i = 0; i < 4; ++i) {
        QCOMPARE(power[i].first, places[i]);
        QCOMPARE(power[i].second, labels[i]);
    }
    // Every other stretch keeps its five ticks.
    for (const double exponent : { 0.5, 1.0, 2.0, 3.0 })
        QCOMPARE(cb::scaleTicks([exponent](double u) { return 2.0 + 98.0 * std::pow(u, 1.0 / exponent); })
                         .size(),
                 5);
}

void TestColourBarLayout::aBarOverNoRangeKeepsOneLabelInTheMiddle()
{
    const auto flat = cb::scaleTicks([](double) { return 3.5; });
    QCOMPARE(flat.size(), 1);
    QCOMPARE(flat[0].first, 0.5);
    QCOMPARE(flat[0].second, u"3.5"_s);
}

void TestColourBarLayout::theTopOfABunchedBarKeepsItsLabel()
{
    // Power 10 bunches the values at the top: 1.0000, 1.0001, 1.0010, 1.01, 2: the end keeps its tick.
    const auto ticks = cb::scaleTicks([](double u) { return 1.0 + std::pow(u, 0.1) * 1.0; });
    QCOMPARE(ticks.last().first, 1.0);
    QCOMPARE(ticks.first().first, 0.0);
    QCOMPARE(ticks.last().second, u"2"_s);
}

void TestColourBarLayout::theReservedWidthCoversAStretchedBar()
{
    // The width a bar keeps (#841, #855) is the widest label of its range; a stretched bar's
    // labels are never wider.
    const auto advance = [](const QString &text) { return int(text.size()); };
    for (const auto &range : { std::pair<double, double>(833.309, 1673.3),
                               std::pair<double, double>(-1.0, 5.0),
                               std::pair<double, double>(0.01, 0.02),
                               std::pair<double, double>(0.0, 1000.0) }) {
        const QString reserve = cb::labelReserve(range.first, range.second, advance);
        for (const double exponent : { 0.1, 0.5, 2.0, 3.0, 10.0 }) {
            const auto ticks = cb::scaleTicks([&](double u) {
                return range.first + (range.second - range.first) * std::pow(u, 1.0 / exponent);
            });
            for (const auto &tick : ticks)
                QVERIFY2(tick.second.size() <= reserve.size(),
                         qPrintable(u"%1 over %2..%3, power %4 (reserve %5)"_s.arg(tick.second)
                                            .arg(range.first).arg(range.second).arg(exponent).arg(reserve)));
        }
    }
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
    // A slim bar that keeps its unit line is as wide as the unit needs, never narrower than the
    // strip and its labels (#948).
    QCOMPARE(cb::slimBarWidth(50, 10), cb::slimBarWidth(50));
    QCOMPARE(cb::slimBarWidth(50, 90), cb::kSlimPad + 90 + cb::kSlimPad);
    // The short name counts too: the wider of the name and the unit sets the width (#959).
    QCOMPARE(cb::slimBarWidth(50, 10, 90), cb::kSlimPad + 90 + cb::kSlimPad);
    QCOMPARE(cb::slimBarWidth(50, 90, 70), cb::slimBarWidth(50, 90));
    QCOMPARE(cb::slimBarWidth(50, 10, 20), cb::slimBarWidth(50));
    QCOMPARE(cb::slimBarWidth(50, 0, 5), cb::slimBarWidth(50));
    QCOMPARE(cb::slimColumnWidth({}), 0);
    QCOMPARE(cb::slimColumnWidth({ 80 }), cb::kSlimGap + 80 + cb::kSlimMargin);
    QVERIFY(cb::slimColumnWidth({ 80 }) < cb::columnWidth({ 80 }));
    // Five ticks keep the two ends and the middle; fewer are kept as they are.
    QCOMPARE(cb::slimTickIndices(5), QVector<int>({ 0, 2, 4 }));
    QCOMPARE(cb::slimTickIndices(2), QVector<int>({ 0, 1 }));
    QCOMPARE(cb::slimTickIndices(0), QVector<int>());
}

void TestColourBarLayout::slimNamesDropThePrefixTheBarsShare()
{
    // The Blend layers of one survey: only the part that differs stays.
    QCOMPARE(cb::slimNames({ u"Hi-GAL Mosaic 160 um"_s, u"Hi-GAL Mosaic 250 um"_s,
                             u"Hi-GAL Mosaic 70 um"_s }),
             QStringList({ u"160 um"_s, u"250 um"_s, u"70 um"_s }));
    // Layers opened from VLKB cutouts are named by their cached files: the slim name is made
    // from the survey's own name, not from the file name.
    const auto cutout = [](const QString &band, const QString &hash) {
        return visivo::readoutLayerName(
                u"Hi-GAL_Mosaic_%1_l005.751_b-00.518__%2.fits"_s.arg(band, hash), 200);
    };
    QCOMPARE(cb::slimNames({ cutout(u"160_um"_s, u"0a1b2c3d"_s), cutout(u"250_um"_s, u"75d9e8f0"_s),
                             cutout(u"70_um"_s, u"c0ffee12"_s) }),
             QStringList({ u"160 um"_s, u"250 um"_s, u"70 um"_s }));
    // Cut at a word boundary: "250" and "2500" do not become "" and "0".
    QCOMPARE(cb::slimNames({ u"Mosaic 250"_s, u"Mosaic 2500"_s }),
             QStringList({ u"250"_s, u"2500"_s }));
    // No shared word: nothing to drop.
    QCOMPARE(cb::slimNames({ u"Density"_s, u"Pressure"_s }),
             QStringList({ u"Density"_s, u"Pressure"_s }));
    // A lone bar has no name (a title would widen it for nothing); bars with the same title keep
    // the whole title.
    QCOMPARE(cb::slimNames({ u"Hi-GAL Mosaic 160 um"_s }), QStringList({ QString() }));
    QCOMPARE(cb::slimNames({}), QStringList());
    QCOMPARE(cb::slimNames({ u"Flux"_s, u"Flux"_s }), QStringList({ u"Flux"_s, u"Flux"_s }));
    QCOMPARE(cb::slimNames({ u"Jy/beam"_s, u"Jy/beam"_s }), QStringList({ u"Jy/beam"_s, u"Jy/beam"_s }));
    // A title that is only the shared prefix is not emptied.
    QCOMPARE(cb::slimNames({ u"cube_"_s, u"cube_red"_s }), QStringList({ u"cube_"_s, u"red"_s }));
    // Empty titles stay empty and take no part in the prefix.
    QCOMPARE(cb::slimNames({ u"cube_a"_s, QString(), u"cube_b"_s }),
             QStringList({ u"a"_s, QString(), u"b"_s }));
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

void TestColourBarLayout::theIsoLegendNeverOverlapsTheBars()
{
    namespace il = visivo::isolegend;
    // Bars of one to three stacked fields (as stackBars does), several legend widths, panes from
    // a narrow one to a maximised one, and level counts up to the kMaxLevels order.
    for (const int slim : { 0, 1 }) {
    for (const int bars : { 0, 1, 2, 3 }) {
        const int margin = slim ? cb::kSlimMargin : cb::kColumnMargin;
        const int dataGap = slim ? cb::kSlimGap : cb::kDataGap;
        const int barW = 96;
        const int barsReach = bars == 0 ? 0 : bars * barW + (bars - 1) * cb::kBarGap;
        for (const int fullW : { 90, 130, 190 }) {
            const int compactW = fullW - 50;
            for (int paneW = 200; paneW <= 2400; paneW += 37) {
                const il::Placement p = il::place(paneW, barsReach, fullW, compactW, slim);
                if (p.form == il::Form::Hidden) {
                    QCOMPARE(p.width, 0);
                    continue;
                }
                QCOMPARE(p.width, p.form == il::Form::Full ? fullW : compactW);
                QCOMPARE(p.margin, margin);
                // The strip as the column makes it: gap to the data, reach, margin.
                const int reach = std::max(barsReach, p.rightOffset + p.width);
                const int strip = dataGap + reach + margin;
                QVERIFY2(strip <= paneW * il::kStripShare, qPrintable(QString::number(paneW)));
                // Rectangles in the strip's pixels, x from its left edge.
                const QRect legend(strip - margin - p.rightOffset - p.width, 0, p.width, 100);
                const QRect barBlock(strip - margin - barsReach, 0, barsReach, 100);
                if (bars > 0) {
                    QVERIFY2(!legend.intersects(barBlock),
                             qPrintable(u"pane %1 bars %2 legend %3"_s.arg(paneW).arg(bars).arg(fullW)));
                    // A gap, not just no overlap.
                    QVERIFY(barBlock.left() - legend.right() - 1 >= cb::kBarGap);
                }
                QVERIFY(legend.left() >= dataGap);   // clear of the data side too
            }
        }
    }
    }
    // The wider the pane, the fuller the legend; it never grows back after shrinking away.
    int rank = 0;
    for (int paneW = 200; paneW <= 2400; paneW += 10) {
        const il::Form f = il::place(paneW, 200, 140, 90).form;
        const int r = f == il::Form::Hidden ? 0 : f == il::Form::Compact ? 1 : 2;
        QVERIFY(r >= rank);
        rank = r;
    }
    QCOMPARE(rank, 2);
    // No bars: the legend stands at the strip's edge.
    QCOMPARE(il::place(1000, 0, 140, 90).rightOffset, 0);
    // Rows: for every pane height and level count the legend's rows end above the bottom reserve.
    for (int h = 200; h <= 1200; h += 53) {
        for (int levels = 1; levels <= 12; ++levels) {
            const int rowHeight = 16, room = h - 44 - 48 - 40;
            const int shown = il::rowsThatFit(levels, room, rowHeight);
            if (shown >= 0)
                QVERIFY((shown + (shown < levels ? 1 : 0)) * rowHeight <= std::max(room, rowHeight));
        }
    }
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

void TestColourBarLayout::labelReserveOverLayersIsTheWidestOfThem()
{
    const auto px = [](const QString &t) { return int(t.size()); };
    // Three layers whose labels read "704"-wide, "2.20e+09"-wide and in between: the bar keeps
    // room for the widest from the start, whichever order they are stepped through (#855).
    const QList<std::pair<double, double>> layers{ { 0.0, 704.0 }, { 0.0, 2.2e9 }, { 0.0, 3.5 } };
    const QString reserve = cb::labelReserveOver(layers, px);
    for (const auto &range : layers)
        QVERIFY(px(reserve) >= px(cb::labelReserve(range.first, range.second, px)));
    QCOMPARE(px(reserve), px(cb::labelReserve(0.0, 2.2e9, px)));
    // A layer added later with wider labels widens it; none gives no reserve.
    QList<std::pair<double, double>> more = layers;
    more.append({ -3.4e-7, 1.0e-6 });
    QVERIFY(px(cb::labelReserveOver(more, px)) >= px(reserve));
    QVERIFY(cb::labelReserveOver({}, px).isEmpty());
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

// ---- #846: no wasted space beside the data ---------------------------------------------------

void TestColourBarLayout::longTextWrapsToTheBarsOwnWidth()
{
    // 6 px per character. The particle window's bar: "LogMass" over a long description.
    const auto advance = [](const QString &text) { return int(text.size()) * 6; };
    const int labelsPx = 40;
    const int limit = cb::textLimitPx(labelsPx);
    // The limit is the bar's own strip and labels, never less than kTextWrapPx.
    QCOMPARE(limit, std::max(cb::kTextWrapPx, cb::kSwatchWidth + cb::kTickLength + 4 + labelsPx));
    QCOMPARE(cb::textLimitPx(0), cb::kTextWrapPx);

    const QStringList note = cb::wrapRows(
            cb::captionRows(QStringLiteral("visual smoothing (Gaussian, uniform width)")), limit, advance);
    QVERIFY(note.size() > 1);
    int widest = 0;
    for (const QString &row : note) {
        QVERIFY(advance(row) <= limit);
        widest = std::max(widest, advance(row));
    }
    // The bar is as wide as its strip and labels need, not as wide as the whole sentence.
    const int wrapped = cb::barWidth(labelsPx, advance(QStringLiteral("LogMass")), widest, 0, 0);
    const int unwrapped = cb::barWidth(
            labelsPx, advance(QStringLiteral("LogMass")),
            advance(QStringLiteral("visual smoothing (Gaussian, uniform width)")), 0, 0);
    QVERIFY(wrapped < unwrapped);
    QVERIFY(wrapped <= cb::kPad + limit + cb::kPad);
    // A short title and ordinary labels leave the bar at the width of the strip and labels.
    QCOMPARE(cb::barWidth(labelsPx, advance(QStringLiteral("LogMass")), 0, 0, 0),
             cb::kPad + cb::kSwatchWidth + cb::kTickLength + 4 + labelsPx + cb::kPad);

    // The widest threshold caption wraps too, so a bar with a threshold is not 160 px wide.
    const QStringList caption = cb::wrapRows({ cb::widestThresholdCaption() }, limit, advance);
    for (const QString &row : caption)
        QVERIFY(advance(row) <= limit);
}

void TestColourBarLayout::aWordWiderThanTheLimitStaysWhole()
{
    const auto advance = [](const QString &text) { return int(text.size()) * 6; };
    const QString word = QStringLiteral("Mpc/h/(km/s)/solarMass");   // 22 chars, 132 px
    const QStringList rows = cb::wrapRows({ word + u" x"_s }, cb::textLimitPx(40), advance);
    QCOMPARE(rows.first(), word);   // the column grows to it rather than cutting it
}

namespace {
/// The block of a 2-D pane the way the app lays it (CubeGeom::imageGutter, then centring).
struct Block
{
    cb::PlotRect image;
    double leftMargin = 0, rightMargin = 0, bottomMargin = 0, topMargin = 0;
};

Block blockOf(double paneW, double paneH, double imageW, double imageH, cb::PlotGutter g,
              double barsPart)
{
    Block b;
    b.image = cb::fitInGutter(paneW, paneH, cb::centredPlotBlock(g, barsPart), imageW, imageH);
    // The block: the axis labels (the gutter's left and bottom, bottom incl. any reserve) +
    // image + bars. The margins are what is left outside it.
    b.leftMargin = b.image.x - g.left;
    b.rightMargin = paneW - (b.image.x + b.image.width + barsPart);
    b.bottomMargin = b.image.y - g.bottom;
    b.topMargin = paneH - (b.image.y + b.image.height);
    return b;
}
}   // namespace

void TestColourBarLayout::plotBlockIsCentredWithEqualMargins()
{
    const cb::PlotGutter g{ 136, 116, 58, 28 };
    const double barsPart = g.right - cb::kColumnMargin;
    // Wide pane (the issue's stacked layout), tall pane, square pane; a square, a wide and a
    // tall picture in each.
    const double panes[][2] = { { 1888, 700 }, { 500, 900 }, { 800, 800 }, { 2300, 1000 } };
    const double images[][2] = { { 700, 700 }, { 1000, 300 }, { 300, 1000 } };
    for (const auto &pane : panes) {
        for (const auto &image : images) {
            const Block b = blockOf(pane[0], pane[1], image[0], image[1], g, barsPart);
            QVERIFY2(b.image.valid, "the picture fits");
            QVERIFY(std::abs(b.leftMargin - b.rightMargin) < 1.0);
            QVERIFY(std::abs(b.bottomMargin - b.topMargin) < 1.0);
            // The block lies within the pane.
            QVERIFY(b.leftMargin >= 0.0 && b.bottomMargin >= 0.0);
        }
    }
}

void TestColourBarLayout::plotBlockKeepsEqualMarginsWithABottomReserve()
{
    // The channel bar covers the pane's bottom 40 px: the axis labels stand above it and the
    // block is centred in what is left.
    const double reserve = 40;
    const cb::PlotGutter g{ 136, 116, 58 + reserve, 28 };
    const double barsPart = g.right - cb::kColumnMargin;
    const Block b = blockOf(1600, 800, 700, 700, g, barsPart);
    QVERIFY(b.image.valid);
    QVERIFY(std::abs(b.bottomMargin - b.topMargin) < 1.0);
    QVERIFY(std::abs(b.leftMargin - b.rightMargin) < 1.0);
    // The labels (58) sit between the image and the reserve.
    QVERIFY(b.image.y - 58 - reserve >= 0.0);
}

void TestColourBarLayout::plotBlockKeepsTheZoomBoxItsSize()
{
    // Moving the box does not resize it: the zoom area and the picture's size are unchanged.
    const cb::PlotGutter g{ 136, 116, 58, 28 };
    const cb::PlotGutter c = cb::centredPlotBlock(g, g.right - cb::kColumnMargin);
    QCOMPARE(c.left + c.right, g.left + g.right);
    QCOMPARE(c.bottom + c.top, g.bottom + g.top);
    const cb::PlotRect before = cb::fitInGutter(1888, 700, g, 700, 700);
    const cb::PlotRect after = cb::fitInGutter(1888, 700, c, 700, 700);
    QCOMPARE(after.width, before.width);
    QCOMPARE(after.height, before.height);
}

void TestColourBarLayout::barsStandAFixedGapFromThePicture()
{
    const cb::PlotGutter g{ 136, 116, 58, 28 };
    const double reach = 94;   // one bar
    const double barsPart = cb::kDataGap + reach;
    for (const double paneW : { 900.0, 1888.0, 2300.0 }) {
        const cb::PlotRect image =
                cb::fitInGutter(paneW, 700, cb::centredPlotBlock(g, barsPart), 700, 700);
        const double inset = cb::barRightInset(paneW, image.x + image.width, cb::kDataGap, reach);
        // The stack's left edge is a gap right of the picture, in a narrow pane as in a wide one.
        const double barLeft = paneW - inset - reach;
        QCOMPARE(barLeft - (image.x + image.width), double(cb::kDataGap));
        QVERIFY(inset >= 0.0);
    }
    // A pane that cannot hold the stack keeps it inside: the inset does not go negative.
    QCOMPARE(cb::barRightInset(100, 90, cb::kDataGap, 94), 0.0);
}

void TestColourBarLayout::aPaneTooNarrowForItsBarsIsNotShifted()
{
    // Bars given way (the gutter is only the margin): no negative shift that would push the
    // picture into the axis labels.
    const cb::PlotGutter g{ 100, 4, 58, 28 };
    const cb::PlotGutter c = cb::centredPlotBlock(g, 90.0);
    QCOMPARE(c.left, g.left);
    QCOMPARE(c.right, g.right);
    // No bars at all: the room kept for them is empty and the picture centres without it.
    const cb::PlotGutter none = cb::centredPlotBlock({ 136, 96, 58, 28 }, 0.0);
    QCOMPARE(none.left, 136.0 + 48.0);
}

void TestColourBarLayout::theAxisReachFollowsTheLabelsAsDrawn()
{
    // Short labels: the y title stands where the overlay puts it by default (74 px from the axis,
    // 9 px half-thickness); long ones push it left (yAxisTitleX), and the block follows.
    const visivo::AxisReach shortLabels = visivo::axisReach(true, 5, true, true, 1.0);
    QCOMPARE(shortLabels.left, visivo::kYTitleOffset + visivo::kYTitleHalf);
    const visivo::AxisReach longLabels = visivo::axisReach(true, 11, true, true, 1.0);
    const double centre = visivo::yAxisTitleX(0.0, -visivo::kYTitleOffset, -1e9, 11,
                                              visivo::kYLabelCharWidth, visivo::kYTickGap);
    QCOMPARE(longLabels.left, -centre + visivo::kYTitleHalf);
    QVERIFY(longLabels.left > shortLabels.left);
    // The labels alone when the title is hidden; the x title adds its row.
    QCOMPARE(visivo::axisReach(true, 11, false, true, 1.0).left,
             visivo::kYTickGap + 11 * visivo::kYLabelCharWidth);
    QVERIFY(visivo::axisReach(true, 11, true, true, 1.0).bottom
            > visivo::axisReach(true, 11, true, false, 1.0).bottom);
    // Everything scales with the device pixel ratio, except the title's clearance, which the
    // overlay keeps in device pixels.
    QVERIFY(visivo::axisReach(true, 11, true, true, 2.0).bottom
            == 2.0 * visivo::axisReach(true, 11, true, true, 1.0).bottom);
    // No axes, nothing drawn beyond the picture.
    const visivo::AxisReach none = visivo::axisReach(false, 11, true, true, 1.0);
    QCOMPARE(none.left + none.bottom + none.top, 0.0);
    // A measured reach replaces the kept one only when it moved by more than a few pixels.
    const visivo::AxisReach kept{ 100, 47, 9 };
    QVERIFY(!visivo::axisReachMoved(kept, { 102, 46, 10 }));
    QVERIFY(visivo::axisReachMoved(kept, { 108, 47, 9 }));
    QVERIFY(visivo::axisReachMoved(kept, { 100, 47, 14 }));
}

void TestColourBarLayout::theBlockIsCentredOnWhatTheOverlayDraws()
{
    // The block's margins are measured to what is drawn: the y title (and labels) on the left,
    // the x title under the picture, half a label above it, and the bars' strip and labels on
    // the right, the strip a fixed gap from the picture. The cube window's stacked and side by
    // side panes, as the real app lays them (logical px, dpr 1; the gutter as imageGutter gives it).
    const double reach = 94;   // one bar's widget
    const int pad = cb::kPad;
    const double barsPart = cb::barsPartDrawn(cb::kDataGap, reach, pad);
    QCOMPARE(barsPart, double(cb::kDataGap + reach - 2 * pad));
    struct Pane
    {
        double w, h, reserve;
        int labelChars;
    };
    const Pane panes[] = { { 1280, 600, 0, 11 },  { 1280, 600, 40, 11 }, { 640, 600, 0, 11 },
                           { 640, 640, 40, 8 },   { 1000, 500, 0, 5 },   { 2400, 1000, 0, 11 } };
    for (const Pane &pane : panes) {
        const cb::PlotGutter g{ 136, 116, 58 + pane.reserve, 28 };
        const visivo::AxisReach r = visivo::axisReach(true, pane.labelChars, true, true, 1.0);
        const cb::PlotGutter c = cb::centredPlotBlock(g, barsPart, { r.left, r.bottom, r.top }, pane.reserve);
        const cb::PlotRect image = cb::fitInGutter(pane.w, pane.h, c, 700, 700);
        QVERIFY(image.valid);
        const double right = image.x + image.width;
        // The margins to what is drawn: the y title, the bars' labels, the x title (above the
        // reserve), and the top label.
        const double left = image.x - r.left;
        const double rightMargin = pane.w - (right + barsPart);
        const double bottom = image.y - r.bottom - pane.reserve;
        const double top = pane.h - (image.y + image.height) - r.top;
        QVERIFY2(std::abs(left - rightMargin) < 1.0, qPrintable(u"w=%1 left %2 right %3"_s.arg(pane.w).arg(left).arg(rightMargin)));
        QVERIFY2(std::abs(bottom - top) < 1.0, qPrintable(u"h=%1 bottom %2 top %3"_s.arg(pane.h).arg(bottom).arg(top)));
        QVERIFY(left >= 0.0 && bottom >= 0.0);
        // The bars' colour strip is the gap from the picture, not the widget's edge.
        const double inset = cb::barRightInset(pane.w, right, cb::kDataGap, reach, pad);
        const double stripLeft = pane.w - inset - reach + pad;
        QCOMPARE(stripLeft - right, double(cb::kDataGap));
        // The box keeps its size: the zoom area does not change.
        QCOMPARE(c.left + c.right, g.left + g.right);
        QCOMPARE(c.bottom + c.top, g.bottom + g.top);
    }
    // The image window's panels take the two shifts on their own: across (the plot moves right
    // by it) and down (the gutters move by it), on the drawn extents.
    const cb::PlotGutter g{ 136, 60, 58, 28 };
    QCOMPARE(cb::blockAlongShift(g, 50.0, 136.0), 5.0);               // labels fill the gutter
    QCOMPARE(cb::blockAlongShift(g, 50.0, 100.0), 5.0 - 18.0);        // 36 px of it unused: left
    QCOMPARE(cb::blockDownShift(g, 58.0, 0.0, 0.0), 14.0);            // the old half-top rule
    QCOMPARE(cb::blockDownShift(g, 47.0, 9.0, 0.0), 4.0);             // drawn: 47 below, 9 above
}

// ---- #846: the 3-D view's bars over the view ------------------------------------------------

void TestColourBarLayout::aPaneWithNoRoomToMoveAsideGetsItsBarsBesideTheView()
{
    const int colW = 90, h = 600;
    // A wide pane has room: the bars are over the view and can step aside.
    QVERIFY(!cb::bar3dBesideView(false, 1600, h, colW));
    QVERIFY(cb::bar3dAsideRoom(1600, h, colW) >= cb::kMinAsideRoom);
    // About as wide as tall: no room, the bars stand beside the view.
    QVERIFY(cb::bar3dBesideView(false, 780, h, colW));
    QCOMPARE(cb::bar3dAsideRoom(780, h, colW), 0);
    // A pane widening past the line takes the overlay back only after the hysteresis, and one
    // narrowing gives it up only below the line: no flip back and forth around it.
    int up = -1, down = -1;
    bool beside = true;
    for (int w = 700; w <= 1400; ++w) {
        beside = cb::bar3dBesideView(beside, w, h, colW);
        if (!beside) {
            up = w;
            break;
        }
    }
    beside = false;
    for (int w = 1400; w >= 700; --w) {
        beside = cb::bar3dBesideView(beside, w, h, colW);
        if (beside) {
            down = w;
            break;
        }
    }
    QVERIFY(up > 0 && down > 0);
    QVERIFY(up - down >= cb::kAsideRoomHysteresis);   // room grows by half a pixel per pixel of width
    // Inside the band whichever it was stays.
    for (int w = down + 1; w < up; ++w) {
        QVERIFY(cb::bar3dBesideView(true, w, h, colW));
        QVERIFY(!cb::bar3dBesideView(false, w, h, colW));
    }
    // Nothing to judge by (a host still being laid out, a column with nothing in it): unchanged.
    QVERIFY(cb::bar3dBesideView(true, 1600, 4, colW));
    QVERIFY(!cb::bar3dBesideView(false, 780, 4, colW));
    QVERIFY(cb::bar3dBesideView(true, 780, h, 0));
    QVERIFY(!cb::bar3dBesideView(false, 780, h, 0));
}

void TestColourBarLayout::aPaneNotMuchWiderThanTallHasNoRoomToMoveAside()
{
    // The framed spot is half the pane's height right of its centre: in a pane wider than tall by
    // less than about two column widths that already is the edge, so "aside" moves the bars by
    // nothing and a zoomed box runs under the plate. (A 1280 pt window with both docks open leaves
    // a particle pane of about this shape.)
    const int colW = 70;
    for (const auto &pane : { std::pair{ 780, 650 }, std::pair{ 760, 700 }, std::pair{ 850, 720 } }) {
        const int framed = cb::bar3dFramedX(pane.first, pane.second, colW);
        QCOMPARE(framed, cb::bar3dEdgeX(pane.first, colW));
        QCOMPARE(cb::bar3dColumnX(pane.first, pane.second, colW, true), framed);
    }
    // A pane with a little room: the aside position is right of the framed one.
    QVERIFY(cb::bar3dColumnX(880, 650, colW, true) > cb::bar3dColumnX(880, 650, colW, false));
}

void TestColourBarLayout::the3dBarsStandBesideTheFramedBoxInAPaneThatIsNotMuchWider()
{
    const int colW = 110, h = 700;
    // A pane a little wider than tall: the plate begins a gap right of centre + half the height,
    // a few pixels short of the edge, not at it.
    const int w = 1000;
    const int x = cb::bar3dFramedX(w, h, colW);
    QCOMPARE(x + cb::kDataGap, w / 2 + h / 2 + cb::kBoxGap);
    QVERIFY(x < cb::bar3dEdgeX(w, colW));
    QVERIFY(cb::bar3dEdgeX(w, colW) - x <= cb::kFramedMaxRoom);
    // A pane about as wide as tall: the framed spot would lie past the edge, so it is the edge.
    QCOMPARE(cb::bar3dFramedX(800, h, colW), cb::bar3dEdgeX(800, colW));
    QCOMPARE(cb::bar3dFramedX(300, h, colW), cb::bar3dEdgeX(300, colW));
    // Never left of the pane's start, and never outside it.
    QVERIFY(cb::bar3dFramedX(120, h, colW) >= 0);
    QVERIFY(cb::bar3dFramedX(w, h, colW) + colW <= w);
}

// #980: a maximised pane (about 2270 px wide) had its bar at 70 % of the width, with a wide empty
// band on its right. In a pane much wider than tall the bar stands at the edge, as beside the
// 2-D picture; the framed spot is kept only where it is close to the edge anyway.
void TestColourBarLayout::the3dBarStandsAtTheEdgeOfAPaneMuchWiderThanTall()
{
    for (const int colW : { 70, 110 }) {
        for (const auto &pane : { std::pair{ 2270, 1000 }, std::pair{ 2000, 700 }, std::pair{ 1600, 650 },
                                  std::pair{ 1500, 400 } }) {
            const int edge = cb::bar3dEdgeX(pane.first, colW);
            QCOMPARE(cb::bar3dFramedX(pane.first, pane.second, colW), edge);
            QCOMPARE(cb::bar3dColumnX(pane.first, pane.second, colW, false), edge);
            QCOMPARE(cb::bar3dColumnX(pane.first, pane.second, colW, true), edge);
            // Standing at the edge, the column is still clear of the box's framed area.
            QVERIFY(pane.first / 2 + pane.second / 2 + cb::kBoxGap <= edge);
        }
    }
    // The bar's x never jumps by more than the room allowed to the framed spot, so a resize across
    // the line moves it a little, once, and it never moves back for a wider pane.
    const int colW = 90, h = 600;
    int last = cb::bar3dColumnX(600, h, colW, false);
    for (int w = 601; w <= 2400; ++w) {
        const int x = cb::bar3dColumnX(w, h, colW, false);
        QVERIFY2(x - last >= 0 && x - last <= 1 + cb::kFramedMaxRoom + 2, qPrintable(u"w=%1"_s.arg(w)));
        last = x;
        QVERIFY(x + colW <= w);
    }
    QCOMPARE(last, cb::bar3dEdgeX(2400, colW));
}

void TestColourBarLayout::the3dBarsGoToTheEdgeWhenAsideOrTheHostIsTooShort()
{
    QCOMPARE(cb::bar3dColumnX(2000, 700, 110, true), cb::bar3dEdgeX(2000, 110));
    // A pane a little wider than tall keeps the framed spot until the bars move aside.
    QCOMPARE(cb::bar3dColumnX(1000, 700, 110, false), cb::bar3dFramedX(1000, 700, 110));
    QVERIFY(cb::bar3dColumnX(1000, 700, 110, true) > cb::bar3dColumnX(1000, 700, 110, false));
    // A host still being laid out (under 16 px tall) is not placed against its height.
    QCOMPARE(cb::bar3dColumnX(2000, cb::kMinPlacementPx - 1, 110, false), cb::bar3dEdgeX(2000, 110));
}

void TestColourBarLayout::the3dBarsMoveAsideWithHysteresis()
{
    const double plateLeft = 1000;
    // Data well left: the bars stay beside the box.
    QVERIFY(!cb::bar3dMovesAside(false, 600, plateLeft));
    // Data comes within the gap of the plate: they move aside.
    QVERIFY(!cb::bar3dMovesAside(false, plateLeft - cb::kAsideGap - 1, plateLeft));
    QVERIFY(cb::bar3dMovesAside(false, plateLeft - cb::kAsideGap + 1, plateLeft));
    // Once aside they stay aside until the data is a hysteresis clear: no flicker at the threshold.
    const double edge = plateLeft - cb::kAsideGap;
    QVERIFY(cb::bar3dMovesAside(true, edge - 1, plateLeft));
    QVERIFY(cb::bar3dMovesAside(true, edge - cb::kAsideHysteresis + 1, plateLeft));
    QVERIFY(!cb::bar3dMovesAside(true, edge - cb::kAsideHysteresis - 1, plateLeft));
    // A value between the two thresholds keeps whichever state it was in.
    const double between = edge - cb::kAsideHysteresis / 2.0;
    QVERIFY(!cb::bar3dMovesAside(false, between, plateLeft));
    QVERIFY(cb::bar3dMovesAside(true, between, plateLeft));
}

void TestColourBarLayout::theProjectedDataRightFollowsTheCamera()
{
    // A cube of half-size 1 about the origin seen along -z from 10 units, 30 degrees.
    visivo::framing::Camera cam;
    cam.position = { 0, 0, 10 };
    cam.focal = { 0, 0, 0 };
    cam.viewUp = { 0, 1, 0 };
    cam.viewAngle = 30.0;
    const std::array<double, 6> box{ -1, 1, -1, 1, -1, 1 };
    const auto right = cb::projectedRightPx(cam, box, 1000, 500);
    QVERIFY(right.has_value());
    // The nearest face is the widest: x = 1 at depth 9, so right of the middle by its half width.
    const double expected = 500 + 500 * (1.0 / (9.0 * std::tan(15.0 * 3.14159265358979323846 / 180.0) * 2.0));
    QVERIFY(std::abs(*right - expected) < 1e-6);
    // Zooming in (the camera closer) pushes it right; panning the focal point right pulls it left.
    visivo::framing::Camera closer = cam;
    closer.position = { 0, 0, 4 };
    QVERIFY(*cb::projectedRightPx(closer, box, 1000, 500) > *right);
    visivo::framing::Camera panned = cam;
    panned.focal = { 3, 0, 0 };
    panned.position = { 3, 0, 10 };
    QVERIFY(*cb::projectedRightPx(panned, box, 1000, 500) < *right);
    // A parallel camera: the scale is half the vertical extent.
    visivo::framing::Camera par = cam;
    par.parallel = true;
    par.parallelScale = 2.0;
    const auto parRight = cb::projectedRightPx(par, box, 1000, 500);
    QVERIFY(std::abs(*parRight - (500 + 500 * (1.0 / (2.0 * 2.0)))) < 1e-6);
    // Behind the camera, or a degenerate view or camera: reaching the whole view / nothing.
    visivo::framing::Camera behind = cam;
    behind.position = { 0, 0, 0.5 };
    QCOMPARE(*cb::projectedRightPx(behind, box, 1000, 500), 1000.0);
    QVERIFY(!cb::projectedRightPx(cam, box, 0, 500).has_value());
    visivo::framing::Camera flat = cam;
    flat.focal = flat.position;
    QVERIFY(!cb::projectedRightPx(flat, box, 1000, 500).has_value());
}

void TestColourBarLayout::aStreamedPictureIsProjectedFromWhereItIsDrawn()
{
    // The same cube and camera as above, in a picture of 1000 x 500 drawn 120 px in from the
    // widget's left edge (a letterboxed frame): the data's right edge moves by the offset and
    // nothing else.
    visivo::framing::Camera cam;
    cam.position = { 0, 0, 10 };
    cam.focal = { 0, 0, 0 };
    cam.viewUp = { 0, 1, 0 };
    cam.viewAngle = 30.0;
    const std::array<double, 6> box{ -1, 1, -1, 1, -1, 1 };
    const auto inPicture = cb::projectedRightPx(cam, box, 1000, 500);
    const auto inWidget = cb::streamedDataRightPx(cam, box, 120, 1000, 500);
    QVERIFY(inPicture && inWidget);
    QVERIFY(std::abs(*inWidget - (*inPicture + 120.0)) < 1e-9);
    // No picture yet: nothing to say.
    QVERIFY(!cb::streamedDataRightPx(cam, box, 0, 0, 0).has_value());
}

void TestColourBarLayout::aStrayFailedCameraReadDoesNotMoveTheBars()
{
    cb::StreamCameraHealth health;
    // Before any read nothing is known and nothing is forced: the pane's room decides.
    QVERIFY(!health.blind());
    // One or two failed reads in a row, soon after one another: not blind.
    health.noteFailure(1000);
    QVERIFY(!health.blind());
    health.noteFailure(1300);
    QVERIFY(!health.blind());
    // A good read forgets them, so failures far apart never add up.
    health.noteRead();
    health.noteFailure(10000);
    QVERIFY(!health.blind());
    health.noteRead();
    health.noteFailure(20000);
    health.noteFailure(20300);
    QVERIFY(!health.blind());
    // The third in a row: blind, and it stays so until a read or a reset.
    health.noteFailure(20500);
    QVERIFY(health.blind());
    // Blind by time: a failed read more than two seconds after the first of the run.
    cb::StreamCameraHealth slow;
    slow.noteFailure(5000);
    QVERIFY(!slow.blind());
    slow.noteFailure(5000 + cb::StreamCameraHealth::kMaxBlindMs);
    QVERIFY(!slow.blind());
    slow.noteFailure(5000 + cb::StreamCameraHealth::kMaxBlindMs + 1);
    QVERIFY(slow.blind());
    // And back: one good read and the page is trusted again.
    slow.noteRead();
    QVERIFY(!slow.blind());
    // Leftovers of a stream that dropped never trip the verdict later: one failure, then no
    // retries, and the verdict stays what it was; a reset (the stream stopped or came back)
    // clears a run in progress, so the next failures start a new run rather than add to it.
    cb::StreamCameraHealth dropped;
    dropped.noteFailure(100);
    QVERIFY(!dropped.blind());
    dropped.reset();
    dropped.noteFailure(90000);
    dropped.noteFailure(90200);
    QVERIFY(!dropped.blind());
    // A new session starts clean.
    health.reset();
    QVERIFY(!health.blind());
}

void TestColourBarLayout::thePlateIsTheGroundOfThePageOnScreen()
{
    namespace rb = visivo::renderbg;
    // The cube window: one ground on the local and streamed pages, black on the ray-traced one.
    QCOMPARE(rb::cube(rb::Page::Local), rb::kCube);
    QCOMPARE(rb::cube(rb::Page::Streamed), rb::kCube);
    QCOMPARE(rb::cube(rb::Page::Raytraced), rb::kRaytraced);
    // The particle window: three different grounds, so the plate must follow the page.
    QCOMPARE(rb::particle(rb::Page::Local), rb::kParticleLocal);
    QCOMPARE(rb::particle(rb::Page::Streamed), rb::kParticleStreamed);
    QCOMPARE(rb::particle(rb::Page::Raytraced), rb::kRaytraced);
    QVERIFY(rb::kParticleLocal != rb::kParticleStreamed);
}

void TestColourBarLayout::aStripOfManyBarsStaysWithinItsShare()
{
    // Five bars of 116 px (slim: 90 px) beside a 1190 px view: the quarter is 297 px.
    const QVector<int> full(5, 116), slim(5, 90);
    const double view = 1190.0;
    const cb::StackPlan plan = cb::planStack(view, full, slim);
    QVERIFY(plan.strip <= cb::kCaptionShare * view);
    QVERIFY(plan.rows >= 2);
    QCOMPARE(plan.perRow, (5 + plan.rows - 1) / plan.rows);
    // Two bars of that width fit in one full row; nothing changes for them.
    const cb::StackPlan two = cb::planStack(view, QVector<int>(2, 116), QVector<int>(2, 90));
    QVERIFY(!two.slim);
    QCOMPARE(two.rows, 1);
    QCOMPARE(two.strip, cb::stackStripWidth(QVector<int>(2, 116), 1, false));
    // A narrower view goes slim before it goes to rows.
    const double narrower = (cb::stackStripWidth(QVector<int>(3, 116), 1, false) - 1) / cb::kCaptionShare;
    const cb::StackPlan three = cb::planStack(narrower, QVector<int>(3, 116), QVector<int>(3, 60));
    QVERIFY(three.slim);
    QCOMPARE(three.rows, 1);
    // Nothing fits: the narrowest form is kept, in at most kMaxStackRows rows.
    const cb::StackPlan tiny = cb::planStack(100.0, full, slim);
    QVERIFY(tiny.slim);
    QCOMPARE(tiny.rows, cb::kMaxStackRows);
    // Never more rows than bars; a view not laid out yet shows the full bars in one row.
    QCOMPARE(cb::planStack(100.0, QVector<int>(2, 116), QVector<int>(2, 90)).rows, 2);
    const cb::StackPlan unlaid = cb::planStack(0.0, full, slim);
    QVERIFY(!unlaid.slim);
    QCOMPARE(unlaid.rows, 1);
    QCOMPARE(cb::planStack(500.0, {}, {}).strip, 0);
    // The rows are the ones that hold a bar: four bars asked in three rows stand in two.
    const cb::StackPlan four = cb::planStack(100.0, QVector<int>(4, 116), QVector<int>(4, 90));
    QCOMPARE(four.perRow, 2);
    QCOMPARE(four.rows, 2);
    // A row is as wide as its bars and gaps; the strip adds the gap to the data and the margin.
    QCOMPARE(cb::stackStripWidth({ 100, 80, 60 }, 2, false),
             cb::kDataGap + 100 + cb::kBarGap + 80 + cb::kColumnMargin);
    QCOMPARE(cb::stackStripWidth({ 100, 80, 60 }, 3, true),
             cb::kSlimGap + 100 + cb::kSlimMargin);
}

void TestColourBarLayout::stackedRowsShareTheBarsExtent()
{
    const QPair<int, int> whole = cb::verticalExtent(800, std::nullopt, 44, 0);
    QCOMPARE(cb::stackRowSpan(800, 1, 0), whole);
    for (int rows : { 2, 3 }) {
        int previousBottom = whole.first - cb::kRowGap;
        for (int row = 0; row < rows; ++row) {
            const QPair<int, int> span = cb::stackRowSpan(800, rows, row);
            QCOMPARE(span.first - previousBottom, cb::kRowGap);   // a gap between rows
            QVERIFY(span.second > 0);
            previousBottom = span.first + span.second;
        }
        QVERIFY(previousBottom <= whole.first + whole.second);   // never past the usual extent
    }
}

void TestColourBarLayout::theMasterBarStandsOnlyWhereNothingElseHasBars()
{
    using visivo::colourbar::masterBarShown;
    // Issue #916: the plain view has the master bar; a blend's channels and the panels have
    // their own, and the master bar beside them would repeat one.
    QVERIFY(masterBarShown(0, 0));
    QVERIFY(!masterBarShown(3, 0));   // a blend of three layers
    QVERIFY(!masterBarShown(0, 2));   // a 1 x 2 split
    QVERIFY(!masterBarShown(0, 4));
    QVERIFY(!masterBarShown(2, 2));
}
