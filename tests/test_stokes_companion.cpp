// test_stokes_companion.cpp
// The companion search runs against a directory listing that may come from the
// backend rather than the local disk, so the patterns and their preference
// order are pinned here instead of being tangled with file-system access.

#include "TestStokesCompanion.h"

#include "StokesCompanion.h"
#include "StokesUnits.h"

#include <QTest>

#include <cmath>

void TestStokesCompanion::stokesInName_isReplacedInEachCasing()
{
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("g123_StokesI_mos.fits"),
                                              QStringLiteral("Q"))
                    .contains(QStringLiteral("g123_StokesQ_mos.fits")));
    // Lower case keeps the role lower case too, so the name stays consistent.
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("g123_stokesI_mos.fits"),
                                              QStringLiteral("U"))
                    .contains(QStringLiteral("g123_stokesu_mos.fits")));
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("G123_STOKESI.fits"),
                                              QStringLiteral("V"))
                    .contains(QStringLiteral("G123_STOKESV.fits")));
    // The lower-case rule is deliberately asymmetric: it matches "stokesI"
    // (capital I, as the Stokes parameter is always written) and produces a
    // lower-case role letter to match the rest of the name. An all-lower
    // "stokesi" is not a pattern we claim to handle.
    QVERIFY(!visivo::stokesCompanionCandidates(QStringLiteral("g123_stokesI_mos.fits"),
                                               QStringLiteral("U"))
                     .contains(QStringLiteral("g123_stokesU_mos.fits")));
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("g123_stokesi_mos.fits"),
                                              QStringLiteral("U"))
                    .isEmpty());
}

void TestStokesCompanion::askapSuffix_isReplacedIncludingTheGzipVariant()
{
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("image.restored_I.fits"),
                                              QStringLiteral("Q"))
                    .contains(QStringLiteral("image.restored_Q.fits")));
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("image.restored_I_PB.fits"),
                                              QStringLiteral("U"))
                    .contains(QStringLiteral("image.restored_U_PB.fits")));
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("image.restored_I.fits.gz"),
                                              QStringLiteral("V"))
                    .contains(QStringLiteral("image.restored_V.fits.gz")));
}

// MGCLS publishes 32 of its 52 fields as FIELD_I_PB.fits.gz with Q, U and V
// carrying no _PB at all, so a rule that only ever looks for _Q_PB finds
// nothing for those fields.
void TestStokesCompanion::pbCorrectedIntensity_alsoOffersUncorrectedCompanions()
{
    const QStringList gz = visivo::stokesCompanionCandidates(
            QStringLiteral("G000.0+2.5_I_PB.fits.gz"), QStringLiteral("Q"));
    QVERIFY(gz.contains(QStringLiteral("G000.0+2.5_Q.fits.gz")));
    // The more specific _PB → _PB candidate is still offered, and offered first.
    QVERIFY(gz.contains(QStringLiteral("G000.0+2.5_Q_PB.fits.gz")));
    QVERIFY(gz.indexOf(QStringLiteral("G000.0+2.5_Q_PB.fits.gz"))
            < gz.indexOf(QStringLiteral("G000.0+2.5_Q.fits.gz")));

    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("field_I_PB.fits"),
                                              QStringLiteral("U"))
                    .contains(QStringLiteral("field_U.fits")));
}

// Order matters only when both spellings are on disk: the primary-beam
// corrected companion belongs with a primary-beam corrected intensity.
void TestStokesCompanion::pick_prefersThePbCompanionWhenBothExist()
{
    const QSet<QString> listing{ QStringLiteral("f_I_PB.fits.gz"),
                                 QStringLiteral("f_Q_PB.fits.gz"),
                                 QStringLiteral("f_Q.fits.gz") };
    QCOMPARE(visivo::pickStokesCompanion(QStringLiteral("f_I_PB.fits.gz"),
                                         QStringLiteral("Q"), listing),
             QStringLiteral("f_Q_PB.fits.gz"));

    const QSet<QString> mgcls{ QStringLiteral("f_I_PB.fits.gz"),
                               QStringLiteral("f_Q.fits.gz") };
    QCOMPARE(visivo::pickStokesCompanion(QStringLiteral("f_I_PB.fits.gz"),
                                         QStringLiteral("Q"), mgcls),
             QStringLiteral("f_Q.fits.gz"));
}

void TestStokesCompanion::theStokesIFileItself_isNeverACandidate()
{
    // Several patterns miss, and a miss leaves the name unchanged; loading the
    // I file again as its own Q would be silently wrong.
    const QStringList candidates = visivo::stokesCompanionCandidates(
            QStringLiteral("g123_StokesI_mos.fits"), QStringLiteral("Q"));
    QVERIFY(!candidates.contains(QStringLiteral("g123_StokesI_mos.fits")));
    QVERIFY(!candidates.isEmpty());
}

void TestStokesCompanion::pick_prefersTheStokesNamePatternOverTheBareSuffix()
{
    // A name can match two patterns at once: "StokesI" -> "StokesQ" and the
    // ASKAP "_I.fits" -> "_Q.fits" rule. Both companions exist here, so the
    // order the candidates are generated in is what decides, and it has to be
    // the explicit Stokes name - the bare suffix is the looser guess.
    const QString iName = QStringLiteral("mosaic_StokesI.fits");
    const QStringList candidates =
            visivo::stokesCompanionCandidates(iName, QStringLiteral("Q"));
    QVERIFY(candidates.contains(QStringLiteral("mosaic_StokesQ.fits")));
    QCOMPARE(candidates.first(), QStringLiteral("mosaic_StokesQ.fits"));
    const QSet<QString> listing = { iName, QStringLiteral("mosaic_StokesQ.fits"),
                                    QStringLiteral("mosaic_StokesI_Q.fits") };
    QCOMPARE(visivo::pickStokesCompanion(iName, QStringLiteral("Q"), listing),
             QStringLiteral("mosaic_StokesQ.fits"));
}

void TestStokesCompanion::pick_takesTheFirstCandidateThatExists()
{
    const QSet<QString> listing = { QStringLiteral("survey_StokesI.fits"),
                                    QStringLiteral("survey_StokesQ.fits"),
                                    QStringLiteral("unrelated.fits") };
    QCOMPARE(visivo::pickStokesCompanion(QStringLiteral("survey_StokesI.fits"),
                                         QStringLiteral("Q"), listing),
             QStringLiteral("survey_StokesQ.fits"));
}

void TestStokesCompanion::pick_returnsNothingWhenTheCompanionIsAbsent()
{
    const QSet<QString> listing = { QStringLiteral("survey_StokesI.fits") };
    QVERIFY(visivo::pickStokesCompanion(QStringLiteral("survey_StokesI.fits"),
                                        QStringLiteral("V"), listing)
                    .isEmpty());
}

void TestStokesCompanion::aNameThatMatchesNoPattern_yieldsNoCandidates()
{
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("cube.fits"), QStringLiteral("Q"))
                    .isEmpty());
    QVERIFY(visivo::stokesCompanionCandidates(QString(), QStringLiteral("Q")).isEmpty());
}

void TestStokesCompanion::aNameWithoutExtension_takesTheBareRoleSuffix()
{
    // ATCA delivers FITS images with no extension (issue #501).
    const QSet<QString> names = { QStringLiteral("AGN_SHORES_I"), QStringLiteral("AGN_SHORES_Q"),
                                  QStringLiteral("AGN_SHORES_U"), QStringLiteral("AGN_SHORES_P") };
    QCOMPARE(visivo::pickStokesCompanion(QStringLiteral("AGN_SHORES_I"), QStringLiteral("Q"), names),
             QStringLiteral("AGN_SHORES_Q"));
    QCOMPARE(visivo::pickStokesCompanion(QStringLiteral("AGN_SHORES_I"), QStringLiteral("U"), names),
             QStringLiteral("AGN_SHORES_U"));
    // No V image there: nothing is invented.
    QVERIFY(visivo::pickStokesCompanion(QStringLiteral("AGN_SHORES_I"), QStringLiteral("V"), names)
                    .isEmpty());
    const QSet<QString> pb = { QStringLiteral("F_I_PB"), QStringLiteral("F_Q") };
    QCOMPARE(visivo::pickStokesCompanion(QStringLiteral("F_I_PB"), QStringLiteral("Q"), pb),
             QStringLiteral("F_Q"));
    // A name that only contains "_I" in the middle is not rewritten.
    QVERIFY(visivo::stokesCompanionCandidates(QStringLiteral("A_Image"), QStringLiteral("Q"))
                    .isEmpty());
}

void TestStokesCompanion::aRatioOfLayersInDifferentUnits_isTakenInOne()
{
    namespace st = visivo::stokes;
    // Stokes I is the base, shown in mJy/beam (display scale 1000); Q and U are
    // companions still read in Jy/beam. I = 1 Jy, Q = 0.03 Jy, U = 0.04 Jy: P/I = 0.05.
    const double scale = 1000.0;
    const double fI = st::toBaseUnit(true, scale), fQ = st::toBaseUnit(false, scale),
                 fU = st::toBaseUnit(false, scale);
    QCOMPARE(fI, 1.0);
    QCOMPARE(fQ, 1000.0);
    // The values the layers hold: I in mJy, Q and U in Jy.
    QCOMPARE(st::fractionalPolarisation(1000.0, 0.03, 0.04, fI, fQ, fU), 0.05);
    // Mixing them as they are (the unit switch scaled only the base) is 1000x off.
    QVERIFY(std::abs(st::fractionalPolarisation(1000.0, 0.03, 0.04, 1.0, 1.0, 1.0) - 0.05) > 0.04);
    // With the base in its own unit nothing changes; a bad scale is ignored.
    QCOMPARE(st::toBaseUnit(false, 1.0), 1.0);
    QCOMPARE(st::toBaseUnit(false, 0.0), 1.0);
    QCOMPARE(st::toBaseUnit(false, std::nan("")), 1.0);
    QVERIFY(std::isnan(st::fractionalPolarisation(0.0, 1.0, 1.0, 1.0, 1.0, 1.0)));
}

void TestStokesCompanion::aLayerShownInItsOwnUnit_isBroughtToTheBases()
{
    namespace st = visivo::stokes;
    // Each layer has its own unit (#882). Base I in mJy/beam (display scale 1000), Q shown in
    // uJy/beam (its own scale 1e6), U as read (1): the factor to the base's unit is the base's
    // scale over the layer's.
    const double base = 1000.0;
    QCOMPARE(st::toBaseUnit(false, base, 1e6), 1e-3);
    QCOMPARE(st::toBaseUnit(false, base, 1000.0), 1.0);   // already in the base's unit
    QCOMPARE(st::toBaseUnit(false, base, 1.0), 1000.0);
    // I = 1 Jy, Q = 0.03 Jy, U = 0.04 Jy again, each in the unit its layer holds.
    const double fI = st::toBaseUnit(true, base), fQ = st::toBaseUnit(false, base, 1e6),
                 fU = st::toBaseUnit(false, base, 1.0);
    QCOMPARE(st::fractionalPolarisation(1000.0, 0.03 * 1e6, 0.04, fI, fQ, fU), 0.05);
    // The base ignores a layer scale; a bad layer scale is as read.
    QCOMPARE(st::toBaseUnit(true, base, 1e6), 1.0);
    QCOMPARE(st::toBaseUnit(false, base, 0.0), 1.0);
    QCOMPARE(st::toBaseUnit(false, base, std::nan("")), 1.0);
}

void TestStokesCompanion::colourBarTitle_followsWhatTheLayerMeasures()
{
    namespace st = visivo::stokes;
    const QString jy = QStringLiteral("Jy/beam");
    // An intensity map carries the unit the base is shown in, whatever it is.
    QCOMPARE(st::valueTitle(st::ValueKind::Brightness, jy), jy);
    QCOMPARE(st::valueTitle(st::ValueKind::Brightness, QStringLiteral("mJy/beam")),
             QStringLiteral("mJy/beam"));
    // A derived map that is not a brightness never inherits it.
    QCOMPARE(st::valueTitle(st::ValueKind::AngleDegrees, jy), QStringLiteral("deg"));
    QCOMPARE(st::valueTitle(st::ValueKind::RotationMeasure, jy), QStringLiteral("rad/m^2"));
    QVERIFY(st::valueTitle(st::ValueKind::Dimensionless, jy).isEmpty());
}

void TestStokesCompanion::eachDerivedMapHasItsOwnUnitOnItsColourBar()
{
    namespace st = visivo::stokes;
    using st::Role;
    const QString jy = QStringLiteral("Jy/beam");
    // Fractional polarisation is P/I: no unit, not the base's (#775).
    QVERIFY(st::roleValueTitle(Role::DerivedFrac, jy).isEmpty());
    QVERIFY(st::roleValueTitle(Role::DerivedAlpha, jy).isEmpty());
    QCOMPARE(st::roleValueTitle(Role::DerivedPA, jy), QStringLiteral("deg"));
    QCOMPARE(st::roleValueTitle(Role::DerivedRM, jy), QStringLiteral("rad/m^2"));
    // The base, its companions and the two intensities are brightnesses in the shown unit.
    for (Role role : { Role::None, Role::I, Role::Q, Role::U, Role::V, Role::DerivedP,
                       Role::DerivedPdb })
        QCOMPARE(st::roleValueTitle(role, QStringLiteral("mJy/beam")), QStringLiteral("mJy/beam"));
}
