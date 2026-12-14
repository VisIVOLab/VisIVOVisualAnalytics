// test_save_fits_as.cpp
// See TestSaveFitsAs.h.

#include "TestSaveFitsAs.h"

#include "SaveFitsAs.h"

#include <QTest>

using namespace visivo::savefits;

void TestSaveFitsAs::aBaseImageInAnotherUnitIsAnnounced()
{
    const QString note = unitNote(QStringLiteral("Jy/beam"), QStringLiteral("mJy/beam"));
    QVERIFY(note.contains(QStringLiteral("mJy/beam")));
    QVERIFY(note.contains(QStringLiteral("Jy/beam")));
    QVERIFY(note.contains(QStringLiteral("converted")));
    // The file states no unit: the note says so rather than printing an empty one.
    QVERIFY(unitNote(QString(), QStringLiteral("K")).contains(QStringLiteral("does not state")));
}

void TestSaveFitsAs::aFileWrittenAsItIsNeedsNoNote()
{
    QVERIFY(unitNote(QStringLiteral("Jy/beam"), QString()).isEmpty());
    QVERIFY(unitNote(QStringLiteral("Jy/beam"), QStringLiteral("Jy/beam")).isEmpty());
    QVERIFY(unitNote(QStringLiteral("K"), QString()).isEmpty());
}

void TestSaveFitsAs::aLayerIsAnnouncedInTheUnitItIsShownIn()
{
    // A layer has its own unit (#882): the note names the unit of ITS file and the unit
    // shown for it, whatever the base image is shown in.
    const QString note = unitNote(QStringLiteral("K"), QStringLiteral("mK"));
    QVERIFY(note.contains(QStringLiteral("mK")));
    QVERIFY(note.contains(QStringLiteral("converted")));
    QVERIFY(note.contains(QStringLiteral("original is in K")));
}

void TestSaveFitsAs::theSuggestedNameEndsInFits()
{
    QCOMPARE(suggestedFileName(QStringLiteral("m51.fits")), QStringLiteral("m51.fits"));
    QCOMPARE(suggestedFileName(QStringLiteral("M51.FIT")), QStringLiteral("M51.FIT"));
    QCOMPARE(suggestedFileName(QStringLiteral("Stokes Q")), QStringLiteral("Stokes Q.fits"));
    QCOMPARE(suggestedFileName(QStringLiteral("a:b*c")), QStringLiteral("a_b_c.fits"));
    QCOMPARE(suggestedFileName(QString()), QStringLiteral("image.fits"));
}

void TestSaveFitsAs::theChosenPathGetsTheSuffix()
{
    QCOMPARE(withFitsSuffix(QStringLiteral("/tmp/out")), QStringLiteral("/tmp/out.fits"));
    QCOMPARE(withFitsSuffix(QStringLiteral("/tmp/out.fts")), QStringLiteral("/tmp/out.fts"));
    QCOMPARE(withFitsSuffix(QStringLiteral("/tmp/OUT.FITS")), QStringLiteral("/tmp/OUT.FITS"));
}
