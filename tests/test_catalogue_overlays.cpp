// test_catalogue_overlays.cpp
// See TestCatalogueOverlays.h.

#include "TestCatalogueOverlays.h"

#include "CatalogueOverlayPolicy.h"
#include "VlkbBandColours.h"
#include "OverlayFilePicker.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
namespace vo = visivo::overlays;
namespace vb = visivo::vlkb;

void TestCatalogueOverlays::eachNewOverlayTakesTheFirstFreeColour()
{
    const QStringList &palette = vo::cataloguePalette();
    QStringList used;
    QCOMPARE(vo::nextCatalogueColour(used), palette.at(0));   // the orange it always had
    used << palette.at(0);
    QCOMPARE(vo::nextCatalogueColour(used), palette.at(1));
    // A colour freed by removing an overlay is the next one given.
    used = { palette.at(1) };
    QCOMPARE(vo::nextCatalogueColour(used), palette.at(0));
    // Case does not matter: QColor::name() is lower case.
    used = { palette.at(0).toUpper() };
    QCOMPARE(vo::nextCatalogueColour(used), palette.at(1));
}

void TestCatalogueOverlays::theNthOverlayStillGetsAColourWhenThePaletteIsUsed()
{
    const QStringList palette = vo::cataloguePalette();
    const QString c = vo::nextCatalogueColour(palette);
    QVERIFY(palette.contains(c));
}

void TestCatalogueOverlays::aBandHasItsDefaultColourUntilChanged()
{
    const vb::BandColours colours;
    QCOMPARE(vb::toHex(colours.colour(u"ft"_s)), u"#ffffff"_s);
    QCOMPARE(vb::toHex(colours.colour(u"70"_s)), u"#ff4d4d"_s);
    QVERIFY(!colours.isCustom(u"70"_s));
    QVERIFY(!colours.hasCustom());
}

void TestCatalogueOverlays::aChosenBandColourSurvivesAnotherSession()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(u"s.ini"_s);
    {
        QSettings settings(path, QSettings::IniFormat);
        vb::BandColours colours = vb::BandColours::load(settings);
        colours.set(u"250"_s, { 0.0, 0.5, 1.0 });
        colours.save(settings);
    }
    QSettings again(path, QSettings::IniFormat);
    const vb::BandColours loaded = vb::BandColours::load(again);
    QVERIFY(loaded.isCustom(u"250"_s));
    QCOMPARE(vb::toHex(loaded.colour(u"250"_s)), u"#0080ff"_s);
    // The other bands are untouched.
    QCOMPARE(vb::toHex(loaded.colour(u"350"_s)), vb::toHex(vb::defaultBandColour(u"350"_s)));
}

void TestCatalogueOverlays::aColourEqualToTheDefaultLeavesNothingBehind()
{
    vb::BandColours colours;
    colours.set(u"500"_s, { 0.0, 0.0, 0.0 });
    QVERIFY(colours.isCustom(u"500"_s));
    colours.set(u"500"_s, vb::defaultBandColour(u"500"_s));
    QVERIFY(!colours.isCustom(u"500"_s));
}

void TestCatalogueOverlays::resetGivesBackTheDefaults()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(u"s.ini"_s);
    QSettings settings(path, QSettings::IniFormat);
    vb::BandColours colours;
    colours.set(u"21"_s, { 0, 0, 0 });
    colours.set(u"22"_s, { 1, 1, 1 });
    colours.save(settings);
    colours.reset(u"21"_s);   // one band
    QVERIFY(!colours.isCustom(u"21"_s));
    QVERIFY(colours.isCustom(u"22"_s));
    colours.reset();          // all of them
    colours.save(settings);
    QVERIFY(!vb::BandColours::load(settings).hasCustom());
}

void TestCatalogueOverlays::unreadableSavedColoursAreIgnored()
{
    QTemporaryDir dir;
    QSettings settings(dir.filePath(u"s.ini"_s), QSettings::IniFormat);
    settings.setValue(vb::BandColours::settingsGroup() + u"/70"_s, u"not a colour"_s);
    settings.setValue(vb::BandColours::settingsGroup() + u"/160"_s, u"#12"_s);
    const vb::BandColours loaded = vb::BandColours::load(settings);
    QVERIFY(!loaded.hasCustom());
    QCOMPARE(vb::toHex(loaded.colour(u"70"_s)), vb::toHex(vb::defaultBandColour(u"70"_s)));
}

void TestCatalogueOverlays::twoFilesOfTheSameNameAreToldApartByTheirFolder()
{
    // A new name keeps its name.
    QCOMPARE(vo::uniqueOverlayName({ u"a.csv"_s }, u"b.csv"_s, u"x"_s), u"b.csv"_s);
    // cat.csv from another folder does not take the place of the first.
    QStringList taken{ u"cat.csv"_s };
    const QString second = vo::uniqueOverlayName(taken, u"cat.csv"_s, u"survey2"_s);
    QCOMPARE(second, u"cat.csv (survey2)"_s);
    taken << second;
    // The same folder name again is numbered; no folder is numbered too.
    QCOMPARE(vo::uniqueOverlayName(taken, u"cat.csv"_s, u"survey2"_s), u"cat.csv (survey2) #2"_s);
    QCOMPARE(vo::uniqueOverlayName({ u"q"_s }, u"q"_s, QString()), u"q #2"_s);
}

void TestCatalogueOverlays::bandColoursAreRoundedTheSameWhereverTheyAreUsed()
{
    // 0.3 * 255 = 76.5: truncating gave 76 on the image and 77 in the swatch.
    const vb::Rgb c{ 1.0, 0.3, 0.0 };
    const auto bytes = vb::toBytes(c);
    QCOMPARE(int(bytes[0]), 255);
    QCOMPARE(int(bytes[1]), 77);
    QCOMPARE(int(bytes[2]), 0);
    QCOMPARE(vb::toHex(c), u"#ff4d00"_s);
    // Out-of-range values are clamped, not wrapped.
    QCOMPARE(int(vb::toBytes({ 2.0, -1.0, 0.5 })[0]), 255);
    QCOMPARE(int(vb::toBytes({ 2.0, -1.0, 0.5 })[1]), 0);
}

void TestCatalogueOverlays::aFileFromTheBackendKeepsItsIdentityAcrossLoads()
{
    // Each fetch of a backend file lands in a fresh temporary folder; the overlay is told apart
    // by the file's path on the backend, so a reload replaces it instead of adding a second.
    visivo::PickedTextFile first;
    first.path = u"/tmp/visivo-aaaa/cat.csv"_s;
    first.fromBackend = true;
    first.backendPath = u"/data/hi-gal/cat.csv"_s;
    visivo::PickedTextFile second = first;
    second.path = u"/tmp/visivo-bbbb/cat.csv"_s;
    QCOMPARE(first.identity(), second.identity());
    QCOMPARE(first.identity(), u"/data/hi-gal/cat.csv"_s);
    // A file of this computer is its own absolute path.
    visivo::PickedTextFile local;
    local.path = u"/tmp/visivo-aaaa/cat.csv"_s;
    QCOMPARE(local.identity(), u"/tmp/visivo-aaaa/cat.csv"_s);
    // Another file on the backend is another overlay.
    second.backendPath = u"/data/other/cat.csv"_s;
    QVERIFY(first.identity() != second.identity());
}

void TestCatalogueOverlays::theChosenSourceFollowsTheTableSelection()
{
    // A source that is still selected stays the chosen one.
    QCOMPARE(vo::sourceForTableSelection(4, 4, { 4 }), 4);
    QCOMPARE(vo::sourceForTableSelection(4, 7, { 4, 7 }), 4);
    // Cmd-click the current row off: nothing is chosen.
    QCOMPARE(vo::sourceForTableSelection(4, 4, {}), -1);
    // ... and on again: the current row did not change, so no currentRowChanged fired, but the
    // selection did and the current row is chosen back.
    QCOMPARE(vo::sourceForTableSelection(-1, 4, { 4 }), 4);
    // Other rows selected, the current one not: no source is chosen.
    QCOMPARE(vo::sourceForTableSelection(-1, 4, { 5, 6 }), -1);
    // No current row at all.
    QCOMPARE(vo::sourceForTableSelection(-1, -1, { 2 }), -1);
}
