// test_tool_params.cpp
// Unit tests for the parameters of the analysis tools whose blocks sit in the
// right Inspector (issue #685). The blocks themselves are widgets; what they
// read and remember is pure, and is checked here.

#include "TestToolParams.h"

#include "ChannelMapsLayout.h"
#include "FitsSpectrumTable.h"
#include "ProfileSaveWording.h"
#include "CubeToolGate.h"
#include "MomentParams.h"
#include "ProvenanceWrap.h"
#include "SpectralToolParams.h"
#include "SpectrumRowModel.h"

#include <QRegularExpression>
#include <QTest>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace visivo::moment;

void TestToolParams::momentSaved_roundTrips()
{
    Config c;
    c.order = 2;
    c.channelStart = 10;
    c.channelEnd = 80;
    c.maskEnabled = false;
    c.thresholdAuto = false;
    c.thresholdValue = 0.0125;
    bool restored = false;
    const Config back = fromSaved(Config{}, toSaved(c), /*depth=*/128, &restored);
    QVERIFY(restored);
    QCOMPARE(back.channelStart, 10);
    QCOMPARE(back.channelEnd, 80);
    QCOMPARE(back.maskEnabled, false);
    QCOMPARE(back.thresholdAuto, false);
    QCOMPARE(back.thresholdValue, 0.0125);
}

void TestToolParams::momentSaved_keepsTheThresholdInTheFilesUnit()
{
    // The window shows mJy (x1000 on the file's Jy): 2.5 mJy is saved as 0.0025 Jy,
    // and comes back as 2.5 whatever unit the next session shows it in (issue #582).
    Config c;
    c.thresholdValue = 2.5;
    const QVariantMap saved = toSaved(c, 1000.0);
    QCOMPARE(saved.value(u"thresholdValue"_s).toDouble(), 0.0025);
    QCOMPARE(fromSaved(Config{}, saved, 64, nullptr, 1000.0).thresholdValue, 2.5);
    QCOMPARE(fromSaved(Config{}, saved, 64, nullptr, 1.0).thresholdValue, 0.0025);
    // No scale given: the value as it is.
    QCOMPARE(toSaved(c).value(u"thresholdValue"_s).toDouble(), 2.5);
}

void TestToolParams::momentSaved_neverKeepsTheOrder()
{
    // The order comes from the menu entry that opened the tool, not from the
    // last session: the stored map has no key for it.
    Config c;
    c.order = 3;
    QVERIFY(!toSaved(c).contains(u"order"_s));
    Config base;
    base.order = 1;
    QCOMPARE(fromSaved(base, toSaved(c), 64).order, 1);
}

void TestToolParams::momentSaved_emptyMeansDefaultsAndFullCube()
{
    bool restored = true;
    const Config c = fromSaved(Config{}, {}, /*depth=*/50, &restored);
    QVERIFY(!restored);
    QCOMPARE(c.channelStart, 0);
    QCOMPARE(c.channelEnd, 49);
    QVERIFY(c.maskEnabled);     // masked by default
    QVERIFY(c.thresholdAuto);   // with the automatic threshold
}

void TestToolParams::momentSaved_clampsToTheCubeDepth()
{
    // A settings file from a longer cube, or edited by hand.
    const QVariantMap saved{ { u"channelStart"_s, 5 }, { u"channelEnd"_s, 900 } };
    const Config c = fromSaved(Config{}, saved, /*depth=*/100);
    QCOMPARE(c.channelStart, 5);
    QCOMPARE(c.channelEnd, 99);
    const QVariantMap negative{ { u"channelStart"_s, -7 }, { u"channelEnd"_s, 20 } };
    QCOMPARE(fromSaved(Config{}, negative, 100).channelStart, 0);
}

void TestToolParams::momentSaved_invertedRangeMeansFullCube()
{
    const QVariantMap saved{ { u"channelStart"_s, 60 }, { u"channelEnd"_s, 10 } };
    const Config c = fromSaved(Config{}, saved, /*depth=*/80);
    QCOMPARE(c.channelStart, 0);
    QCOMPARE(c.channelEnd, 79);
    // One channel: nothing to widen.
    const Config one = fromSaved(Config{}, {}, 1);
    QCOMPARE(one.channelStart, 0);
    QCOMPARE(one.channelEnd, 0);
}

void TestToolParams::momentRange_validity()
{
    QVERIFY(validChannelRange(0, 0));
    QVERIFY(validChannelRange(3, 9));
    QVERIFY(!validChannelRange(9, 3));
}

void TestToolParams::momentThreshold_decimalsShowASmallSigma()
{
    QCOMPARE(thresholdDecimals(0.0), 6);
    QCOMPARE(thresholdDecimals(-1.0), 6);
    QCOMPARE(thresholdDecimals(0.5), 6);
    // 3 sigma = 4.5e-7: seven places to the first digit, four more.
    QVERIFY(thresholdDecimals(4.5e-7) >= 10);
    QCOMPARE(thresholdDecimals(1e-30), 15);   // capped
}

void TestToolParams::channelMaps_panelCountAndRows()
{
    namespace cm = visivo::cmlayout;
    QCOMPARE(cm::panelCount(1, 64, 1), 64);
    QCOMPARE(cm::panelCount(1, 64, 5), 13);   // 1, 6, ..., 61
    QCOMPARE(cm::panelCount(7, 7, 3), 1);
    QCOMPARE(cm::panelCount(9, 3, 1), 0);     // inverted
    QCOMPARE(cm::panelCount(1, 10, 0), 10);   // a zero stride counts as one
    QCOMPARE(cm::rowCount(64, 8), 8);
    QCOMPARE(cm::rowCount(13, 8), 2);
    QCOMPARE(cm::rowCount(0, 8), 0);
    QCOMPARE(cm::rowCount(5, 0), 5);
}

// ── Line-width map ───────────────────────────────────────────────────────────

void TestToolParams::linewidthAxis_isClassifiedFromTheHeader()
{
    namespace sp = visivo::spectral;
    QCOMPARE(sp::classifyAxis(u"VRAD"_s, {}), sp::AxisKind::Velocity);
    QCOMPARE(sp::classifyAxis(u"VELO-LSR"_s, {}), sp::AxisKind::Velocity);
    QCOMPARE(sp::classifyAxis({}, u"km/s"_s), sp::AxisKind::Velocity);
    QCOMPARE(sp::classifyAxis(u"FREQ"_s, u"Hz"_s), sp::AxisKind::Frequency);
    QCOMPARE(sp::classifyAxis({}, u"GHz"_s), sp::AxisKind::Frequency);
    QCOMPARE(sp::classifyAxis(u"WAVE"_s, {}), sp::AxisKind::Wavelength);
    QCOMPARE(sp::classifyAxis({}, u"nm"_s), sp::AxisKind::Wavelength);
    QCOMPARE(sp::classifyAxis({}, {}), sp::AxisKind::Unknown);
    QCOMPARE(sp::axisLabel(sp::AxisKind::Frequency), u"Frequency"_s);
}

void TestToolParams::linewidthProblem_checksRangeAndRestFrequency()
{
    namespace sp = visivo::spectral;
    sp::LinewidthInputs in;
    in.depth = 100;
    in.channelStart = 1;
    in.channelEnd = 100;
    in.axis = sp::AxisKind::Velocity;
    QVERIFY(sp::linewidthProblem(in).isEmpty());

    in.channelStart = 60;
    in.channelEnd = 20;
    QVERIFY(sp::linewidthProblem(in).contains(u"Start channel"_s));
    in.channelStart = 1;
    in.channelEnd = 101;
    QVERIFY(sp::linewidthProblem(in).contains(u"outside"_s));

    // A frequency or wavelength axis needs a rest frequency; an unknown one
    // does not insist, a velocity one never asks.
    in.channelEnd = 100;
    in.axis = sp::AxisKind::Frequency;
    QVERIFY(sp::linewidthProblem(in).contains(u"frequency"_s));
    in.restFreqGHz = 115.271;
    QVERIFY(sp::linewidthProblem(in).isEmpty());
    in.restFreqGHz = 0.0;
    in.axis = sp::AxisKind::Unknown;
    QVERIFY(sp::linewidthProblem(in).isEmpty());
    in.axis = sp::AxisKind::Wavelength;
    QVERIFY(!sp::linewidthProblem(in).isEmpty());

    QCOMPARE(sp::linewidthRestFreqHz(sp::AxisKind::Velocity, 115.0), 0.0);
    QCOMPARE(sp::linewidthRestFreqHz(sp::AxisKind::Frequency, 115.0), 115.0e9);
}

void TestToolParams::linewidthMethod_picksPathAndFrame()
{
    namespace sp = visivo::spectral;
    // The Gaussian fit is the only one that pays a fit per pixel; both FWHM
    // methods show the FWHM frame, the equivalent width its own.
    QVERIFY(!sp::linewidthMethod(u"fwhm"_s).fastPath);
    QCOMPARE(sp::linewidthMethod(u"fwhm"_s).frame, u"fwhm"_s);
    QVERIFY(sp::linewidthMethod(u"fwhm_fast"_s).fastPath);
    QCOMPARE(sp::linewidthMethod(u"fwhm_fast"_s).frame, u"fwhm"_s);
    QVERIFY(sp::linewidthMethod(u"ew"_s).fastPath);
    QCOMPARE(sp::linewidthMethod(u"ew"_s).frame, u"ew"_s);
}

void TestToolParams::linewidthRecipe_saysHowTheMapWasMade()
{
    namespace sp = visivo::spectral;
    const QVariantMap plain = sp::linewidthRecipe(u"EW"_s, 3, 40, false, 0.5, {}, 0.0);
    QCOMPARE(plain.value(u"Method"_s).toString(), u"EW"_s);
    QCOMPARE(plain.value(u"Channels"_s).toString(), u"3–40"_s);
    QCOMPARE(plain.value(u"Mask"_s).toString(), u"none"_s);
    QVERIFY(!plain.contains(u"Rest frequency"_s));

    const QVariantMap typed = sp::linewidthRecipe(u"EW"_s, 1, 9, true, 0.25, {}, 1.15e11);
    QCOMPARE(typed.value(u"Mask"_s).toString(), u">= 0.25"_s);
    QCOMPARE(typed.value(u"Rest frequency"_s).toString(), u"115.000000 GHz"_s);

    // The estimate's 3 sigma says where it came from.
    const QVariantMap fromNoise =
            sp::linewidthRecipe(u"EW"_s, 1, 9, true, 0.003, u"3σ of the noise estimate, x"_s, 0.0);
    QVERIFY(fromNoise.value(u"Mask"_s).toString().contains(u"3σ of the noise estimate"_s));
}

// ── Baseline subtraction ─────────────────────────────────────────────────────

void TestToolParams::baselineRanges_parseOneBasedInclusive()
{
    namespace sp = visivo::spectral;
    QString error;
    const auto r = sp::parseLineFreeRanges(u"1-50, 200-300"_s, 400, error);
    QVERIFY(error.isEmpty());
    QCOMPARE(r.size(), 2);
    QCOMPARE(r.at(0), qMakePair(0, 49));   // 0-based for the backend
    QCOMPARE(r.at(1), qMakePair(199, 299));
    // Every spelling of a range, and a lone channel as a range of one.
    const auto s = sp::parseLineFreeRanges(u"5..9; 12:14, 20"_s, 30, error);
    QVERIFY(error.isEmpty());
    QCOMPARE(s.size(), 3);
    QCOMPARE(s.at(0), qMakePair(4, 8));
    QCOMPARE(s.at(1), qMakePair(11, 13));
    QCOMPARE(s.at(2), qMakePair(19, 19));
}

void TestToolParams::baselineRanges_rejectWhatCannotRun()
{
    namespace sp = visivo::spectral;
    QString error;
    QVERIFY(sp::parseLineFreeRanges(u"1-500"_s, 400, error).isEmpty());
    QVERIFY(error.contains(u"out of bounds"_s));
    error.clear();
    QVERIFY(sp::parseLineFreeRanges(u"90-10"_s, 400, error).isEmpty());
    QVERIFY(error.contains(u"≤"_s));
    error.clear();
    QVERIFY(sp::parseLineFreeRanges(u"abc"_s, 400, error).isEmpty());
    QVERIFY(error.contains(u"Cannot parse"_s));
    error.clear();
    QVERIFY(sp::parseLineFreeRanges(u"0"_s, 400, error).isEmpty());
    QVERIFY(!error.isEmpty());
    // Nothing but separators gives no range, which the block refuses (with or
    // without an error text: a bare ",,," has none, a blank piece has one).
    error.clear();
    QVERIFY(sp::parseLineFreeRanges(u",,;"_s, 400, error).isEmpty());
    QVERIFY(error.isEmpty());
}

// ── Stack ────────────────────────────────────────────────────────────────────

void TestToolParams::stackEntries_oneRowPerFileCurrentWins()
{
    namespace sp = visivo::spectral;
    // The same file registered twice (a baseline's output and its reopening) is
    // one row, and the window's own registration is the one that stays.
    const QVector<sp::StackEntry> in{
        { u"a1"_s, u"cube"_s, u"a.fits"_s, 10, 10, 20, u"/d/a.fits"_s },
        { u"b1"_s, u"cube"_s, u"b.fits"_s, 10, 10, 20, u"/d/b.fits"_s },
        { u"a2"_s, u"cube"_s, u"a.fits"_s, 10, 10, 20, u"/d/a.fits"_s },
        { u"x"_s, u"cube"_s, u"x"_s, 10, 10, 20, QString() },
        { u"y"_s, u"cube"_s, u"y"_s, 10, 10, 20, QString() },
    };
    const auto identity = [](const QString &path) { return path; };
    const auto out = sp::uniqueByFile(in, u"a2"_s, identity);
    QCOMPARE(out.size(), 4);   // a, b, and the two with no path (never duplicates)
    QCOMPARE(out.at(0).datasetId, u"a2"_s);
    QCOMPARE(sp::uniqueByFile(in, u"none"_s, identity).at(0).datasetId, u"a1"_s);
    // Paths that canonicalise to one file are one row.
    const auto lower = [](const QString &path) { return path.toLower(); };
    const QVector<sp::StackEntry> cased{
        { u"p"_s, u"cube"_s, u"p"_s, 1, 1, 1, u"/D/P.fits"_s },
        { u"q"_s, u"cube"_s, u"q"_s, 1, 1, 1, u"/d/p.fits"_s },
    };
    QCOMPARE(sp::uniqueByFile(cased, {}, lower).size(), 1);
}

void TestToolParams::stackEntries_shapeDecidesWhoCanJoin()
{
    namespace sp = visivo::spectral;
    const QVector<sp::StackEntry> entries{
        { u"img"_s, u"image"_s, u"img"_s, 10, 10, 1, {} },
        { u"c1"_s, u"cube"_s, u"c1"_s, 10, 10, 20, {} },
        { u"c2"_s, u"cube"_s, u"c2"_s, 10, 10, 30, {} },
        { u"c3"_s, u"cube"_s, u"c3"_s, 0, 0, 0, {} },   // shape not known yet
        { u"u"_s, QString(), u"u"_s, 10, 10, 20, {} },  // unknown kind
    };
    QVERIFY(!sp::stackable(entries.at(0)));   // an image does not stack
    QVERIFY(sp::stackable(entries.at(1)));
    QVERIFY(sp::stackable(entries.at(4)));    // the benefit of the doubt

    // The window's own cube sets the reference, else the first known shape.
    QCOMPARE(sp::stackReference(entries, u"c2"_s).depth, 30);
    QCOMPARE(sp::stackReference(entries, u"c3"_s).depth, 1);   // c3 unknown: first known
    QVERIFY(!sp::stackReference({}, u"c1"_s).known());

    const sp::StackShape r20{ 10, 10, 20 };
    QVERIFY(sp::shapeCompatible(entries.at(1), r20));
    QVERIFY(!sp::shapeCompatible(entries.at(2), r20));   // another depth
    QVERIFY(sp::shapeCompatible(entries.at(3), r20));    // unknown shape is let through
    QVERIFY(sp::shapeCompatible(entries.at(2), sp::StackShape{}));   // no reference
}

void TestToolParams::stackReady_needsTwo()
{
    QVERIFY(!visivo::spectral::stackReady(0));
    QVERIFY(!visivo::spectral::stackReady(1));
    QVERIFY(visivo::spectral::stackReady(2));
    QVERIFY(visivo::spectral::stackReady(7));
}

void TestToolParams::stackAxis_theWindowsOwnAxisWhenItIsTheReference()
{
    namespace sp = visivo::spectral;
    sp::StackAxisSources s;
    s.windowIsReference = true;
    s.windowKey = { 100.0, 105.0, 110.0 };
    s.windowXTitle = u"Velocity (km/s)"_s;
    s.windowYLabel = u"Intensity (mK)"_s;
    s.windowScale = 1000.0;
    s.axis = { 1.0e5, 1.05e5, 1.1e5 };   // the backend's own, in m/s: not used
    s.axisType = u"VRAD"_s;
    s.axisUnit = u"m/s"_s;
    s.bunit = u"K"_s;
    const sp::StackAxis a = sp::stackAxis(s, 3);
    QVERIFY(a.fromWindow);
    QCOMPARE(a.key, s.windowKey);
    QCOMPARE(a.xLabel, u"Velocity (km/s)"_s);
    QCOMPARE(a.yLabel, u"Intensity (mK)"_s);   // the "Show as" unit the probe spectra carry
    QCOMPARE(a.valueScale, 1000.0);
    // The same labels as a probe spectrum, so the row layers the two in one plot.
    namespace sr = visivo::spectrumrow;
    QCOMPARE(sr::curveX(a.xLabel, s.windowXTitle), sr::curveX(QString(), s.windowXTitle));
    QCOMPARE(sr::unitOfAxisTitle(a.yLabel), sr::unitOfAxisTitle(s.windowYLabel));
}

void TestToolParams::stackAxis_cubesOnDifferentAxesAreStackedInChannels()
{
    namespace sp = visivo::spectral;
    sp::StackAxisSources s;
    s.windowIsReference = true;
    s.windowKey = { 100.0, 105.0, 110.0 };
    s.windowXTitle = u"Velocity (km/s)"_s;
    s.windowYLabel = u"Intensity (Jy/beam)"_s;
    s.axis = { 0, 1, 2 };
    s.axisType = u"CHANNEL"_s;
    s.bunit = u"Jy/beam"_s;
    s.axesDiffer = true;   // the backend said so: the window's axis is not the spectrum's
    const sp::StackAxis a = sp::stackAxis(s, 3);
    QVERIFY(!a.fromWindow);
    QCOMPARE(a.xLabel, u"Channel"_s);
    QCOMPARE(a.key, (QVector<double>{ 0, 1, 2 }));
    QCOMPARE(a.yLabel, u"Intensity (Jy/beam)"_s);
}

void TestToolParams::stackAxis_theReferenceCubesAxisWhenItIsNotTheWindows()
{
    namespace sp = visivo::spectral;
    sp::StackAxisSources s;
    s.windowIsReference = false;
    s.windowKey = { 1.0, 2.0 };
    s.windowXTitle = u"Frequency (Hz)"_s;
    s.axis = { 1000.0, 1005.0 };
    s.axisType = u"VRAD"_s;
    s.axisUnit = u"km/s"_s;
    s.bunit = u"Jy/beam"_s;
    const sp::StackAxis a = sp::stackAxis(s, 2);
    QVERIFY(!a.fromWindow);
    QCOMPARE(a.key, (QVector<double>{ 1000.0, 1005.0 }));
    QCOMPARE(a.xLabel, u"VRAD (km/s)"_s);
    QCOMPARE(a.yLabel, u"Intensity (Jy/beam)"_s);
    QCOMPARE(a.valueScale, 1.0);
    // An axis with no unit is named by its type alone.
    s.axisUnit.clear();
    QCOMPARE(sp::stackAxis(s, 2).xLabel, u"VRAD"_s);
}

void TestToolParams::stackAxis_aCubeWithNoAxisIsInChannelsButKeepsItsUnit()
{
    namespace sp = visivo::spectral;
    sp::StackAxisSources s;
    s.axis = { 0.0, 1.0, 2.0 };
    s.axisType = u"CHANNEL"_s;
    s.bunit = u"Jy/beam"_s;
    const sp::StackAxis a = sp::stackAxis(s, 3);
    QCOMPARE(a.xLabel, u"Channel"_s);
    QCOMPARE(a.key, (QVector<double>{ 0.0, 1.0, 2.0 }));
    QCOMPARE(a.yLabel, u"Intensity (Jy/beam)"_s);
    // Nothing known at all: the channel index and a plain intensity.
    const sp::StackAxis none = sp::stackAxis({}, 2);
    QCOMPARE(none.xLabel, u"Channel"_s);
    QCOMPARE(none.yLabel, u"Intensity"_s);
}

void TestToolParams::stackAxis_anAxisOfAnotherLengthIsNotUsed()
{
    namespace sp = visivo::spectral;
    sp::StackAxisSources s;
    s.windowIsReference = true;
    s.windowKey = { 1.0, 2.0 };       // the window's cube has 2 channels, the stack 3
    s.windowXTitle = u"Velocity (km/s)"_s;
    s.axis = { 1.0, 2.0 };
    s.axisType = u"VRAD"_s;
    const sp::StackAxis a = sp::stackAxis(s, 3);
    QVERIFY(!a.fromWindow);
    QCOMPARE(a.xLabel, u"Channel"_s);
    QCOMPARE(a.key.size(), 3);
}

void TestToolParams::stackOrder_theWindowsCubeGoesFirst()
{
    namespace sp = visivo::spectral;
    QCOMPARE(sp::stackSendOrder({ u"b"_s, u"a"_s, u"c"_s }, u"a"_s),
             (QStringList{ u"a"_s, u"b"_s, u"c"_s }));
    QCOMPARE(sp::stackSendOrder({ u"b"_s, u"c"_s }, u"a"_s), (QStringList{ u"b"_s, u"c"_s }));
    QCOMPARE(sp::stackSendOrder({ u"a"_s, u"b"_s }, u"a"_s), (QStringList{ u"a"_s, u"b"_s }));
}

void TestToolParams::stackCube_refusedWithTheReasonWhenTheShapesDiffer()
{
    namespace sp = visivo::spectral;
    const sp::StackEntry a{ u"a"_s, u"cube"_s, u"A.fits"_s, 10, 10, 20, {} };
    const sp::StackEntry b{ u"b"_s, u"cube"_s, u"B.fits"_s, 10, 10, 20, {} };
    const sp::StackEntry c{ u"c"_s, u"cube"_s, u"C.fits"_s, 10, 12, 20, {} };
    const sp::StackEntry unknown{ u"d"_s, u"cube"_s, u"D.fits"_s, 0, 0, 0, {} };
    QVERIFY(sp::stackCubeRefusal({ a, b }).isEmpty());
    QVERIFY(sp::stackCubeRefusal({ a, unknown }).isEmpty());   // the backend checks it again
    const QString why = sp::stackCubeRefusal({ a, c });
    QVERIFY(why.contains(u"C.fits"_s));
    QVERIFY(why.contains(u"10 x 12 x 20"_s) && why.contains(u"10 x 10 x 20"_s));
    QVERIFY(!sp::stackCubeRefusal({ a }).isEmpty());   // one cube is nothing to combine
}

// ── A cube a tool saved (#998) ───────────────────────────────────────────────

void TestToolParams::resultCube_recordKeepsTheFileAndSaysWorkspaceExports()
{
    namespace sp = visivo::spectral;
    const QVariantMap p = sp::resultCubeParams(u"/home/u/.visivo/exports/W_baseline_poly1_1.fits"_s,
                                               u"ds_1"_s, { { u"Summary"_s, u"RMS"_s } });
    QCOMPARE(p.value(u"Output path"_s).toString(),
             u"/home/u/.visivo/exports/W_baseline_poly1_1.fits"_s);
    QCOMPARE(p.value(u"New dataset ID"_s).toString(), u"ds_1"_s);
    QCOMPARE(p.value(u"File"_s).toString(), u"W_baseline_poly1_1.fits"_s);
    QCOMPARE(p.value(u"Summary"_s).toString(), u"RMS"_s);   // the tool's own recipe stays
    // Not "temporary": removing the row must never delete the user's export.
    QVERIFY(!p.value(u"Storage"_s).toString().contains(u"temporary"_s, Qt::CaseInsensitive));
    QCOMPARE(p.value(u"Storage"_s).toString(), u"Workspace Exports"_s);
    QVERIFY(!sp::resultCubeParams(u"/x/a.fits"_s, {}).contains(u"New dataset ID"_s));
}

void TestToolParams::resultCube_labelsAreNumberedPerSource()
{
    namespace sp = visivo::spectral;
    const QString base = u"Baseline-subtracted cube"_s;
    // The label carries the number of the file the backend wrote.
    QCOMPARE(sp::exportNumber(u"/ex/W_baseline_poly1_2.fits"_s), 2);
    QCOMPARE(sp::exportNumber(u"/ex/W_baseline_median_14.FITS"_s), 14);
    QCOMPARE(sp::exportNumber(u"/ex/W.fits"_s), 0);
    QCOMPARE(sp::numberedProductLabel(base, 2, u"W.fits"_s),
             u"Baseline-subtracted cube 2 (W.fits)"_s);
    QCOMPARE(sp::numberedProductLabel(base, 0, u"W.fits"_s),
             u"Baseline-subtracted cube (W.fits)"_s);   // not saved yet
}

void TestToolParams::resultCube_equivalentRangesAreOneSelection()
{
    namespace sp = visivo::spectral;
    using R = QVector<QPair<int, int>>;
    QCOMPARE(sp::normalizedRanges({ { 22, 31 }, { 0, 10 } }), (R{ { 0, 10 }, { 22, 31 } }));
    QCOMPARE(sp::normalizedRanges({ { 0, 5 }, { 3, 10 }, { 11, 12 } }), (R{ { 0, 12 } }));   // overlap, touch
    QCOMPARE(sp::normalizedRanges({ { 4, 4 }, { 6, 6 } }), (R{ { 4, 4 }, { 6, 6 } }));      // a gap stays
    QVERIFY(sp::normalizedRanges({}).isEmpty());
}

void TestToolParams::resultCube_sameParametersSameKey()
{
    namespace sp = visivo::spectral;
    const QStringList a{ u"poly1"_s, u"0-9"_s, u"22-31"_s };
    QCOMPARE(sp::runKey(a), sp::runKey(QStringList(a)));
    QVERIFY(sp::runKey(a) != sp::runKey({ u"poly2"_s, u"0-9"_s, u"22-31"_s }));
    QVERIFY(sp::runKey(a) != sp::runKey({ u"poly1"_s, u"0-9"_s, u"22-30"_s }));
    // The parts are not glued: "ab"+"c" is not "a"+"bc".
    QVERIFY(sp::runKey({ u"ab"_s, u"c"_s }) != sp::runKey({ u"a"_s, u"bc"_s }));
    QVERIFY(!sp::runKey(a).isEmpty());
}

void TestToolParams::resultCube_pickerNamesADerivedCubeLikeItsRow()
{
    namespace sp = visivo::spectral;
    const auto same = [](const QString &p) { return p; };
    const QVector<sp::DerivedCube> derived{
        { u"Baseline-subtracted cube 1 (W.fits)"_s, u"ds_b"_s, u"/ex/W_baseline_poly1_1.fits"_s } };
    // By its dataset id…
    QCOMPARE(sp::derivedCubeName(derived, u"ds_b"_s, {}, same),
             u"Baseline-subtracted cube 1 (W.fits)"_s);
    // …and by its file, for the cube opened again from it under a second id.
    QCOMPARE(sp::derivedCubeName(derived, u"ds_other"_s, u"/ex/W_baseline_poly1_1.fits"_s, same),
             u"Baseline-subtracted cube 1 (W.fits)"_s);
    // A cube no row made is not named by any: the picker falls back to its file name.
    QVERIFY(sp::derivedCubeName(derived, u"ds_w"_s, u"/data/W.fits"_s, same).isEmpty());
    QVERIFY(sp::derivedCubeName({}, u"ds_b"_s, u"/ex/W_baseline_poly1_1.fits"_s, same).isEmpty());
}

// ── Gate ─────────────────────────────────────────────────────────────────────

void TestToolParams::spectralTools_goWithTheSpectralAxis()
{
    // Line width, baseline, stack and LTE read the third axis as a spectrum:
    // shown for a spectral cube whatever is on screen, hidden for a simulation
    // box whose third axis is Z.
    CubeToolGate::Inputs in;
    in.spectralAxis = true;
    QVERIFY(CubeToolGate::evaluate(in).spectralTools);
    in.slice2dVisible = false;
    in.view3dVisible = false;
    QVERIFY(CubeToolGate::evaluate(in).spectralTools);
    in.spectralAxis = false;
    QVERIFY(!CubeToolGate::evaluate(in).spectralTools);
    QVERIFY(CubeToolGate::isSpatialAxisType(u"Z"_s));
    QVERIFY(!CubeToolGate::isSpatialAxisType(u"VRAD"_s));
}

// ── Provenance values wrap ───────────────────────────────────────────────────

namespace {
// The longest stretch of the value between two places it may break.
int longestUnbroken(const QString &html)
{
    int longest = 0;
    for (const QString &word : html.split(QRegularExpression(u"[\\s\\x{200B}]"_s)))
        longest = std::max(longest, static_cast<int>(word.size()));
    return longest;
}
}   // namespace

void TestToolParams::provenanceWrap_breaksAfterSeparators()
{
    const QString path = u"/var/folders/zz/T/visivo_baseline-cube.fits"_s;
    const QString out = visivo::provenance::breakable(path);
    // A break after every separator, and nothing else changed.
    QCOMPARE(QString(out).remove(QChar(0x200B)), path);
    QVERIFY(out.contains(u"/\u200B"_s));
    QVERIFY(out.contains(u"_\u200B"_s));
    QVERIFY(longestUnbroken(out) <= visivo::provenance::kMaxRun);
}

void TestToolParams::provenanceWrap_breaksAWordWithNone()
{
    // The id of a baseline cube: 32 hex characters, no separator. It used to be
    // one word as wide as the Inspector and was clipped at its right edge.
    const QString id = u"3f9a1b2c4d5e6f708192a3b4c5d6e7f8"_s;
    const QString out = visivo::provenance::breakable(id);
    QCOMPARE(QString(out).remove(QChar(0x200B)), id);
    QVERIFY(longestUnbroken(out) <= visivo::provenance::kMaxRun);
    QVERIFY(out.contains(QChar(0x200B)));
    // A short value gets no break it does not need.
    QCOMPARE(visivo::provenance::breakable(u"polynomial"_s), u"polynomial"_s);
    // A long value of words keeps its own breaks: spaces end a run.
    QCOMPARE(QString(visivo::provenance::breakable(u"temporary file on the backend"_s))
                     .remove(QChar(0x200B)),
             u"temporary file on the backend"_s);
}

void TestToolParams::provenanceValue_numbersAreCutToTenDigits()
{
    using visivo::provenance::valueText;
    // The pixel scale of a power spectrum, as the backend returned it.
    QCOMPARE(valueText(QVariant(11.499999999983999)), u"11.5"_s);
    QCOMPARE(valueText(QVariant(0.123456789)), u"0.123456789"_s);
    QCOMPARE(valueText(QVariant(1420405751.77)), u"1420405751.77"_s);
    QCOMPARE(valueText(QVariant(59000.123456789)), u"59000.123457"_s);
    QCOMPARE(valueText(QVariant(-0.0)), u"0"_s);
    QCOMPARE(valueText(QVariant(0.1f)), u"0.1"_s);
    // A whole number has no decimals, however it was stored.
    QCOMPARE(valueText(QVariant(64.0)), u"64"_s);
    QCOMPARE(valueText(QVariant(64)), u"64"_s);
    QCOMPARE(valueText(QVariant(u"11.499999999983999"_s)), u"11.499999999983999"_s);
}

void TestToolParams::provenanceValue_longTextGoesUnderItsLabel()
{
    using namespace visivo::provenance;
    QVERIFY(!isLongValue(u"11.5"_s));
    QVERIFY(!isLongValue(u"yes"_s));
    QVERIFY(isLongValue(u"P ∝ ℓ^-2.31 ± 0.04 over 2953 – 5.441e+04 (12 bins)"_s));
}

void TestToolParams::provenanceWrap_escapesWithoutSplittingEntities()
{
    const QString out = visivo::provenance::breakable(u"A&B <x> AAAAAAAAAAAAAAAAAAAA"_s);
    // Every break is outside an entity: removing them leaves the plain escape.
    QCOMPARE(QString(out).remove(QChar(0x200B)),
             QStringLiteral("A&amp;B &lt;x&gt; AAAAAAAAAAAAAAAAAAAA"));
    QVERIFY(!out.contains(u"&\u200B"_s));
    QVERIFY(!out.contains(u"&amp\u200B"_s));
}

void TestToolParams::spectrumFits_isReadBackWithItsAxisAndUnits()
{
    const QVector<double> axis{ -30.5, -29.5, -28.5, -27.5 };
    const QVector<double> values{ 0.1, std::nan(""), 2.5, -1.0 };
    const QByteArray file = visivo::buildFitsSpectrumTable(
            axis, values, u"VRAD (km/s)"_s, u"Intensity (Jy/beam)"_s, u"VisIVO"_s, 12, 7);
    QVERIFY(visivo::looksLikeFits(file));
    QCOMPARE(file.size() % 2880, qsizetype(0));
    QVector<double> a, v;
    QString x, y, why;
    QVERIFY2(visivo::readFitsSpectrumTable(file, a, v, &x, &y, &why), qPrintable(why));
    QCOMPARE(a, axis);
    QCOMPARE(v.size(), values.size());
    QCOMPARE(v.at(0), 0.1);
    QVERIFY(std::isnan(v.at(1)));
    QCOMPARE(v.at(3), -1.0);
    QCOMPARE(x, u"VRAD (km/s)"_s);
    QCOMPARE(y, u"Intensity (Jy/beam)"_s);
}

void TestToolParams::spectrumFits_aChannelAxisAndMismatchedArrays()
{
    const QByteArray file = visivo::buildFitsSpectrumTable(
            { 0, 1, 2 }, { 1, 2, 3 }, u"Channel"_s, u"Intensity"_s);
    QVector<double> a, v;
    QString x, y;
    QVERIFY(visivo::readFitsSpectrumTable(file, a, v, &x, &y));
    QCOMPARE(x, u"Channel"_s);
    QCOMPARE(y, u"Intensity"_s);
    QVERIFY(visivo::buildFitsSpectrumTable({ 0, 1 }, { 1 }, u"a"_s, u"b"_s).isEmpty());
}

void TestToolParams::spectrumFits_savedFromASpectrumNotAProfile()
{
    const visivo::ProfileSaveWording spectrum = visivo::profileSaveWording(false, 3, 4);
    QVERIFY(spectrum.fitsButton.contains(u"FITS"_s));
    QCOMPARE(spectrum.fitsName, u"spectrum_x3_y4.fits"_s);
    QCOMPARE(spectrum.csvName, u"spectrum_x3_y4.csv"_s);
    QVERIFY(visivo::profileSaveWording(true).fitsButton.isEmpty());
}

void TestToolParams::profileWording_neverSaysSpectrum()
{
    // The X and Y profiles of an image and a profile along a path share this wording (#1016):
    // none of what they save may be called a spectrum.
    const visivo::ProfileSaveWording p = visivo::profileSaveWording(true);
    for (const QString &text : { p.pngButton, p.csvButton, p.pngTitle, p.csvTitle, p.pngName, p.csvName,
                                 p.noDataText })
        QVERIFY2(!text.contains(u"spectrum"_s, Qt::CaseInsensitive), qPrintable(text));
    QVERIFY(p.pngButton.contains(u"profile"_s));
    QVERIFY(p.csvButton.contains(u"profile"_s));
}
