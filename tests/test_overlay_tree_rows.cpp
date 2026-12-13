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
    const vo::OverlayRow row = vo::contourRow(keyA, u"HI moment 0"_s, false, QString());
    QCOMPARE(row.text, u"Contours · HI moment 0"_s);
    QVERIFY(!row.visible);
    QVERIFY(row.color.isEmpty());
    QVERIFY(row.canColour);   // choosing a colour turns the set to a single one
}

void TestOverlayTreeRows::theViewIsUpdatedInPlaceWhenTheRowsAreTheSame()
{
    vo::OverlayTreeView view;
    QVERIFY(view.isEmpty());
    int set = 0;
    view.rows.push_back(vo::catalogueRow(5, true, u"#ff7326"_s, false));
    view.rows.push_back(vo::contourRow(vo::contourSetKey(&set), u"dust"_s, true, u"#00ff00"_s));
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
