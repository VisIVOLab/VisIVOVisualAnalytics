// test_catalogue_overlays.cpp
// See TestCatalogueOverlays.h.

#include "TestCatalogueOverlays.h"

#include "CatalogueOverlayPolicy.h"
#include "VlkbBandColours.h"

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
