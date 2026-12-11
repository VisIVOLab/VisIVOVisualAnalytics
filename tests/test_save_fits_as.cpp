// test_save_fits_as.cpp
// See TestSaveFitsAs.h.

#include "TestSaveFitsAs.h"

#include "SaveFitsAs.h"

#include <QTest>

using namespace visivo::savefits;

void TestSaveFitsAs::aBaseImageInAnotherUnitIsAnnounced()
{
    const QString note = unitNote(true, QStringLiteral("Jy/beam"), QStringLiteral("mJy/beam"));
    QVERIFY(note.contains(QStringLiteral("mJy/beam")));
    QVERIFY(note.contains(QStringLiteral("Jy/beam")));
    QVERIFY(note.contains(QStringLiteral("converted")));
    // The file states no unit: the note says so rather than printing an empty one.
    QVERIFY(unitNote(true, QString(), QStringLiteral("K")).contains(QStringLiteral("does not state")));
}

void TestSaveFitsAs::aFileWrittenAsItIsNeedsNoNote()
{
    QVERIFY(unitNote(true, QStringLiteral("Jy/beam"), QString()).isEmpty());
    QVERIFY(unitNote(true, QStringLiteral("Jy/beam"), QStringLiteral("Jy/beam")).isEmpty());
    QVERIFY(unitNote(false, QStringLiteral("K"), QString()).isEmpty());
}

void TestSaveFitsAs::aLayerIsWrittenAsReadAndSaysSo()
{
    // The window's unit reaches the base image only: a layer saved while the window shows
    // another unit says that it is written as read.
    const QString note = unitNote(false, QStringLiteral("K"), QStringLiteral("mK"));
    QVERIFY(note.contains(QStringLiteral("as it was read")));
    QVERIFY(note.contains(QStringLiteral("(K)")));
    QVERIFY(note.contains(QStringLiteral("base image only")));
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
