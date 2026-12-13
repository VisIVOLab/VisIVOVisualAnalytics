// test_brightness_unit_prefs.cpp
// The brightness unit a file is shown in (issue #582), without a window: what is
// remembered for a file and when it is restored, and the scaling the image routes'
// pixels get in BackendClient.

#include "TestBrightnessUnitPrefs.h"

#include "app/BackendClient.h"
#include "app/BrightnessUnitPrefs.h"
#include "app/PhysicalUnits.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <cstring>
#include <limits>

using namespace Qt::StringLiterals;
namespace bp = visivo::units::brightnessPrefs;
using visivo::units::BrightnessOffers;
using visivo::units::BrightnessOption;

namespace {
BrightnessOffers jyOffers()
{
    BrightnessOffers offers;
    offers.fileUnit = u"Jy/beam"_s;
    offers.options = { { u"Jy/beam"_s, u"Jy/beam"_s, 1.0 },
                       { u"mJy/beam"_s, u"mJy/beam"_s, 1e3 },
                       { u"µJy/beam"_s, u"uJy/beam"_s, 1e6 } };
    return offers;
}

QByteArray pixels(const std::vector<float> &v)
{
    QByteArray out(static_cast<qsizetype>(v.size() * sizeof(float)), Qt::Uninitialized);
    std::memcpy(out.data(), v.data(), static_cast<std::size_t>(out.size()));
    return out;
}

std::vector<float> floats(const QByteArray &b)
{
    std::vector<float> v(static_cast<std::size_t>(b.size()) / sizeof(float));
    std::memcpy(v.data(), b.constData(), static_cast<std::size_t>(b.size()));
    return v;
}
}   // namespace

void TestBrightnessUnitPrefs::theKeyIsStableAndHoldsNoPath()
{
    const QString k = bp::key(u"/data/private/field/NGC1234.fits"_s);
    QCOMPARE(k, bp::key(u"/data/private/field/NGC1234.fits"_s));
    QVERIFY(k != bp::key(u"/data/private/field/NGC1235.fits"_s));
    QVERIFY(!k.contains(u"NGC"_s) && !k.contains(u"private"_s));
}

void TestBrightnessUnitPrefs::theSamePathOnAnotherBackendIsAnotherFile()
{
    const QString path = u"/data/maps/field.fits"_s;
    const QString local = bp::fileId(u"http://127.0.0.1:41233"_s, true, path);
    const QString localNextRun = bp::fileId(u"http://127.0.0.1:50871"_s, true, path);
    const QString siteA = bp::fileId(u"https://node-a.example.org:8443"_s, false, path);
    const QString siteB = bp::fileId(u"https://node-b.example.org:8443"_s, false, path);
    QCOMPARE(local, localNextRun);   // this machine's port changes with every run
    QVERIFY(local != siteA);
    QVERIFY(siteA != siteB);
    QVERIFY(bp::key(local) != bp::key(siteA));
    QVERIFY(bp::fileId(u"http://127.0.0.1:1"_s, true, QString()).isEmpty());

    QTemporaryDir dir;
    QSettings settings(dir.filePath(u"s.ini"_s), QSettings::IniFormat);
    bp::save(settings, siteA, u"Jy/beam"_s, u"mJy/beam"_s);
    QCOMPARE(bp::load(settings, siteA).unit, u"mJy/beam"_s);
    QVERIFY(bp::load(settings, siteB).unit.isEmpty());
    QVERIFY(bp::load(settings, local).unit.isEmpty());
}

void TestBrightnessUnitPrefs::aChoiceIsRememberedPerFile()
{
    QTemporaryDir dir;
    QSettings settings(dir.filePath(u"s.ini"_s), QSettings::IniFormat);
    bp::save(settings, u"/a/map.fits"_s, u"Jy/beam"_s, u"mJy/beam"_s);
    const auto here = bp::load(settings, u"/a/map.fits"_s);
    QCOMPARE(here.unit, u"mJy/beam"_s);
    QCOMPARE(here.fileUnit, u"Jy/beam"_s);
    // Another file is not affected: the choice is the file's, not everyone's.
    QVERIFY(bp::load(settings, u"/a/other.fits"_s).unit.isEmpty());
    // No path, nothing to key it by.
    bp::save(settings, QString(), u"Jy/beam"_s, u"mJy/beam"_s);
    QVERIFY(bp::load(settings, QString()).unit.isEmpty());
}

void TestBrightnessUnitPrefs::theFilesOwnUnitForgetsTheChoice()
{
    QTemporaryDir dir;
    QSettings settings(dir.filePath(u"s.ini"_s), QSettings::IniFormat);
    bp::save(settings, u"/a/map.fits"_s, u"Jy/beam"_s, u"mJy/beam"_s);
    bp::save(settings, u"/a/map.fits"_s, u"Jy/beam"_s, QString());   // back to the file's own
    QVERIFY(bp::load(settings, u"/a/map.fits"_s).unit.isEmpty());
    bp::save(settings, u"/a/map.fits"_s, u"Jy/beam"_s, u"mJy/beam"_s);
    bp::save(settings, u"/a/map.fits"_s, u"Jy/beam"_s, u"Jy/beam"_s);
    QVERIFY(bp::load(settings, u"/a/map.fits"_s).unit.isEmpty());
}

void TestBrightnessUnitPrefs::aChoiceIsRestoredOnlyForTheUnitItWasMadeFor()
{
    const BrightnessOffers offers = jyOffers();
    bp::Remembered r{ u"Jy/beam"_s, u"mJy/beam"_s };
    const BrightnessOption *option = bp::toRestore(r, offers);
    QVERIFY(option);
    QCOMPARE(option->scale, 1e3);
    // The file's unit was typed or corrected since: the factor would be wrong.
    r.fileUnit = u"Jy/pixel"_s;
    QVERIFY(!bp::toRestore(r, offers));
}

void TestBrightnessUnitPrefs::aChoiceIsRestoredOnlyWhenTheBackendStillOffersIt()
{
    const bp::Remembered r{ u"Jy/beam"_s, u"mJy/beam"_s };
    QVERIFY(!bp::toRestore(r, BrightnessOffers{}));                 // nothing offered
    BrightnessOffers kelvin;
    kelvin.fileUnit = u"Jy/beam"_s;
    kelvin.options = { { u"Jy/beam"_s, u"Jy/beam"_s, 1.0 }, { u"K"_s, u"K"_s, 2.0 } };
    QVERIFY(!bp::toRestore(r, kelvin));                             // not an option now
    QVERIFY(!bp::toRestore(bp::Remembered{}, jyOffers()));          // nothing remembered
    // The file's own unit is no choice to restore.
    QVERIFY(!bp::toRestore(bp::Remembered{ u"Jy/beam"_s, u"Jy/beam"_s }, jyOffers()));
}

void TestBrightnessUnitPrefs::pixelsFollowTheScaleAndBlanksStayBlank()
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    QByteArray data = pixels({ 0.5f, -2.0f, nan, 0.0f, 1.25f });
    visivo::units::scaleFloat32Pixels(data, 1000.0);
    const auto v = floats(data);
    QCOMPARE(v[0], 500.0f);
    QCOMPARE(v[1], -2000.0f);
    QVERIFY(std::isnan(v[2]));
    QCOMPARE(v[3], 0.0f);
    QCOMPARE(v[4], 1250.0f);
}

void TestBrightnessUnitPrefs::theFilesOwnScaleTouchesNothing()
{
    QByteArray data = pixels({ 1.0f, 2.0f });
    const QByteArray before = data;
    visivo::units::scaleFloat32Pixels(data, 1.0);
    QCOMPARE(data, before);
    // A scale that is no scale is refused rather than writing zeros or NaN.
    visivo::units::scaleFloat32Pixels(data, 0.0);
    visivo::units::scaleFloat32Pixels(data, -3.0);
    visivo::units::scaleFloat32Pixels(data, std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(data, before);
    // A payload that is not a whole number of floats keeps its tail.
    QByteArray odd = pixels({ 1.0f }) + QByteArray(2, '\x07');
    visivo::units::scaleFloat32Pixels(odd, 2.0);
    QCOMPARE(odd.size(), qsizetype(6));
    QCOMPARE(floats(odd.left(4))[0], 2.0f);
}

void TestBrightnessUnitPrefs::oneRoundingInDoubleForAnExtremeScale()
{
    // 1e-6 as a float, times a float 1e6, is not 1: the factor is applied in double.
    QByteArray data = pixels({ 1e-6f });
    visivo::units::scaleFloat32Pixels(data, 1e6);
    QCOMPARE(floats(data)[0], static_cast<float>(static_cast<double>(1e-6f) * 1e6));
}

void TestBrightnessUnitPrefs::theDisplayUnitLabelFollowsTheDataset()
{
    const QString id = u"ds-brightness-label"_s;
    QVERIFY(BackendClient::displayUnitLabel(id).isEmpty());
    BackendClient::setDisplayUnitLabel(id, u"mJy/beam"_s);
    QCOMPARE(BackendClient::displayUnitLabel(id), u"mJy/beam"_s);
    QVERIFY(BackendClient::displayUnitLabel(u"another"_s).isEmpty());
    BackendClient::setDisplayUnitLabel(id, QString());
    QVERIFY(BackendClient::displayUnitLabel(id).isEmpty());
}

void TestBrightnessUnitPrefs::imageQualityBrightnessesFollowTheScale()
{
    // Issue #856: Image Quality reports in the unit the window shows. The brightnesses
    // follow the display scale; fractions, the dynamic range and the striping do not.
    QVariantMap m{ { u"min"_s, -2.0 },        { u"max"_s, 8.0 },
                   { u"mean"_s, 1.0 },        { u"median"_s, 0.5 },
                   { u"robust_std"_s, 0.25 }, { u"dynamic_range"_s, 32.0 },
                   { u"negative_fraction"_s, 0.1 }, { u"striping_metric"_s, 1.5 },
                   { u"total_pixels"_s, 100 }, { u"negative_bowl"_s, false } };
    const QVariantMap before = m;
    visivo::units::scaleImageQualityMetrics(m, 1.0);
    QCOMPARE(m, before);   // the file's own unit touches nothing
    visivo::units::scaleImageQualityMetrics(m, 1e3);
    QCOMPARE(m.value(u"min"_s).toDouble(), -2000.0);
    QCOMPARE(m.value(u"max"_s).toDouble(), 8000.0);
    QCOMPARE(m.value(u"mean"_s).toDouble(), 1000.0);
    QCOMPARE(m.value(u"median"_s).toDouble(), 500.0);
    QCOMPARE(m.value(u"robust_std"_s).toDouble(), 250.0);
    for (const QString &k : { u"dynamic_range"_s, u"negative_fraction"_s, u"striping_metric"_s,
                              u"total_pixels"_s, u"negative_bowl"_s })
        QCOMPARE(m.value(k), before.value(k));
    // a key the backend left out is not made up
    QVariantMap sparse{ { u"max"_s, 2.0 } };
    visivo::units::scaleImageQualityMetrics(sparse, 10.0);
    QCOMPARE(sparse.size(), 1);
    QCOMPARE(sparse.value(u"max"_s).toDouble(), 20.0);
}

void TestBrightnessUnitPrefs::aLayerIsRescaledByTheRatioOfItsScales()
{
    using visivo::units::rescaleFactor;
    // Jy/beam -> mJy/beam, then mJy -> uJy, then back to the file's own: each step multiplies
    // what is held by new over old, so the three steps compose to the one from the file.
    QCOMPARE(rescaleFactor(1.0, 1e3), 1e3);
    QCOMPARE(rescaleFactor(1e3, 1e6), 1e3);
    QCOMPARE(rescaleFactor(1e6, 1.0), 1e-6);
    QCOMPARE(rescaleFactor(1e3, 1e3), 1.0);
    // A scale that is not a positive number changes nothing.
    QCOMPARE(rescaleFactor(0.0, 1e3), 1.0);
    QCOMPARE(rescaleFactor(1.0, -2.0), 1.0);
    QCOMPARE(rescaleFactor(std::nan(""), 1e3), 1.0);
}

void TestBrightnessUnitPrefs::aLayerBufferIsScaledInPlaceAndBlanksStayBlank()
{
    std::vector<float> v{ 1.0f, -2.5f, std::numeric_limits<float>::quiet_NaN(), 0.0f };
    visivo::units::scaleFloats(v.data(), static_cast<qsizetype>(v.size()), 1e3);
    QCOMPARE(v[0], 1000.0f);
    QCOMPARE(v[1], -2500.0f);
    QVERIFY(std::isnan(v[2]));
    QCOMPARE(v[3], 0.0f);
    // There and back again: one rounding each way, still the file's value to float precision.
    visivo::units::scaleFloats(v.data(), static_cast<qsizetype>(v.size()), 1e-3);
    QVERIFY(std::abs(v[0] - 1.0f) < 1e-6f);
    // Scale 1, a bad scale and no buffer touch nothing.
    std::vector<float> w{ 3.0f };
    visivo::units::scaleFloats(w.data(), 1, 1.0);
    visivo::units::scaleFloats(w.data(), 1, 0.0);
    visivo::units::scaleFloats(w.data(), 1, std::nan(""));
    visivo::units::scaleFloats(nullptr, 4, 10.0);
    QCOMPARE(w[0], 3.0f);
}

void TestBrightnessUnitPrefs::onlyAFileWithAUnitIsConvertedAsALayer()
{
    using visivo::units::layerConvertible;
    // The base always (its unit is the dataset's); a layer needs a file and a unit.
    QVERIFY(layerConvertible(true, QString(), QString()));
    QVERIFY(layerConvertible(false, u"/data/b.fits"_s, u"Jy/beam"_s));
    QVERIFY(!layerConvertible(false, u"/data/b.fits"_s, QString()));
    QVERIFY(!layerConvertible(false, u"/data/b.fits"_s, u"  "_s));
    // A map computed in the window has no file.
    QVERIFY(!layerConvertible(false, QString(), u"Jy/beam"_s));
}

void TestBrightnessUnitPrefs::aLayerIsNamedInItsChoiceElseItsFilesUnit()
{
    using visivo::units::layerShownUnit;
    QCOMPARE(layerShownUnit(u"µJy/sr"_s, u"MJy/sr"_s), u"µJy/sr"_s);
    QCOMPARE(layerShownUnit(QString(), u"MJy/sr"_s), u"MJy/sr"_s);
    QCOMPARE(layerShownUnit(QString(), QString()), QString());
}

void TestBrightnessUnitPrefs::aLayerThatWouldOverflowIsRefused()
{
    using visivo::units::scaledValuesFit;
    // An MJy/sr layer with 700 MJy/sr as uJy/sr is 7e14: fine. 1e30 as uJy/sr (x1e12) is not.
    const std::vector<float> ok{ 700.0f, -3.0f, std::numeric_limits<float>::quiet_NaN() };
    QVERIFY(scaledValuesFit(ok.data(), 3, 1e12));
    const std::vector<float> big{ 1e30f, 1.0f };
    QVERIFY(!scaledValuesFit(big.data(), 2, 1e12));
    // Blanks and infinities already in the data do not count; a bad scale never fits.
    const std::vector<float> inf{ std::numeric_limits<float>::infinity(), 2.0f };
    QVERIFY(scaledValuesFit(inf.data(), 2, 1e3));
    QVERIFY(!scaledValuesFit(ok.data(), 3, 0.0));
    QVERIFY(!scaledValuesFit(ok.data(), 3, std::nan("")));
    QVERIFY(!scaledValuesFit(nullptr, 3, 1.0));
}

void TestBrightnessUnitPrefs::aChainOfUnitsReturnsTheFilesValuesExactly()
{
    // A layer keeps the file's values while it is in another unit and always scales from them:
    // Jy -> mJy -> uJy -> mJy -> Jy gives back the file's floats bit for bit.
    const std::vector<float> file{ 0.1f, 1.0f / 3.0f, 12345.678f, -7.77e-5f, 3.3f };
    std::vector<float> live(file.size());
    for (double scale : { 1e3, 1e6, 1e3 })
        visivo::units::fillScaled(file.data(), live.data(), static_cast<qsizetype>(file.size()), scale);
    QCOMPARE(live[0], static_cast<float>(0.1f * 1e3));
    visivo::units::fillScaled(file.data(), live.data(), static_cast<qsizetype>(file.size()), 1.0);
    for (std::size_t i = 0; i < file.size(); ++i)
        QCOMPARE(live[i], file[i]);
}

void TestBrightnessUnitPrefs::aLayerMadeTheBaseOpensInTheUnitItWasShownIn()
{
    // Remove Layer on the base makes another layer the base (#882): it opens in the unit it was
    // shown in, over what was remembered for its file, and in the remembered one without a wish.
    const BrightnessOffers offers = jyOffers();
    bp::Remembered remembered;
    remembered.fileUnit = u"Jy/beam"_s;
    remembered.unit = u"µJy/beam"_s;
    const auto *wished = bp::toOpenIn(u"mJy/beam"_s, remembered, offers);
    QVERIFY(wished);
    QCOMPARE(wished->unit, u"mJy/beam"_s);
    const auto *kept = bp::toOpenIn(QString(), remembered, offers);
    QVERIFY(kept);
    QCOMPARE(kept->unit, u"µJy/beam"_s);
    // A unit the backend does not offer, the file's own, or no offers at all: the file's own unit
    // when asked, else nothing remembered applies either way it did before.
    QVERIFY(!bp::toOpenIn(u"kJy/beam"_s, remembered, offers));
    QVERIFY(!bp::toOpenIn(u"Jy/beam"_s, remembered, offers));
    QVERIFY(!bp::toOpenIn(u"mJy/beam"_s, remembered, BrightnessOffers{}));
}
