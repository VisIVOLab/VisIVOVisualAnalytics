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
