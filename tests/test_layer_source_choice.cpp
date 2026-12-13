// test_layer_source_choice.cpp
// See TestLayerSourceChoice.h.

#include "TestLayerSourceChoice.h"

#include "LayerSourceChoice.h"

#include <QTest>

using namespace visivo::layersource;

namespace {
QString card(const QString &key, const QString &value)
{
    return QStringLiteral("%1= %2").arg(key, -8).arg(value, 20).leftJustified(80);
}
}   // namespace

void TestLayerSourceChoice::theResultIsNamedAfterWhatWasDone()
{
    QCOMPARE(filterDescription(QStringLiteral("36″"), 1), QStringLiteral("smoothed 36″"));
    QCOMPARE(filterDescription({}, 2), QStringLiteral("regrid ÷2"));
    QCOMPARE(filterDescription(QStringLiteral("3.00 px"), 4),
             QStringLiteral("smoothed 3.00 px · regrid ÷4"));
    QCOMPARE(derivedLayerName(QStringLiteral("Hi-GAL 500 µm"), QStringLiteral("smoothed 36″")),
             QStringLiteral("Hi-GAL 500 µm · smoothed 36″"));
}

void TestLayerSourceChoice::anExtensionIsNotPartOfTheName()
{
    QCOMPARE(derivedLayerName(QStringLiteral("map.FITS"), QStringLiteral("regrid ÷2")),
             QStringLiteral("map · regrid ÷2"));
    QCOMPARE(derivedLayerName(QStringLiteral("map.fits.gz"), QStringLiteral("regrid ÷2")),
             QStringLiteral("map.fits.gz · regrid ÷2"));
    QCOMPARE(derivedLayerName({}, QStringLiteral("regrid ÷2")), QStringLiteral("regrid ÷2"));
}

void TestLayerSourceChoice::geometryComesFromTheHeader()
{
    const QStringList cdelt{ card(QStringLiteral("NAXIS1"), QStringLiteral("400")),
                             card(QStringLiteral("NAXIS2"), QStringLiteral("300")),
                             card(QStringLiteral("CDELT1"), QStringLiteral("-0.001")),
                             card(QStringLiteral("CDELT2"), QStringLiteral("0.001")) };
    const FilterInput g = geometryFromCards(cdelt);
    QCOMPARE(g.width, 400);
    QCOMPARE(g.height, 300);
    QVERIFY(qAbs(g.pixelArcsec - 3.6) < 1e-9);

    const QStringList cd{ card(QStringLiteral("CD1_1"), QStringLiteral("-0.002")),
                          card(QStringLiteral("CD1_2"), QStringLiteral("0")),
                          card(QStringLiteral("CD2_1"), QStringLiteral("0")),
                          card(QStringLiteral("CD2_2"), QStringLiteral("0.002")) };
    QVERIFY(qAbs(geometryFromCards(cd).pixelArcsec - 7.2) < 1e-9);
    QCOMPARE(geometryFromCards({}).pixelArcsec, 0.0);
}

void TestLayerSourceChoice::theFigureOffersLayersWithAFileAndTheBlend()
{
    const QStringList names{ QStringLiteral("base"), QStringLiteral("derived"),
                             QStringLiteral("500 µm") };
    const QStringList ids{ QStringLiteral("/a.fits"), QString(), QStringLiteral("/c.fits") };
    const auto entries = figureSources(names, ids, { true, false, true }, 2);
    QCOMPARE(entries.size(), 3);
    QCOMPARE(entries.at(0).row, 0);
    QCOMPARE(entries.at(1).row, 2);
    QVERIFY(entries.at(2).blend());
    QCOMPARE(entries.at(2).label, QStringLiteral("Blend of 2 layers"));
    QCOMPARE(figureSources(names, ids, { true, true, true }, 0).size(), 3);
}

void TestLayerSourceChoice::theFigureStartsOnTheSelectedLayerOrTheBlend()
{
    const QStringList names{ QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") };
    const auto entries = figureSources(names, { QStringLiteral("/a"), QStringLiteral("/b"),
                                                 QStringLiteral("/c") },
                                       { true, true, true }, 2);
    QCOMPARE(defaultFigureSource(entries, 1, false), 1);
    QCOMPARE(defaultFigureSource(entries, 1, true), 3);   // the blend entry
    QCOMPARE(defaultFigureSource(entries, 7, false), 0);   // nothing selected
}

void TestLayerSourceChoice::aFigureRowFindsItsImageByFileNotByName()
{
    const QStringList names{ QStringLiteral("same"), QStringLiteral("same"), QStringLiteral("c") };
    const QStringList ids{ QStringLiteral("/a.fits"), QStringLiteral("/b.fits"),
                           QStringLiteral("/c.fits") };
    const auto entries = figureSources(names, ids, { true, true, true }, 2);
    QCOMPARE(findFigureSource(entries, QStringLiteral("/b.fits")), 1);   // not the first "same"
    QCOMPARE(findFigureSource(entries, blendFigureId()), 3);
    QCOMPARE(findFigureSource(entries, QStringLiteral("/gone.fits")), -1);
    QCOMPARE(findFigureSource(entries, QString()), -1);
    // The blend turned off: a row made of it has nothing to open on.
    QCOMPARE(findFigureSource(figureSources(names, ids, { true, true, true }, 0), blendFigureId()),
             -1);
}
