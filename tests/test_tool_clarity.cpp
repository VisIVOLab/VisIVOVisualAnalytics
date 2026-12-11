// test_tool_clarity.cpp
// See TestToolClarity.h (issue #863).

#include "TestToolClarity.h"

#include "CommandGate.h"
#include "ParametersBadge.h"
#include "RegionFlux.h"

#include <QTest>

using namespace Qt::StringLiterals;

void TestToolClarity::theParametersTabIsMarkedOnlyWhileAToolWaitsInIt()
{
    // No tool on: the plain name. A tool on and the tab in front: nothing to point at.
    QCOMPARE(ParametersBadge::tabText(u"Parameters"_s, QString(), false), u"Parameters"_s);
    QCOMPARE(ParametersBadge::tabText(u"Parameters"_s, u"Moment Maps"_s, true), u"Parameters"_s);
    // A tool on and another tab in front: marked, and the tooltip names the tool.
    QCOMPARE(ParametersBadge::tabText(u"Parameters"_s, u"Moment Maps"_s, false),
             u"Parameters •"_s);
    QVERIFY(ParametersBadge::tabToolTip(u"Moment Maps"_s, false).contains(u"Moment Maps"_s));
    QVERIFY(ParametersBadge::tabToolTip(u"Moment Maps"_s, true).isEmpty());
    QVERIFY(ParametersBadge::tabToolTip(QString(), false).isEmpty());
}

void TestToolClarity::gaussianComponentsFitOnlyInsideAnAreaRegion()
{
    using namespace CommandGate;
    QVERIFY(imageFitRun(true, {}, true).enabled);
    // No area region: greyed, and the reason points at step 1.
    const Gate noRegion = imageFitRun(true, {}, false);
    QVERIFY(!noRegion.enabled);
    QVERIFY(noRegion.reason.contains(u"area region"_s));
    // No map at all: the map's own reason wins, then the default one.
    QCOMPARE(imageFitRun(false, u"Show a map first."_s, true).reason, u"Show a map first."_s);
    QVERIFY(!imageFitRun(false, {}, true).reason.isEmpty());
}

void TestToolClarity::hiMassNeedsAnHiFluxMap()
{
    using namespace CommandGate;
    QVERIFY(hiMass(true, u"Jy/beam km/s"_s).enabled);
    const Gate no = hiMass(false, u"Jy/beam"_s);
    QVERIFY(!no.enabled);
    QVERIFY(no.reason.contains(u"HI flux"_s));
    QVERIFY(no.reason.contains(u"The map shown is in Jy/beam."_s));
    // An unknown unit adds nothing to the sentence.
    QCOMPARE(hiMass(false, QString()).reason, needHiFluxMap());
}

void TestToolClarity::hiMassIsOfferedForTheUnitsAnHiMapHas()
{
    using visivo::flux::hiMassApplies;
    using visivo::flux::parseFluxUnit;
    for (const QString &unit : { u"Jy/beam km/s"_s, u"Jy/beam.km/s"_s, u"Jy/beam m/s"_s,
                                 u"mJy/beam km/s"_s, u"Jy/pixel km/s"_s })
        QVERIFY2(hiMassApplies(parseFluxUnit(unit), 0.0), qPrintable(unit));
    // A channel map, a continuum map and a temperature map have no HI mass.
    for (const QString &unit : { u"Jy/beam"_s, u"mJy/beam"_s, u"K"_s, u"K km/s"_s, QString() })
        QVERIFY2(!hiMassApplies(parseFluxUnit(unit), 0.0), qPrintable(unit));
    // The 21-cm line is the one: a moment of CO has none.
    QVERIFY(hiMassApplies(parseFluxUnit(u"Jy/beam m/s"_s), visivo::flux::kHiRestHz));
    QVERIFY(!hiMassApplies(parseFluxUnit(u"Jy/beam m/s"_s), 115.27e9));
}
