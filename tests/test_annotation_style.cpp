// test_annotation_style.cpp
// See TestAnnotationStyle.h.

#include "TestAnnotationStyle.h"

#include "AnnotationStyle.h"
#include "OverlayTreeRows.h"
#include "PublicationFigureSpec.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

using namespace Qt::StringLiterals;
using namespace visivo::annot;
using visivo::regions::LineStyle;

namespace {
AnnotationStyle styled()
{
    AnnotationStyle s;
    s.look.color = u"red"_s;
    s.look.labelSize = 20;
    s.look.lineWidth = 3.5;
    s.look.lineStyle = LineStyle::Dashed;
    s.bold = false;
    s.halo = false;
    s.headSize = 12.0;
    return s;
}
}   // namespace

void TestAnnotationStyle::aFileWithoutStyleLoadsAsTodaysLook()
{
    const AnnotationStyle s = fromJson(QJsonObject());   // an annotation file from before the style
    QVERIFY(s == AnnotationStyle());
    QVERIFY(s.bold);
    QVERIFY(s.halo);
    QVERIFY(s.look.color.isEmpty());
    QCOMPARE(s.headSize, 0.0);
}

void TestAnnotationStyle::aStyleSurvivesItsJson()
{
    const AnnotationStyle back = fromJson(toJson(styled()));
    QVERIFY(back == styled());
    // The default round-trips as the default.
    QVERIFY(fromJson(toJson(AnnotationStyle())) == AnnotationStyle());
}

void TestAnnotationStyle::aMalformedStyleKeepsTheDefaults()
{
    const QJsonObject bad{ { u"width"_s, u"wide"_s }, { u"head_size"_s, -4.0 },
                           { u"label_size"_s, 9999 }, { u"bold"_s, u"yes"_s },
                           { u"style"_s, u"zigzag"_s } };
    const AnnotationStyle s = fromJson(bad);
    QCOMPARE(s.look.lineWidth, 0.0);
    QCOMPARE(s.headSize, 0.0);
    QVERIFY(s.look.labelSize <= visivo::regions::kMaxLabelSize);
    QVERIFY(s.bold);   // not a bool: the default
    QCOMPARE(int(s.look.lineStyle), int(LineStyle::Solid));
    QCOMPARE(fromJson(QJsonObject{ { u"head_size"_s, 1e9 } }).headSize, kMaxHeadSize);
}

void TestAnnotationStyle::theDefaultsStandForTheWindowsOwnValues()
{
    const AnnotationStyle d;
    QCOMPARE(effectiveFontSize(d), 14);
    QCOMPARE(effectiveArrowWidth(d), 2.0);
    QCOMPARE(effectiveHeadSize(d), 8.0);
    const AnnotationStyle s = styled();
    QCOMPARE(effectiveFontSize(s), 20);
    QCOMPARE(effectiveArrowWidth(s), 3.5);
    QCOMPARE(effectiveHeadSize(s), 12.0);
}

void TestAnnotationStyle::theFigureGetsOnlyWhatWasSet()
{
    // Nothing set and the window's zoom unknown: the window's yellow (never the figure's white),
    // and no size, so the figure keeps its own label size.
    const QJsonObject text = textProps(AnnotationStyle());
    QCOMPARE(text.value(u"color"_s).toString(), u"#ffff4d"_s);
    QVERIFY(!text.contains(u"fontsize"_s));
    QVERIFY(!text.contains(u"px_per_screen"_s));
    QCOMPARE(text.value(u"bold"_s).toBool(), true);
    QCOMPARE(text.value(u"halo"_s).toBool(), true);
    const QJsonObject arrow = arrowProps(AnnotationStyle());
    QCOMPARE(arrow.value(u"color"_s).toString(), u"#ffff4d"_s);
    QVERIFY(!arrow.contains(u"width"_s));
    QVERIFY(!arrow.contains(u"head_size"_s));
}

void TestAnnotationStyle::theFigureGetsTheWindowsSizeAtItsZoom()
{
    // With the zoom: the effective sizes of the window (screen pixels) and the scale to turn
    // them into a share of the picture.
    const QJsonObject text = textProps(AnnotationStyle(), 2.5);
    QCOMPARE(text.value(u"fontsize"_s).toInt(), kDefaultFontSize);
    QCOMPARE(text.value(u"px_per_screen"_s).toDouble(), 2.5);
    const QJsonObject arrow = arrowProps(AnnotationStyle(), 2.5);
    QCOMPARE(arrow.value(u"width"_s).toDouble(), kDefaultArrowWidth);
    QCOMPARE(arrow.value(u"head_size"_s).toDouble(), kDefaultHeadSize);
    QCOMPARE(arrow.value(u"px_per_screen"_s).toDouble(), 2.5);
    // On a 2x screen VTK draws the 2-wide line 1 logical pixel wide, as the text's pixels count.
    QCOMPARE(arrowProps(AnnotationStyle(), 2.5, 2.0).value(u"width"_s).toDouble(),
             kDefaultArrowWidth / 2.0);
}

void TestAnnotationStyle::theFigureCarriesColourSizeWeightHaloAndArrow()
{
    namespace vf = visivo::figure;
    vf::Note note;
    note.arrow = true;
    note.text = u"jet"_s;
    note.x = 10;
    note.y = 20;
    note.tipX = 13;
    note.tipY = 24;
    note.style = styled();
    const QJsonArray regions = vf::noteRegions({ note });
    QCOMPARE(regions.size(), 2);   // the arrow, then its text
    const QJsonObject arrow = regions.at(0).toObject().value(u"props"_s).toObject();
    QCOMPARE(arrow.value(u"color"_s).toString(), u"red"_s);
    QCOMPARE(arrow.value(u"width"_s).toDouble(), 3.5);
    QCOMPARE(arrow.value(u"dash"_s).toBool(), true);
    QCOMPARE(arrow.value(u"head_size"_s).toDouble(), 12.0);
    const QJsonObject text = regions.at(1).toObject().value(u"props"_s).toObject();
    QCOMPARE(text.value(u"color"_s).toString(), u"red"_s);
    QCOMPARE(text.value(u"fontsize"_s).toInt(), 20);
    QCOMPARE(text.value(u"bold"_s).toBool(), false);
    QCOMPARE(text.value(u"halo"_s).toBool(), false);
    // A dotted shaft says so in the dash list the backend reads.
    AnnotationStyle dotted;
    dotted.look.lineStyle = LineStyle::Dotted;
    QVERIFY(!arrowProps(dotted).value(u"dashlist"_s).toString().isEmpty());
}

void TestAnnotationStyle::aSolidShaftHasNoDashes()
{
    QCOMPARE(shaftDashes(AnnotationStyle(), 3.0)[0], 0.0);
    const auto dashed = shaftDashes(styled(), 1.0);
    QVERIFY(dashed[0] > 0.0 && dashed[1] > 0.0);
    // Dashes keep their length on the screen: 4 image pixels per screen pixel, 4 times as long.
    QCOMPARE(shaftDashes(styled(), 4.0)[0], 4.0 * dashed[0]);
}

void TestAnnotationStyle::aClickFindsTheTextOrTheShaft()
{
    // A text 60 x 14 px with its lower left corner at (100, 100); an arrow from there to (200, 100).
    QVERIFY(hitsAnnotation(120, 108, 100, 100, 60, 14, false, 0, 0, 4));    // inside
    QVERIFY(hitsAnnotation(98, 100, 100, 100, 60, 14, false, 0, 0, 4));     // just outside: tolerance
    QVERIFY(!hitsAnnotation(120, 130, 100, 100, 60, 14, false, 0, 0, 4));   // above it
    QVERIFY(!hitsAnnotation(190, 102, 100, 100, 60, 14, false, 200, 100, 4));   // not an arrow
    QVERIFY(hitsAnnotation(190, 102, 100, 100, 60, 14, true, 200, 100, 4));    // on the shaft
    QVERIFY(!hitsAnnotation(190, 110, 100, 100, 60, 14, true, 200, 100, 4));   // beside it
    QVERIFY(!hitsAnnotation(210, 100, 100, 100, 60, 14, true, 200, 100, 4));   // past the tip
    // An empty text is its anchor.
    QVERIFY(hitsAnnotation(101, 101, 100, 100, 0, 0, false, 0, 0, 4));
}

void TestAnnotationStyle::theSessionRowTakesTheAnnotationsColour()
{
    namespace vo = visivo::overlays;
    QCOMPARE(vo::annotationRow(1, false, 1, u"a"_s, true).color, u"#ffff4d"_s);
    QCOMPARE(vo::annotationRow(1, false, 1, u"a"_s, true, true, u"red"_s).color, u"red"_s);
}

void TestAnnotationStyle::editingANoteLeavesTheArrowFieldsOfTheLastStyle()
{
    AnnotationStyle last = styled();   // an arrow edited before: dashed, 3.5 px, head 12
    AnnotationStyle edited;            // a note edited now: new colour, size, bold and halo
    edited.look.color = u"cyan"_s;
    edited.look.labelSize = 9;
    edited.bold = false;
    edited.halo = true;
    const AnnotationStyle next = styleToRemember(last, edited, false);
    QCOMPARE(next.look.color, u"cyan"_s);
    QCOMPARE(next.look.labelSize, 9);
    QCOMPARE(next.bold, false);
    QCOMPARE(next.halo, true);
    // Not touched: the arrow's own fields.
    QCOMPARE(next.look.lineWidth, 3.5);
    QCOMPARE(int(next.look.lineStyle), int(LineStyle::Dashed));
    QCOMPARE(next.headSize, 12.0);
}

void TestAnnotationStyle::editingAnArrowSetsEveryField()
{
    const AnnotationStyle next = styleToRemember(AnnotationStyle(), styled(), true);
    QVERIFY(next == styled());
}

void TestAnnotationStyle::aNoteKeepsItsWordsWhenEmptied()
{
    QCOMPARE(acceptedText(false, u"  "_s, u"Nucleus"_s), u"Nucleus"_s);
    QCOMPARE(acceptedText(false, QString(), u"Nucleus"_s), u"Nucleus"_s);
    QCOMPARE(acceptedText(false, u"Core"_s, u"Nucleus"_s), u"Core"_s);
    // An arrow's label may be empty.
    QCOMPARE(acceptedText(true, QString(), u"jet"_s), QString());
}

void TestAnnotationStyle::aDesktopNoteWithTheDefaultStyleGetsTheHalo()
{
    // The figure follows the window: an untouched note is bold with a halo, not in a box.
    namespace vf = visivo::figure;
    vf::Note note;
    note.text = u"Nucleus"_s;
    const QJsonObject props = vf::noteRegions({ note }).at(0).toObject().value(u"props"_s).toObject();
    QCOMPARE(props.value(u"halo"_s).toBool(), true);
    QCOMPARE(props.value(u"bold"_s).toBool(), true);
}

void TestAnnotationStyle::aTextNotYetMeasuredIsStillClickableAcrossItsWidth()
{
    // 12 letters at 14 px, bold: wider than 100 px and about 18 px high.
    const auto size = estimatedTextSize(u"Bright knot!"_s, 14, true);
    QVERIFY(size[0] > 100.0 && size[0] < 130.0);
    QVERIFY(size[1] >= 14.0 && size[1] < 25.0);
    // A click in the middle of the text hits it with the estimate, not with no size at all.
    QVERIFY(hitsAnnotation(150, 108, 100, 100, size[0], size[1], false, 0, 0, 4));
    QVERIFY(!hitsAnnotation(150, 108, 100, 100, 0, 0, false, 0, 0, 4));
    // Two lines are twice as high; an empty text has no size.
    QCOMPARE(estimatedTextSize(u"a\nb"_s, 10, false)[1], 2 * estimatedTextSize(u"a"_s, 10, false)[1]);
    QCOMPARE(estimatedTextSize(QString(), 14, true)[0], 0.0);
}

void TestAnnotationStyle::aNewArrowsHeadFollowsTheZoom()
{
    // Zoomed out on a big image (10 image pixels per screen pixel): 140 image pixels, so it shows.
    QCOMPARE(headForZoom(10.0), 140.0);
    // Zoomed in, never below the default head; unknown zoom: left to the default.
    QCOMPARE(headForZoom(0.1), kDefaultHeadSize);
    QCOMPARE(headForZoom(0.0), 0.0);
    QCOMPARE(headForZoom(1e9), kMaxHeadSize);
}

void TestAnnotationStyle::theDistanceToAnnotationIsTheNearestOfTextAndShaft()
{
    // Inside the text: 0. Beside it: the gap. An arrow from (100, 100) to (200, 100): the shaft.
    QCOMPARE(annotationDistance(120, 108, 100, 100, 60, 14, false, 0, 0), 0.0);
    QCOMPARE(annotationDistance(95, 105, 100, 100, 60, 14, false, 0, 0), 5.0);
    QCOMPARE(annotationDistance(150, 130, 100, 100, 60, 14, true, 200, 100), 16.0);   // the text is nearer
    QCOMPARE(annotationDistance(190, 103, 100, 100, 60, 14, true, 200, 100), 3.0);
    // The corner is measured as a distance, not as a square.
    QVERIFY(annotationDistance(170, 120, 100, 100, 60, 14, false, 0, 0) > 11.0);   // 10 across, 6 up
}
