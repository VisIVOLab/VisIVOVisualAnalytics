#include "TestImageLayerContext.h"

#include "ImageLayerContext.h"

#include <QtTest>

using namespace Qt::Literals::StringLiterals;
using namespace visivo::layerctx;

void TestImageLayerContext::theSelectedRowGivesItsOwnFile()
{
    const QStringList paths{ u"/data/base.fits"_s, u"/data/model.fits"_s, u"/data/mask.fits"_s };
    QCOMPARE(pathOfLayer(paths, 1, paths.first()), u"/data/model.fits"_s);
    QCOMPARE(pathOfLayer(paths, 2, paths.first()), u"/data/mask.fits"_s);
    QCOMPARE(pathOfLayer(paths, 0, paths.first()), u"/data/base.fits"_s);
}

void TestImageLayerContext::noSelectionFallsBackToTheBaseFile()
{
    const QStringList paths{ u"/data/base.fits"_s, u"/data/model.fits"_s };
    QCOMPARE(pathOfLayer(paths, -1, u"/data/base.fits"_s), u"/data/base.fits"_s);
    QCOMPARE(pathOfLayer(paths, 5, u"/data/base.fits"_s), u"/data/base.fits"_s);
    // A layer that carries no path (a product) names the base rather than nothing.
    QCOMPARE(pathOfLayer({ u"/data/base.fits"_s, QString() }, 1, u"/data/base.fits"_s),
             u"/data/base.fits"_s);
}

void TestImageLayerContext::bunitIsReadFromTheCardsOfThatLayer()
{
    const QStringList model{ u"SIMPLE  =                    T"_s,
                             u"BUNIT   = 'Jy/pixel '           / brightness unit"_s,
                             u"END"_s };
    const QStringList map{ u"SIMPLE  =                    T"_s,
                           u"BUNIT   = 'Jy/beam '"_s };
    QCOMPARE(headerKeyword(model, u"BUNIT"_s), u"Jy/pixel"_s);
    QCOMPARE(headerKeyword(map, u"bunit"_s), u"Jy/beam"_s);
    QCOMPARE(headerKeyword(map, u"BTYPE"_s), QString());
}

void TestImageLayerContext::aSlashInTheUnitIsKept()
{
    QCOMPARE(headerKeyword({ u"BUNIT   = 'Jy/beam km/s'          / moment 0"_s }, u"BUNIT"_s),
             u"Jy/beam km/s"_s);
}

void TestImageLayerContext::commentaryCardsHaveNoValue()
{
    // A HISTORY line that mentions BUNIT is not the keyword.
    QCOMPARE(headerKeyword({ u"HISTORY BUNIT = 'K'"_s }, u"BUNIT"_s), QString());
}

void TestImageLayerContext::aCollapsedAxisIsNamedAsAnAxis()
{
    QCOMPARE(axisTypeLabel(u"VRAD"_s, u"m s-1"_s, true), u"VRAD (m s-1, collapsed)"_s);
    QCOMPARE(axisTypeLabel(u"STOKES"_s, QString(), true), u"STOKES (collapsed)"_s);
    QCOMPARE(axisRowText(3, u"VRAD"_s, u"m s-1"_s, true), u"Axis 3: VRAD (m s-1, collapsed)"_s);
}

void TestImageLayerContext::aSkyAxisKeepsItsUnitOnly()
{
    QCOMPARE(axisTypeLabel(u"RA---SIN"_s, u"deg"_s, false), u"RA---SIN (deg)"_s);
    QCOMPARE(axisTypeLabel(u"GLON-CAR"_s, QString(), false), u"GLON-CAR"_s);
}

void TestImageLayerContext::aWavelengthIsInMetresWhateverTheHeaderUnit()
{
    const double c = 299792458.0;
    const auto hdr = [](const QString &card) { return QStringList{ u"SIMPLE  =                    T"_s, card }; };
    // Hi-GAL: WAVELEN in micrometres, no unit card. The Spectral Index prefill read 70 as metres
    // and offered 0.004 GHz for 4283 GHz (#920).
    QCOMPARE(wavelengthMetres(hdr(u"WAVELEN =                   70 / [um]"_s)), 70e-6);
    QCOMPARE(c / wavelengthMetres(hdr(u"WAVELEN =                  160"_s)) / 1e9, c / 160e-6 / 1e9);
    QVERIFY(std::abs(c / wavelengthMetres(hdr(u"WAVELEN =                  160"_s)) / 1e9 - 1873.7) < 0.1);
    // A radio WAVELENG below 1 is metres; a unit card decides when there is one.
    QCOMPARE(wavelengthMetres(hdr(u"WAVELENG=                 0.21"_s)), 0.21);
    QCOMPARE(wavelengthMetres({ u"WAVELEN =                  850"_s, u"WAVEUNIT= 'nm      '"_s }), 850e-9);
    // A spectral axis: Hz and metres by default, the CUNIT when given.
    QCOMPARE(wavelengthMetres({ u"CTYPE3  = 'FREQ    '"_s, u"CRVAL3  =           1.4204e9"_s }),
             c / 1.4204e9);
    QCOMPARE(wavelengthMetres({ u"CTYPE3  = 'FREQ    '"_s, u"CRVAL3  =               1.4"_s,
                                u"CUNIT3  = 'GHz     '"_s }),
             c / 1.4e9);
    QCOMPARE(wavelengthMetres({ u"CTYPE3  = 'WAVE    '"_s, u"CRVAL3  =               500"_s,
                                u"CUNIT3  = 'um      '"_s }),
             500e-6);
    QVERIFY(std::isnan(wavelengthMetres(hdr(u"BUNIT   = 'Jy/beam '"_s))));
}
