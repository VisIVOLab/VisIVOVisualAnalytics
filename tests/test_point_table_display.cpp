// test_point_table_display.cpp
// See TestPointTableDisplay.h.

#include "TestPointTableDisplay.h"

#include "app/PointTableDisplay.h"
#include "gui/CatalogueFormat.h"

#include <QMap>
#include <QtTest>

#include <functional>

using namespace Qt::StringLiterals;
using namespace visivo::pointtable;

void TestPointTableDisplay::anAxisNamesTheUnitTheTableStatesForIt()
{
    // A Gadget snapshot's lengths, as the backend's component.units says them:
    // the label is the stored unit, never the Mpc it used to say for all.
    QCOMPARE(axisTitle(u"X"_s, u"kpc/h comoving"_s, u"Mpc"_s), u"X (kpc/h comoving)"_s);
    QCOMPARE(axisTitle(u"Z"_s, u"box units"_s, u"Mpc"_s), u"Z (box units)"_s);
}

void TestPointTableDisplay::aNoteAfterTheUnitIsLeftOffTheTitle()
{
    // RAMSES: the numbers run 0..1 over the box.
    QCOMPARE(shortUnit(u"box units (fraction of the box)"_s), u"box units"_s);
    QCOMPARE(axisTitle(u"X"_s, u"box units (fraction of the box)"_s, u"Mpc"_s),
             u"X (box units)"_s);
    // A unit that is only parenthesised is kept whole.
    QCOMPARE(shortUnit(u"(km/s)"_s), u"(km/s)"_s);
}

void TestPointTableDisplay::aTableThatStatesNothingKeepsMpcOnItsComputedPositions()
{
    // A VBT's header carries no unit; a sky catalogue's positions are computed in Mpc.
    QCOMPARE(axisTitle(u"Y"_s, QString(), u"Mpc"_s), u"Y (Mpc)"_s);
    QCOMPARE(axisTitle(u"Y"_s, u"  "_s, u"Mpc"_s), u"Y (Mpc)"_s);
}

void TestPointTableDisplay::aMappedColumnWithoutAUnitHasNoneToName()
{
    QCOMPARE(axisTitle(u"X"_s, QString(), QString()), u"X"_s);
}

void TestPointTableDisplay::aRamsesOutputIsNamedRamsesNotVbt()
{
    const QString ref = u"/sim/output_00185::ramses-family=dm"_s;
    QCOMPARE(visivo::particleFormatLabel(u"ramses"_s, ref), u"RAMSES"_s);
    QCOMPARE(visivo::particleFormatLabel(u"gadget"_s, u"/sim/snap_010.0::gadget-type=1"_s),
             u"GADGET"_s);
}

void TestPointTableDisplay::aVbtAndAnOlderBackendStayVbt()
{
    // Issue #553: a Tipsy family, the points of a VTK file and an importer XML
    // table are named for what they are.
    QCOMPARE(visivo::catalogueFormatForPath(u"/s/c.000128::tipsy-family=gas"_s), u"tipsy"_s);
    QCOMPARE(visivo::catalogueFormatForPath(u"/s/p.vtp::vtk-points=points"_s), u"vtk"_s);
    QCOMPARE(visivo::catalogueFormatForPath(u"/s/s.hecuba::hecuba-family=gas"_s), u"hecuba"_s);
    QCOMPARE(visivo::particleFormatLabel(u"hecuba"_s, u"/s/s.hecuba::hecuba-family=gas"_s),
             u"HECUBA"_s);
    QCOMPARE(visivo::catalogueFormatForPath(u"/s/r.xml::xml-species=gas"_s), u"xmltable"_s);
    QCOMPARE(visivo::particleFormatLabel(u"tipsy"_s, u"/s/c.000128::tipsy-family=gas"_s),
             u"TIPSY"_s);
    QCOMPARE(visivo::particleFormatLabel(u"vbt"_s, u"/sim/points.head"_s), u"VBT"_s);
    QCOMPARE(visivo::particleFormatLabel(QString(), u"/sim/anything.csv"_s), u"VBT"_s);
    // The file says VBT whatever the format reads.
    QCOMPARE(visivo::particleFormatLabel(u"csv"_s, u"/sim/points.bin"_s), u"VBT"_s);
}

namespace {
// The spreads of a table's columns by name; a column not listed has no value yet.
struct Spreads
{
    QMap<QString, Spread> by;
    QStringList names;
    Spread operator()(int i) const { return by.value(names.at(i), Spread::Unknown); }
};
}   // namespace

void TestPointTableDisplay::thePreferredColumnIsKeptWhenItVaries()
{
    const QStringList names{ u"id"_s, u"mass"_s, u"rho"_s };
    const Spreads s{ { { u"rho"_s, Spread::Varies }, { u"mass"_s, Spread::Constant } }, names };
    const ColourChoice c = chooseDefaultColour(names, { u"rho"_s, u"mass"_s }, s);
    QCOMPARE(c.index, 2);
    QVERIFY(!c.pending);
}

void TestPointTableDisplay::theFirstColumnIsKeptWhenNoneIsPreferred()
{
    // As before: a table's first column when nothing is preferred, even though
    // the rows loaded have no value for it yet.
    const QStringList names{ u"alpha"_s, u"beta"_s };
    const Spreads s{ {}, names };
    const ColourChoice c = chooseDefaultColour(names, { u"rho"_s }, s);
    QCOMPARE(c.index, 0);
    QVERIFY(!c.pending);
}

void TestPointTableDisplay::aConstantMassGivesWayToAColumnThatVaries()
{
    const QStringList names{ u"mass"_s, u"metallicity"_s, u"birth_time"_s };
    const Spreads s{ { { u"mass"_s, Spread::Constant }, { u"metallicity"_s, Spread::Constant },
                       { u"birth_time"_s, Spread::Varies } },
                     names };
    const ColourChoice c = chooseDefaultColour(names, { u"rho"_s, u"mass"_s }, s);
    QCOMPARE(c.index, 2);
}

void TestPointTableDisplay::noColumnIsChosenWhenEveryoneIsConstant()
{
    const QStringList names{ u"mass"_s, u"level"_s };
    const Spreads s{ { { u"mass"_s, Spread::Constant }, { u"level"_s, Spread::Constant } },
                     names };
    const ColourChoice c = chooseDefaultColour(names, { u"mass"_s }, s);
    QCOMPARE(c.index, -1);
    QVERIFY(!c.pending);
}

void TestPointTableDisplay::theChoiceWaitsForColumnsNotLoadedYet()
{
    // The first paint holds the positions and the one preferred column.
    const QStringList names{ u"mass"_s, u"metallicity"_s };
    const Spreads s{ { { u"mass"_s, Spread::Constant } }, names };
    const ColourChoice c = chooseDefaultColour(names, { u"mass"_s }, s);
    QCOMPARE(c.index, -1);
    QVERIFY(c.pending);
}

void TestPointTableDisplay::anIdentifierIsNeverTheDefault()
{
    const QStringList names{ u"mass"_s, u"id"_s, u"family"_s };
    const Spreads s{ { { u"mass"_s, Spread::Constant }, { u"id"_s, Spread::Varies },
                       { u"family"_s, Spread::Varies } },
                     names };
    const ColourChoice c = chooseDefaultColour(names, { u"mass"_s }, s);
    QCOMPARE(c.index, -1);
    QVERIFY(!c.pending);
}

void TestPointTableDisplay::aConstantColumnHasOneValueNotAMadeUpRange()
{
    // The mass of every dark-matter particle of output_00185.
    const ColourSpan span = colourSpan(4.07e-7, 4.07e-7);
    QVERIFY(span.constant.has_value());
    QCOMPARE(*span.constant, 4.07e-7);
    // A scale still exists around it, positive so a Log scale works, with the
    // value in the middle; not -0.5..+0.5.
    QVERIFY(span.lo < span.hi);
    QVERIFY(span.lo > 0.0);
    QVERIFY(qFuzzyCompare(0.5 * (span.lo + span.hi), 4.07e-7));
    QVERIFY(span.hi < 1e-6);
    // Zero has no relative range to make.
    const ColourSpan zero = colourSpan(0.0, 0.0);
    QVERIFY(zero.constant.has_value());
    QVERIFY(zero.lo < zero.hi);
}

void TestPointTableDisplay::aColumnThatVariesKeepsItsRange()
{
    const ColourSpan span = colourSpan(1.0, 3.0);
    QVERIFY(!span.constant.has_value());
    QCOMPARE(span.lo, 1.0);
    QCOMPARE(span.hi, 3.0);
}

void TestPointTableDisplay::aConstantBarIsOneValueAndItsOwnColour()
{
    QCOMPARE(constantBarTitle(QStringLiteral("mass")), QStringLiteral("mass (constant)"));
    // The value of a constant column sits in the middle of the span made
    // around it: the middle colour, linear; on a log scale it is further up.
    const ColourSpan span = colourSpan(4.07e-7, 4.07e-7);
    QVERIFY(qAbs(fractionAlong(4.07e-7, span.lo, span.hi, false) - 0.5) < 1e-9);
    const double onLog = fractionAlong(4.07e-7, span.lo, span.hi, true);
    QVERIFY(onLog > 0.5 && onLog < 1.0);
    // A value outside the range takes the end colour; a flat range, the middle.
    QCOMPARE(fractionAlong(9.0, 1.0, 2.0, false), 1.0);
    QCOMPARE(fractionAlong(0.0, 1.0, 2.0, false), 0.0);
    QCOMPARE(fractionAlong(1.0, 2.0, 2.0, false), 0.5);
    // What the backend reports for a constant column (lo == hi) goes through
    // the same rule as the rows loaded here.
    const ColourSpan reported = colourSpan(4.07169e-7, 4.07169e-7);
    QVERIFY(reported.constant.has_value());
    QVERIFY(reported.hi < 1e-6);
}

namespace {
RenderFacts facts(RenderChoice choice, bool backendRenders, bool isLocal, qint64 rows,
                  qint64 loaded)
{
    RenderFacts f;
    f.choice = choice;
    f.backendRenders = backendRenders;
    f.backendIsLocal = isLocal;
    f.tableRows = rows;
    f.loadedRows = loaded;
    return f;
}
}   // namespace

void TestPointTableDisplay::autoDrawsOnARemoteBackendWhileRowsAreMissing()
{
    QVERIFY(planRender(facts(RenderChoice::Auto, true, false, 2097152, 75000)).remote);
    // Every row loaded: nothing the backend would add.
    QVERIFY(!planRender(facts(RenderChoice::Auto, true, false, 75000, 75000)).remote);
    // A backend that cannot draw them.
    QVERIFY(!planRender(facts(RenderChoice::Auto, false, false, 2097152, 75000)).remote);
    QVERIFY(planRender(facts(RenderChoice::Remote, true, false, 1000, 1000)).remote);
}

void TestPointTableDisplay::autoAndRemoteNeverLeaveTheLocalBackend()
{
    for (const RenderChoice choice : { RenderChoice::Auto, RenderChoice::Remote })
        QVERIFY(!planRender(facts(choice, true, true, 2097152, 75000)).remote);
}

void TestPointTableDisplay::localIsNeverRemoteWhateverTheRows()
{
    // The RAMSES table of #570: Local only chooses where it is drawn.
    for (const bool isLocal : { false, true }) {
        const RenderPlan plan =
                planRender(facts(RenderChoice::Local, true, isLocal, 2097152, 75000));
        QVERIFY(!plan.remote);
        QVERIFY(plan.note.isEmpty());
    }
}

void TestPointTableDisplay::remoteSaysWhyWhenTheBackendCannotDrawIt()
{
    QVERIFY(planRender(facts(RenderChoice::Remote, false, false, 10, 10)).note.contains(u"EGL"_s));
    QVERIFY(planRender(facts(RenderChoice::Remote, true, true, 10, 10))
                    .note.contains(u"local backend"_s));
}

void TestPointTableDisplay::theLimitFollowsTheCellBudgetAndTheColumns()
{
    QCOMPARE(localRowLimit(12), qint64(4166666));
    QCOMPARE(localRowLimit(0), kLocalCellBudget);   // never divides by zero
    QVERIFY(fitsLocally(4166666, 12));
    QVERIFY(!fitsLocally(4166667, 12));
    QVERIFY(!fitsLocally(20000000, 12));
    QVERIFY(tooManyRowsTip(12).contains(u"limit ≈4M"_s));
    QVERIFY(tooManyRowsTip(12).contains(u"Remote rendering draws all rows"_s));
    QVERIFY(tooManyRowsTip(500).contains(u"≈100k"_s));
}

void TestPointTableDisplay::loadAllRowsIsOfferedOnlyForMissingRowsThatFit()
{
    // The window's rule, in its pieces: something to load, and it fits.
    const auto offered = [](qint64 loaded, qint64 total, qint64 columns) {
        return loaded < total && fitsLocally(total, columns);
    };
    QVERIFY(offered(75000, 2097152, 12));
    QVERIFY(!offered(2097152, 2097152, 12));   // all there already
    QVERIFY(!offered(75000, 100000000, 12));   // too many: Remote draws them
}

void TestPointTableDisplay::theConfirmationSaysRowsAndAboutHowMuchMemory()
{
    QLocale::setDefault(QLocale::English);
    QCOMPARE(loadAllQuestion(2097152, 12),
             u"Load all 2,097,152 rows into this window? About 7.4 GB of memory, more while "
             u"loading."_s);
    QVERIFY(loadAllQuestion(50000, 12).contains(u"About 176 MB"_s));
}

void TestPointTableDisplay::theBadgeNamesWhereAndHowManyRows()
{
    QLocale::setDefault(QLocale::English);
    QCOMPARE(renderBadgeText({ false, false, 75000, 2097152 }),
             u"Local · sample 75,000 of 2,097,152 rows"_s);
    QCOMPARE(renderBadgeText({ false, false, 2097152, 2097152 }),
             u"Local · all 2,097,152 rows"_s);
    QVERIFY(sampleBadgeTip().contains(u"Load all rows here"_s));
}

void TestPointTableDisplay::theBadgeSaysWhatTheBackendDrawsNotWhatItHolds()
{
    QLocale::setDefault(QLocale::English);
    // A remote view of a 224 M row snapshot: the session draws an even sample within
    // its budget, and the badge said "Remote · all 223,892,412 rows" (issue #723).
    QCOMPARE(renderBadgeText({ true, false, 100000, 223892412, 100000000 }),
             u"Remote · sample 100,000,000 of 223,892,412 rows"_s);
    // A table within the budget is drawn whole.
    QCOMPARE(renderBadgeText({ true, false, 75000, 2097152, 2097152 }),
             u"Remote · all 2,097,152 rows"_s);
    // Filters: drawn after them, so compared to the rows they leave.
    QCOMPARE(renderBadgeText({ true, false, 75000, 3000000, 3000000 }),
             u"Remote · all 3,000,000 rows"_s);
    // Before the backend has said, or from one that does not say: no count claimed.
    QCOMPARE(renderBadgeText({ true, false, 75000, 223892412, -1 }),
             u"Remote · 223,892,412 rows in the table"_s);
    QVERIFY(!renderBadgeText({ true, false, 75000, 223892412, -1 }).contains(u"all"_s));
    QVERIFY(remoteSampleBadgeTip(100000000, 223892412).contains(u"100,000,000"_s));
}

void TestPointTableDisplay::theBadgeDoesNotClaimASampleOfNothing()
{
    QLocale::setDefault(QLocale::English);
    // The first rows could not be read, and the backend view is not up yet: the badge
    // read "Local · sample 0 of 223,892,412 rows" on a remote backend (issue #723).
    const QString none = renderBadgeText({ false, false, 0, 223892412 });
    QVERIFY(!none.contains(u"sample"_s));
    QCOMPARE(none, u"Local · no rows loaded here (223,892,412 in the table)"_s);
    // While the backend makes its view the badge says where the points are going to be.
    QCOMPARE(renderBadgeText({ false, true, 0, 223892412 }),
             u"Remote · preparing the view of 223,892,412 rows…"_s);
    // An empty table is not a failure to load.
    QCOMPARE(renderBadgeText({ false, false, 0, 0 }), u"Local · all 0 rows"_s);
}

void TestPointTableDisplay::aColourBarNamesTheUnitTheTableStates()
{
    QCOMPARE(colourBarTitle(u"temperature"_s, u"K"_s), u"temperature (K)"_s);
    // A velocity that is not comoving: "physical" is a note on the convention.
    QCOMPARE(colourBarTitle(u"sound_speed"_s, u"km/s physical"_s), u"sound_speed (km/s)"_s);
    QCOMPARE(colourBarTitle(u"x"_s, u"kpc/h comoving"_s), u"x (kpc/h comoving)"_s);
    QCOMPARE(colourBarTitle(u"rho"_s, u"1e10 Msun/h / (kpc/h)^3"_s),
             u"rho (1e10 Msun/h / (kpc/h)^3)"_s);
}

void TestPointTableDisplay::aColourBarLeavesOutAUnitThatSaysNothing()
{
    QCOMPARE(colourBarTitle(u"mass"_s, QString()), u"mass"_s);
    QCOMPARE(colourBarTitle(u"metallicity"_s, u"dimensionless"_s), u"metallicity"_s);
    QCOMPARE(colourBarTitle(u"foo"_s, u"code units (physical conversion not declared)"_s),
             u"foo"_s);
}

void TestPointTableDisplay::aRayTracedViewColouredBySpeedNamesItAndItsVelocityColumns()
{
    // The colour the window sends for the derived speed: a ramp, and no column (#735).
    const QJsonObject request{
        { u"x"_s, u"X"_s },
        { u"colour"_s, QJsonObject{ { u"field"_s, QJsonValue::Null },
                                    { u"points"_s, QJsonArray{ QJsonArray{ 0, 1, 0, 0 } } },
                                    { u"min"_s, 0.0 },
                                    { u"max"_s, 300.0 } } } };
    const QJsonObject out = withSpeedColour(request, { u"VX"_s, u"VY"_s, u"VZ"_s });
    const QJsonObject colour = out.value(u"colour"_s).toObject();
    QCOMPARE(colour.value(u"field"_s).toString(), speedColourField());
    QCOMPARE(colour.value(u"max"_s).toDouble(), 300.0);   // the ramp and its range are kept
    QCOMPARE(out.value(u"velocity"_s).toArray(), (QJsonArray{ u"VX"_s, u"VY"_s, u"VZ"_s }));
    QCOMPARE(out.value(u"x"_s).toString(), u"X"_s);
}

void TestPointTableDisplay::aSpeedWithoutARampOrColumnsStaysAsItWas()
{
    const QJsonObject solid{ { u"colour"_s, QJsonObject{ { u"field"_s, QJsonValue::Null } } } };
    QCOMPARE(withSpeedColour(solid, { u"VX"_s, u"VY"_s, u"VZ"_s }), solid);   // morphology: solid
    const QJsonObject ramp{
        { u"colour"_s, QJsonObject{ { u"points"_s, QJsonArray{ QJsonArray{ 0, 1, 0, 0 } } } } } };
    QCOMPARE(withSpeedColour(ramp, { u"VX"_s, QString(), u"VZ"_s }), ramp);   // a column missing
    QCOMPARE(withSpeedColour(ramp, {}), ramp);
}

void TestPointTableDisplay::theSpeedBarNamesTheUnitOfItsVelocityColumns()
{
    const QJsonObject units{ { u"VX"_s, u"km/s physical"_s }, { u"VY"_s, u"km/s physical"_s },
                             { u"VZ"_s, u"km/s physical"_s }, { u"Temp"_s, u"K"_s } };
    const QStringList velocity{ u"VX"_s, u"VY"_s, u"VZ"_s };
    // The speed has no column of its own: it takes the unit of the velocity columns (#738).
    QCOMPARE(colourBarFieldTitle(speedColourField(), velocity, units), u"Speed |v| (km/s)"_s);
    // A comoving velocity says so, as the window's own bar does for any column.
    const QJsonObject comoving{ { u"VX"_s, u"km/s comoving"_s } };
    QCOMPARE(colourBarFieldTitle(speedColourField(), velocity, comoving),
             u"Speed |v| (km/s comoving)"_s);
    // A column keeps its own unit; a table with no velocity columns names the speed bare.
    QCOMPARE(colourBarFieldTitle(u"Temp"_s, velocity, units), u"Temp (K)"_s);
    QCOMPARE(colourBarFieldTitle(speedColourField(), {}, units), speedColourField());
    QCOMPARE(colourBarFieldTitle(speedColourField(), { QString(), u"VY"_s, u"VZ"_s }, units),
             speedColourField());
}
