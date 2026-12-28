// test_overlay_tree_rows.cpp
// See TestOverlayTreeRows.h.

#include "TestOverlayTreeRows.h"

#include "OverlayTreeRows.h"

#include <QTest>

using namespace Qt::StringLiterals;
namespace vo = visivo::overlays;

void TestOverlayTreeRows::aCatalogueRowSaysHowManySourcesAndWhatColour()
{
    const vo::OverlayRow row = vo::catalogueRow(214, true, u"#ff7326"_s, false);
    QCOMPARE(row.key, vo::catalogueKey());
    QCOMPARE(row.kind, vo::Kind::Catalogue);
    QCOMPARE(row.text, u"Catalogue · 214 sources"_s);
    QCOMPARE(row.color, u"#ff7326"_s);
    QVERIFY(row.canColour);
    QVERIFY(row.visible);
    // One source reads in the singular.
    QCOMPARE(vo::catalogueRow(1, false, u"#ff7326"_s, false).text, u"Catalogue · 1 source"_s);
    QVERIFY(!vo::catalogueRow(1, false, u"#ff7326"_s, false).visible);
}

void TestOverlayTreeRows::aCatalogueColouredByBandHasNoSingleColour()
{
    // VLKB sources are coloured by band: there is no one colour to show or set.
    const vo::OverlayRow row = vo::catalogueRow(40, true, u"#ff7326"_s, true);
    QVERIFY(row.color.isEmpty());
    QVERIFY(!row.canColour);
}

void TestOverlayTreeRows::aContourSetIsKnownByItsLayerNotByItsPlace()
{
    int a = 0, b = 0;
    const QString keyA = vo::contourSetKey(&a);
    const QString keyB = vo::contourSetKey(&b);
    QVERIFY(keyA != keyB);
    QCOMPARE(keyA, vo::contourSetKey(&a));   // stable: the same layer, the same key
    QCOMPARE(vo::kindOfKey(keyA), vo::Kind::Contours);
    QCOMPARE(vo::kindOfKey(vo::ownContoursKey()), vo::Kind::Contours);
    QCOMPARE(vo::kindOfKey(vo::catalogueKey()), vo::Kind::Catalogue);
    const vo::OverlayRow row = vo::contourRow(keyA, u"HI moment 0"_s, false, QStringList());
    QCOMPARE(row.text, u"Contours · HI moment 0"_s);
    QVERIFY(!row.visible);
    QVERIFY(row.color.isEmpty());
    QVERIFY(row.canColour);   // choosing a colour turns the set to a single one
}

void TestOverlayTreeRows::aContourSetsSwatchIsTheColoursOfItsLines()
{
    // One colour for every level: the swatch is that colour.
    const QString orange = u"#ff6633"_s;
    vo::OverlayRow row = vo::contourRow(vo::ownContoursKey(), u"a"_s, true, { orange, orange });
    QCOMPARE(row.color, orange);
    QVERIFY(row.colors.isEmpty());
    // By level: stripes, and no single colour. Cycled colours are listed once.
    const QStringList two{ u"#ff0000"_s, u"#0000ff"_s };
    row = vo::contourRow(vo::ownContoursKey(), u"a"_s, true, two + two);
    QVERIFY(row.color.isEmpty());
    QCOMPARE(row.colors, two);
    // A map over many levels is sampled, both ends kept.
    QStringList ramp;
    for (int i = 0; i < 15; ++i)
        ramp << u"#0000%1"_s.arg(i * 16, 2, 16, QLatin1Char('0'));
    const QStringList picked = vo::swatchColours(ramp);
    QCOMPARE(picked.size(), 6);
    QCOMPARE(picked.first(), ramp.first());
    QCOMPARE(picked.last(), ramp.last());
}

void TestOverlayTreeRows::theViewIsUpdatedInPlaceWhenTheRowsAreTheSame()
{
    vo::OverlayTreeView view;
    QVERIFY(view.isEmpty());
    int set = 0;
    view.rows.push_back(vo::catalogueRow(5, true, u"#ff7326"_s, false));
    view.rows.push_back(
            vo::contourRow(vo::contourSetKey(&set), u"dust"_s, true, { u"#00ff00"_s }));
    QCOMPARE(view.title(), u"Overlays (2)"_s);
    const QString before = view.signature();
    // Hiding a row or changing a colour keeps the signature: the rows are rewritten
    // in place and the user's selection stays.
    view.rows[1].visible = false;
    view.rows[0].color = u"#123456"_s;
    QCOMPARE(view.signature(), before);
    // Another row changes it.
    view.rows.pop_back();
    QVERIFY(view.signature() != before);
    QVERIFY(view.find(vo::catalogueKey()) != nullptr);
    QVERIFY(view.find(vo::ownContoursKey()) == nullptr);
}

void TestOverlayTreeRows::severalCataloguesAreKnownByTheirOwnId()
{
    // VLKB sources and filaments side by side (#889): two rows, each with its name.
    const vo::OverlayRow a = vo::catalogueRow(1, u"VLKB compact sources"_s, 12, true, u"#ff7326"_s, true);
    const vo::OverlayRow b = vo::catalogueRow(2, u"VLKB filaments"_s, 1, false, u"#46dc78"_s, false);
    QCOMPARE(a.text, u"VLKB compact sources · 12 sources"_s);
    QCOMPARE(b.text, u"VLKB filaments · 1 source"_s);
    QVERIFY(a.key != b.key);
    QVERIFY(!a.canColour);   // by band
    QVERIFY(b.canColour);
    QVERIFY(!b.visible);
    // The id inside the key is what the window looks the overlay up by.
    QCOMPARE(vo::catalogueIdOfKey(a.key), 1);
    QCOMPARE(vo::catalogueIdOfKey(b.key), 2);
    QCOMPARE(vo::kindOfKey(b.key), vo::Kind::Catalogue);
    QCOMPARE(vo::catalogueIdOfKey(vo::catalogueKey()), -1);        // the old single key
    QCOMPARE(vo::catalogueIdOfKey(vo::ownContoursKey()), -1);      // another kind of row
    // Both rows are in one view, and removing one leaves the other's key unchanged.
    vo::OverlayTreeView view;
    view.rows = { a, b };
    QCOMPARE(view.title(), u"Overlays (2)"_s);
    QVERIFY(view.find(vo::catalogueKey(2)) != nullptr);
    view.rows.erase(view.rows.begin());
    QVERIFY(view.find(vo::catalogueKey(2)) != nullptr);
    QVERIFY(view.find(vo::catalogueKey(1)) == nullptr);
}

void TestOverlayTreeRows::aMeasurementAndAnAnnotationAreRowsKnownByTheirKeys()
{
    visivo::meas::MeasurementList list;
    const auto &m = list.add(visivo::meas::Kind::Ruler, { { 0., 0. }, { 3., 4. } }, u"20.5\u2032"_s);
    const vo::OverlayRow row = vo::measurementRow(m);
    QCOMPARE(row.text, u"Ruler 1 \u00b7 20.5\u2032"_s);
    QCOMPARE(row.kind, vo::Kind::Measurement);
    QCOMPARE(vo::kindOfKey(row.key), vo::Kind::Measurement);
    QVERIFY(row.visible);
    QVERIFY(!row.canColour);

    const vo::OverlayRow arrow = vo::annotationRow(4, true, 2, u"bright knot"_s, false);
    QCOMPARE(arrow.text, u"Arrow 2 \u00b7 bright knot"_s);
    QCOMPARE(arrow.key, vo::annotationKey(4));
    QCOMPARE(vo::kindOfKey(arrow.key), vo::Kind::Annotation);
    QCOMPARE(vo::annotationIdOfKey(arrow.key), 4);
    QVERIFY(!arrow.visible);
    // An arrow without a label, and a long text cut to one line.
    QCOMPARE(vo::annotationRow(5, true, 1, QString(), true).text, u"Arrow 1"_s);
    const vo::OverlayRow longText = vo::annotationRow(6, false, 3, QString(80, QLatin1Char('x')), true);
    QVERIFY(longText.text.startsWith(u"Text 3 \u00b7 "_s));
    QVERIFY(longText.text.endsWith(u"\u2026"_s));
    QVERIFY(longText.text.size() < 50);
    // The old kinds keep their keys.
    QCOMPARE(vo::kindOfKey(vo::catalogueKey()), vo::Kind::Catalogue);
    QCOMPARE(vo::annotationIdOfKey(vo::catalogueKey()), 0);
}

void TestOverlayTreeRows::annotationRowsFollowTheAnnotationsSwitch()
{
    // Switch on: the row shows the annotation's own tick and can be changed.
    const vo::OverlayRow on = vo::annotationRow(1, false, 1, u"a"_s, true, true);
    QVERIFY(on.visible);
    // Switch off: nothing is drawn, so no row is ticked.
    const vo::OverlayRow off = vo::annotationRow(1, false, 1, u"a"_s, true, false);
    QVERIFY(!off.visible);
    QVERIFY(off.tooltip.contains(u"switched off"_s));
    // The tick the user gave it is not lost: it is the annotation's, and shows again.
    QVERIFY(!vo::annotationRow(2, true, 1, u"b"_s, false, true).visible);
}

void TestOverlayTreeRows::annotationIdsAreNeverGivenTwice()
{
    std::vector<vo::AnnotationTag> items{ { false, 0, 0 }, { true, 0, 0 } };
    int last = vo::numberAnnotations(items, 0);
    QCOMPARE(items[0].id, 1);
    QCOMPARE(items[1].id, 2);
    QCOMPARE(last, 2);
    // The last one is deleted, another is placed: it must not take id 2 again.
    items.pop_back();
    items.push_back({ false, 0, 0 });
    last = vo::numberAnnotations(items, last);
    QCOMPARE(items[0].id, 1);
    QCOMPARE(items[1].id, 3);
    QCOMPARE(last, 3);
    // An id met twice (handed over from another window) is replaced by a fresh one.
    std::vector<vo::AnnotationTag> clash{ { false, 5, 1 }, { false, 5, 2 } };
    last = vo::numberAnnotations(clash, 0);
    QCOMPARE(clash[0].id, 5);
    QCOMPARE(clash[1].id, 6);
    QCOMPARE(last, 6);
}

void TestOverlayTreeRows::annotationNumbersAreCountedPerKind()
{
    std::vector<vo::AnnotationTag> items{ { true, 0, 0 }, { false, 0, 0 }, { true, 0, 0 } };
    vo::numberAnnotations(items, 0);
    QCOMPARE(items[0].number, 1);   // Arrow 1
    QCOMPARE(items[1].number, 1);   // Text 1
    QCOMPARE(items[2].number, 2);   // Arrow 2
    // One placed later takes the next after the highest of its kind; numbers kept stay.
    items.push_back({ true, 0, 0 });
    vo::numberAnnotations(items, 3);
    QCOMPARE(items[0].number, 1);
    QCOMPARE(items[3].number, 3);
}
