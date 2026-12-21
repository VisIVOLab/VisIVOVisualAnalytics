// test_catalogue_columns.cpp
// See TestCatalogueColumns.h.

#include "TestCatalogueColumns.h"

#include "BackendClient.h"
#include "CatalogueOverlayPolicy.h"
#include "CatalogueTableModel.h"
#include "CrossmatchOverlay.h"
#include "OverlayTreeRows.h"

#include <QBrush>
#include <QFont>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;
namespace vo = visivo::overlays;

namespace {

const QByteArray kAnswer = R"({
  "valid": true, "error": "", "n_sources": 2, "truncated": false,
  "centre_ra_deg": 10.0, "centre_dec_deg": 20.0, "search_radius_deg": 0.1,
  "extra_fields": ["Jmag [mag]", "Qflg", "e_Jmag"],
  "sources": [
    {"ra_deg": 10.0, "dec_deg": 20.0, "name": "A", "catalogue_id": "2MASS",
     "separation_arcsec": 0.0, "extra": ["12.5", "AAA", "0.02"]},
    {"ra_deg": 10.1, "dec_deg": 20.1, "name": "B", "catalogue_id": "2MASS",
     "separation_arcsec": 5.0, "extra": ["", "AAU", ""]}
  ]})";

CatalogueOverlayEntry marker(const QString &label, double ra, double dec)
{
    CatalogueOverlayEntry e;
    e.label = label;
    e.raDeg = ra;
    e.decDeg = dec;
    return e;
}

}   // namespace

void TestCatalogueColumns::crossmatchAnswerKeepsTheCataloguesColumnsInOrder()
{
    const BackendCrossmatchResult r = BackendClient::parseCrossmatch(kAnswer);
    QVERIFY(r.valid);
    QCOMPARE(r.extraFields, QStringList({ u"Jmag [mag]"_s, u"Qflg"_s, u"e_Jmag"_s }));
    QCOMPARE(r.sources.size(), 2);
    QCOMPARE(r.sources[0].extra.size(), 3);
    QCOMPARE(r.sources[0].extra[0], qMakePair(u"Jmag [mag]"_s, u"12.5"_s));
    QCOMPARE(r.sources[0].extra[2], qMakePair(u"e_Jmag"_s, u"0.02"_s));
    // A source without a value for a column has an empty one, in the same place.
    QCOMPARE(r.sources[1].extra[0], qMakePair(u"Jmag [mag]"_s, QString()));
    QCOMPARE(r.sources[1].extra[1].second, u"AAU"_s);
}

void TestCatalogueColumns::crossmatchAnswerFromAnOlderBackendHasNoColumns()
{
    const QByteArray old = R"({"valid": true, "n_sources": 1, "sources": [
        {"ra_deg": 1.0, "dec_deg": 2.0, "name": "X", "catalogue_id": "SIMBAD",
         "separation_arcsec": 1.0}]})";
    const BackendCrossmatchResult r = BackendClient::parseCrossmatch(old);
    QVERIFY(r.valid);
    QVERIFY(r.extraFields.isEmpty());
    QVERIFY(r.sources[0].extra.isEmpty());
}

void TestCatalogueColumns::crossmatchOverlayCarriesTheColumnsToTheEntries()
{
    const auto parsed = vo::crossmatchOverlay(BackendClient::parseCrossmatch(kAnswer), u"2MASS"_s);
    QVERIFY(parsed.valid);
    QCOMPARE(parsed.sourceLabel, u"Cross-match (2MASS)"_s);
    QCOMPARE(parsed.extraFields.size(), 3);
    QCOMPARE(parsed.entries.size(), std::size_t(2));
    QCOMPARE(parsed.entries[0].label, u"A"_s);
    QCOMPARE(parsed.entries[0].extra.size(), 3);
}

void TestCatalogueColumns::tableHasNoSizeAndAngleColumnsForAPointCatalogue()
{
    const std::vector<CatalogueOverlayEntry> entries{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4) };
    CatalogueTableModel model;
    model.setEntries(&entries);
    QVERIFY(!model.hasSizeColumns());
    QCOMPARE(model.columnCount(), 6);
    for (int c = 0; c < model.columnCount(); ++c) {
        const QString h = model.headerData(c, Qt::Horizontal, Qt::DisplayRole).toString();
        QVERIFY2(h != u"Size"_s && h != u"Angle"_s, qPrintable(h));
    }
}

void TestCatalogueColumns::tableKeepsSizeAndAngleWhenASourceHasASize()
{
    std::vector<CatalogueOverlayEntry> entries{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4) };
    entries[1].radiusX = 3.0;
    entries[1].radiusY = 2.0;
    CatalogueTableModel model;
    model.setEntries(&entries);
    QVERIFY(model.hasSizeColumns());
    QCOMPARE(model.columnCount(), 8);
    QCOMPARE(model.headerData(6, Qt::Horizontal, Qt::DisplayRole).toString(), u"Size"_s);
    QCOMPARE(model.headerData(7, Qt::Horizontal, Qt::DisplayRole).toString(), u"Angle"_s);
}

void TestCatalogueColumns::tableCaptionsTheDrawnShapeAsShape()
{
    const std::vector<CatalogueOverlayEntry> entries{ marker(u"A"_s, 1, 2) };
    CatalogueTableModel model;
    model.setEntries(&entries);
    QCOMPARE(model.headerData(1, Qt::Horizontal, Qt::DisplayRole).toString(), u"Shape"_s);
    QCOMPARE(model.data(model.index(0, 1)).toString(), u"Point"_s);
}

void TestCatalogueColumns::tableShowsTheCataloguesColumnsAfterTheFixedOnes()
{
    std::vector<CatalogueOverlayEntry> entries{ marker(u"A"_s, 1, 2) };
    entries[0].extra = { { u"Jmag [mag]"_s, u"12.5"_s }, { u"Qflg"_s, u"AAA"_s } };
    CatalogueTableModel model;
    model.setExtraFields({ u"Jmag [mag]"_s, u"Qflg"_s });
    model.setEntries(&entries);
    // Without Size and Angle the first of them is the seventh column.
    QCOMPARE(model.columnCount(), 8);
    QCOMPARE(model.headerData(6, Qt::Horizontal, Qt::DisplayRole).toString(), u"Jmag [mag]"_s);
    QCOMPARE(model.data(model.index(0, 6)).toString(), u"12.5"_s);
    QCOMPARE(model.data(model.index(0, 7)).toString(), u"AAA"_s);
}

void TestCatalogueColumns::tableGreysTheHiddenSourcesAndSaysSo()
{
    const std::vector<CatalogueOverlayEntry> entries{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4) };
    QSet<int> hidden;
    CatalogueTableModel model;
    model.setEntries(&entries);
    model.setHiddenEntries(&hidden);
    QVERIFY(!model.data(model.index(1, 0), Qt::ForegroundRole).isValid());
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    hidden.insert(1);
    model.hiddenEntriesChanged();
    QVERIFY(changed.count() >= 1);
    QVERIFY(!model.data(model.index(0, 0), Qt::ForegroundRole).isValid());
    QVERIFY(model.data(model.index(1, 0), Qt::ForegroundRole).isValid());
    QVERIFY(model.data(model.index(1, 3), Qt::ForegroundRole).canConvert<QBrush>());
    // The row is still there, with its values.
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.data(model.index(1, 0)).toString(), u"B  (hidden)"_s);
    QCOMPARE(model.data(model.index(0, 0)).toString(), u"A"_s);
    QVERIFY(model.data(model.index(1, 0), Qt::FontRole).value<QFont>().italic());
    QVERIFY(!model.data(model.index(0, 0), Qt::FontRole).isValid());
}

void TestCatalogueColumns::hiddenSourcesAreLeftOutOfTheOutlines()
{
    // Three markers of two outlines (a cross) each.
    const std::vector<int> first{ 0, 2, 4 };
    const std::vector<int> count{ 2, 2, 2 };
    const std::vector<QString> band(6);
    const auto none = vo::shownPolylines(first, count, band, {}, {}, 6);
    QCOMPARE(std::count(none.begin(), none.end(), char(1)), 6);
    const auto some = vo::shownPolylines(first, count, band, {}, { 1 }, 6);
    QCOMPARE(std::count(some.begin(), some.end(), char(1)), 4);
    QCOMPARE(int(some[2]), 0);
    QCOMPARE(int(some[3]), 0);
    QCOMPARE(int(some[4]), 1);
    // An index that is not a source of the overlay is ignored.
    const auto stray = vo::shownPolylines(first, count, band, {}, { 7, -1 }, 6);
    QCOMPARE(std::count(stray.begin(), stray.end(), char(1)), 6);
}

void TestCatalogueColumns::aBandAndAHiddenSourceCombine()
{
    const std::vector<int> first{ 0, 1, 2 };
    const std::vector<int> count{ 1, 1, 1 };
    const std::vector<QString> band{ u"70"_s, u"160"_s, u"70"_s };
    const auto shown = vo::shownPolylines(first, count, band, { u"160"_s }, { 2 }, 3);
    QCOMPARE(int(shown[0]), 1);
    QCOMPARE(int(shown[1]), 0);   // its band is off
    QCOMPARE(int(shown[2]), 0);   // the user hid it
}

void TestCatalogueColumns::hiddenSourcesSurviveTheSameCatalogueReadAgain()
{
    const std::vector<CatalogueOverlayEntry> before{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4),
                                                     marker(u"C"_s, 5, 6) };
    // The catalogue comes back in another order, with one more source.
    const std::vector<CatalogueOverlayEntry> after{ marker(u"C"_s, 5, 6), marker(u"D"_s, 7, 8),
                                                    marker(u"B"_s, 3, 4), marker(u"A"_s, 1, 2) };
    const QSet<int> carried = vo::carryHiddenEntries(before, { 1, 2 }, after);   // B and C
    QCOMPARE(carried, QSet<int>({ 0, 2 }));
    QVERIFY(vo::carryHiddenEntries(before, {}, after).isEmpty());
}

void TestCatalogueColumns::overlayRowSaysHowManySourcesAreShown()
{
    const auto all = vo::catalogueRow(3, u"Cross-match (simbad)"_s, 788, true, u"#ff7326"_s, false);
    QCOMPARE(all.text, u"Cross-match (simbad) · 788 sources"_s);
    const auto some = vo::catalogueRow(3, u"Cross-match (simbad)"_s, 788, true, u"#ff7326"_s, false, 776);
    QCOMPARE(some.text, u"12 of 788 shown · Cross-match (simbad)"_s);
}

void TestCatalogueColumns::aGroupHeadStandsForItsBands()
{
    std::vector<CatalogueOverlayEntry> entries{ marker(u"S"_s, 1, 2), marker(u"S"_s, 1, 2),
                                                marker(u"T"_s, 3, 4) };
    entries[0].groupKey = entries[1].groupKey = u"g1"_s;
    entries[0].band = u"ft"_s;
    entries[1].band = u"70"_s;
    CatalogueTableModel model;
    model.setEntries(&entries);
    QCOMPARE(model.withChildren({ 0 }), QSet<int>({ 0, 1 }));
    QCOMPARE(model.withChildren({ 2 }), QSet<int>({ 2 }));
}

void TestCatalogueColumns::twinsAreCarriedOneForOne()
{
    // Two sources with the same name and place, one of them hidden.
    const std::vector<CatalogueOverlayEntry> before{ marker(u"T"_s, 1, 2), marker(u"T"_s, 1, 2),
                                                     marker(u"U"_s, 5, 6) };
    // Unchanged: the one that was hidden is the one that stays hidden.
    QCOMPARE(vo::carryHiddenEntries(before, { 1 }, before), QSet<int>({ 1 }));
    // Reordered: still one of the two, not both.
    const std::vector<CatalogueOverlayEntry> after{ marker(u"U"_s, 5, 6), marker(u"T"_s, 1, 2),
                                                    marker(u"T"_s, 1, 2) };
    QCOMPARE(vo::carryHiddenEntries(before, { 1 }, after).size(), 1);
    QCOMPARE(vo::carryHiddenEntries(before, { 0, 1 }, after), QSet<int>({ 1, 2 }));
}

void TestCatalogueColumns::bandsOfOneSourceCountAsOne()
{
    std::vector<CatalogueOverlayEntry> entries{ marker(u"S"_s, 1, 2), marker(u"S"_s, 1, 2),
                                                marker(u"S"_s, 1, 2), marker(u"T"_s, 3, 4) };
    entries[0].groupKey = entries[1].groupKey = entries[2].groupKey = u"g"_s;
    QCOMPARE(vo::distinctSources(entries), 2);
    QCOMPARE(vo::distinctSources(entries, { 0, 1, 2 }), 1);
    QCOMPARE(vo::distinctSources(entries, { 1, 3 }), 2);
}

void TestCatalogueColumns::theExportLeavesOutGeometryOfAPointCatalogue()
{
    std::vector<CatalogueOverlayEntry> points{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4) };
    QVERIFY(!vo::exportHasGeometry(points, {}));
    // A source with a size, or an outline, brings the columns back.
    auto sized = points;
    sized[1].radiusX = 2.0;
    QVERIFY(vo::exportHasGeometry(sized, {}));
    auto outlined = points;
    outlined[0].shape = CatalogueOverlayEntry::Shape::Polyline;
    QVERIFY(vo::exportHasGeometry(outlined, {}));
    // ...unless that source is not exported.
    QVERIFY(!vo::exportHasGeometry(sized, { 1 }));
}

void TestCatalogueColumns::aSourceIsHiddenWhenAllItsBandsAre()
{
    // Two VLKB sources of three bands each, and a source of one entry.
    std::vector<CatalogueOverlayEntry> entries;
    for (const QString &g : { u"A"_s, u"B"_s })
        for (int b = 0; b < 3; ++b) {
            auto e = marker(g, 1, 2);
            e.groupKey = g;
            entries.push_back(e);
        }
    entries.push_back(marker(u"C"_s, 3, 4));
    QCOMPARE(vo::distinctSources(entries), 3);   // what the tab and the row say with nothing hidden
    std::vector<char> hidden(entries.size(), 0);
    QCOMPARE(vo::hiddenSourceCount(entries, hidden), 0);
    hidden[1] = 1;   // one band of A
    QCOMPARE(vo::hiddenSourceCount(entries, hidden), 0);
    hidden[0] = hidden[2] = 1;   // all of A (a band switched off counts the same as a hidden row)
    QCOMPARE(vo::hiddenSourceCount(entries, hidden), 1);
    hidden[6] = 1;   // C
    QCOMPARE(vo::hiddenSourceCount(entries, hidden), 2);
    // "1 of 3 shown" is then total - hidden.
    const auto row = vo::catalogueRow(1, u"VLKB"_s, vo::distinctSources(entries), true, u"#fff"_s,
                                      true, vo::hiddenSourceCount(entries, hidden));
    QCOMPARE(row.text, u"1 of 3 shown · VLKB"_s);
}

void TestCatalogueColumns::outlineAndLabelRulesSkipHiddenSourcesAsTheCubeUsesThem()
{
    // The policy helpers the cube window's geometry is built from: the outline mask it shares
    // with the image window, and the labels it places (#967). Four markers of two outlines each.
    const std::vector<int> first{ 0, 2, 4, 6 };
    const std::vector<int> count{ 2, 2, 2, 2 };
    const QSet<int> hidden{ 1, 2 };
    const auto shown = vo::shownPolylines(first, count, {}, {}, hidden, 8);
    QCOMPARE(std::count(shown.begin(), shown.end(), char(1)), 4);
    QVERIFY(shown[0] && shown[1] && shown[6] && shown[7]);
    QVERIFY(!shown[2] && !shown[3] && !shown[4] && !shown[5]);

    const QStringList labels{ u"A"_s, u"B"_s, u"  "_s, u"D"_s };
    // The unlabelled source and the hidden ones get none.
    QCOMPARE(vo::labelledSources(labels, hidden, 4, 200), std::vector<int>({ 0, 3 }));
    // The cap counts the labels given, not the sources passed over.
    QCOMPARE(vo::labelledSources(labels, { 0 }, 4, 1), std::vector<int>({ 1 }));
    QCOMPARE(vo::labelledSources(labels, {}, 4, 200), std::vector<int>({ 0, 1, 3 }));
}

void TestCatalogueColumns::showOnlyHidesEverySourceButTheChosenOnes()
{
    QCOMPARE(vo::hiddenExcept(5, { 1, 3 }), QSet<int>({ 0, 2, 4 }));
    QVERIFY(vo::hiddenExcept(3, { 0, 1, 2 }).isEmpty());
    // A chosen index outside the catalogue keeps nothing: every source is hidden.
    QCOMPARE(vo::hiddenExcept(2, { 9 }), QSet<int>({ 0, 1 }));

    // Counted in sources: the two bands of one VLKB source are one.
    std::vector<CatalogueOverlayEntry> entries{ marker(u"S"_s, 1, 2), marker(u"S"_s, 1, 2),
                                                marker(u"T"_s, 3, 4) };
    entries[0].groupKey = entries[1].groupKey = u"g1"_s;
    QCOMPARE(vo::hiddenSourceCount(entries, QSet<int>{ 0 }), 0);   // one band is not the source
    QCOMPARE(vo::hiddenSourceCount(entries, QSet<int>{ 0, 1 }), 1);
    QCOMPARE(vo::hiddenSourceCount(entries, QSet<int>{ 0, 1, 2, 7 }), 2);
}

void TestCatalogueColumns::carryRulesKeepWhatWasHiddenWhenTheSameFileIsReadAgain()
{
    // The rule behind the cube window's round trip (the window itself is not under test):
    // show only B and D, read the file again, and the
    // same two are the ones shown, whatever order the file comes back in.
    const std::vector<CatalogueOverlayEntry> first{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4),
                                                    marker(u"C"_s, 5, 6), marker(u"D"_s, 7, 8) };
    const QSet<int> hidden = vo::hiddenExcept(4, { 1, 3 });
    const std::vector<CatalogueOverlayEntry> again{ marker(u"D"_s, 7, 8), marker(u"C"_s, 5, 6),
                                                    marker(u"B"_s, 3, 4), marker(u"A"_s, 1, 2) };
    const QSet<int> carried = vo::carryHiddenEntries(first, hidden, again);
    QCOMPARE(carried, QSet<int>({ 1, 3 }));   // C and A
    QCOMPARE(vo::hiddenSourceCount(again, carried), 2);
    // Show all brings every source back.
    QVERIFY(vo::hiddenExcept(4, { 0, 1, 2, 3 }).isEmpty());
}

void TestCatalogueColumns::layersRowSaysHowManySourcesAreShown()
{
    QCOMPARE(vo::catalogueCountText(788, 0), u"788 sources"_s);
    QCOMPARE(vo::catalogueCountText(1, 0), u"1 source"_s);
    QCOMPARE(vo::catalogueCountText(788, 776), u"12 of 788 shown"_s);
}

void TestCatalogueColumns::aHiddenSourceHasNoRing()
{
    const QSet<int> hidden{ 2 };
    QVERIFY(vo::canHighlight(0, 4, hidden));
    QVERIFY(!vo::canHighlight(2, 4, hidden));   // a hidden row selected in the table
    QVERIFY(!vo::canHighlight(-1, 4, hidden));  // nothing selected
    QVERIFY(!vo::canHighlight(4, 4, hidden));   // past the end
    QVERIFY(vo::canHighlight(2, 4, {}));        // shown again
}

void TestCatalogueColumns::cmdClickPicksSeveralOnlyWithoutAToolArmed()
{
    QVERIFY(vo::picksSeveralSources(true, false));    // Cmd-click, no tool: adds to the picked set
    QVERIFY(!vo::picksSeveralSources(false, false));  // a plain click selects one source
    QVERIFY(!vo::picksSeveralSources(true, true));    // a tool is armed: the click is the tool's
    QVERIFY(!vo::picksSeveralSources(false, true));
}

void TestCatalogueColumns::tableFollowsShowOnlyAndShowAll()
{
    // The table fed the way the cube window feeds it: its own hidden set, changed by Show only
    // and Show all, then hiddenEntriesChanged().
    const std::vector<CatalogueOverlayEntry> entries{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4),
                                                      marker(u"C"_s, 5, 6) };
    QSet<int> hidden;
    CatalogueTableModel model;
    model.setEntries(&entries);
    model.setHiddenEntries(&hidden);
    hidden = vo::hiddenExcept(3, { 1 });
    model.hiddenEntriesChanged();
    QCOMPARE(model.data(model.index(0, 0)).toString(), u"A  (hidden)"_s);
    QCOMPARE(model.data(model.index(1, 0)).toString(), u"B"_s);
    QCOMPARE(model.data(model.index(2, 0)).toString(), u"C  (hidden)"_s);
    QVERIFY(model.data(model.index(0, 0), Qt::ForegroundRole).isValid());
    QVERIFY(!model.data(model.index(1, 0), Qt::ForegroundRole).isValid());
    hidden.clear();
    model.hiddenEntriesChanged();
    QCOMPARE(model.data(model.index(0, 0)).toString(), u"A"_s);
    QVERIFY(!model.data(model.index(2, 0), Qt::ForegroundRole).isValid());
}

void TestCatalogueColumns::tableTintsTheChosenSourcesRow()
{
    const std::vector<CatalogueOverlayEntry> entries{ marker(u"A"_s, 1, 2), marker(u"B"_s, 3, 4),
                                                      marker(u"C"_s, 5, 6) };
    CatalogueTableModel model;
    model.setEntries(&entries);
    QVERIFY(!model.data(model.index(1, 0), Qt::BackgroundRole).isValid());
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    model.setChosenEntries({ 1 });
    QCOMPARE(changed.count(), 1);
    QVERIFY(model.data(model.index(1, 0), Qt::BackgroundRole).isValid());
    QVERIFY(model.data(model.index(1, 3), Qt::BackgroundRole).isValid());   // the whole row
    QVERIFY(model.data(model.index(1, 0), Qt::FontRole).value<QFont>().bold());
    QVERIFY(!model.data(model.index(0, 0), Qt::BackgroundRole).isValid());
    // Several together, then another one alone: the others are let go.
    model.setChosenEntries({ 0, 1 });
    QVERIFY(model.data(model.index(0, 0), Qt::BackgroundRole).isValid());
    model.setChosenEntries({ 2 });
    QVERIFY(!model.data(model.index(0, 0), Qt::BackgroundRole).isValid());
    QVERIFY(!model.data(model.index(1, 0), Qt::BackgroundRole).isValid());
    QVERIFY(model.data(model.index(2, 0), Qt::BackgroundRole).isValid());
    model.setChosenEntries({});
    QVERIFY(!model.data(model.index(2, 0), Qt::BackgroundRole).isValid());
    QVERIFY(!model.data(model.index(2, 0), Qt::FontRole).isValid());
}

void TestCatalogueColumns::clickRuleChoosesReplacesAddsAndClears()
{
    using visivo::overlays::sourcesAfterClick;
    using visivo::overlays::tintedSources;
    using Set = QSet<int>;
    // A plain click chooses that one source and drops the ones picked before.
    QCOMPARE(sourcesAfterClick({ 2, 5 }, 5, 3, false), Set({ 3 }));
    QCOMPARE(sourcesAfterClick({}, -1, 3, false), Set({ 3 }));
    // A plain click on empty sky clears.
    QCOMPARE(sourcesAfterClick({ 2, 5 }, 5, -1, false), Set());
    // Cmd-click: the source chosen before is the first of the set, then adds and removes.
    QCOMPARE(sourcesAfterClick({}, 2, 5, true), Set({ 2, 5 }));
    QCOMPARE(sourcesAfterClick({ 2, 5 }, 5, 5, true), Set({ 2 }));
    QCOMPARE(sourcesAfterClick({ 2 }, 2, 2, true), Set());
    QCOMPARE(sourcesAfterClick({}, -1, 4, true), Set({ 4 }));
    // Cmd-click on empty sky leaves the set as it is.
    QCOMPARE(sourcesAfterClick({ 2, 5 }, 5, -1, true), Set({ 2, 5 }));
    QCOMPARE(sourcesAfterClick({}, 2, -1, true), Set({ 2 }));
    // The table tints the chosen source and the ones picked together.
    QCOMPARE(tintedSources({ 2, 5 }, 5), Set({ 2, 5 }));
    QCOMPARE(tintedSources({}, 3), Set({ 3 }));
    QCOMPARE(tintedSources({}, -1), Set());
}
