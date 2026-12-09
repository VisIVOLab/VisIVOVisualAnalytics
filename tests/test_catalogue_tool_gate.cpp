// test_catalogue_tool_gate.cpp
// Unit tests for CatalogueToolGate: which tools the particle / catalogue window
// lists, in which groups, and when each may run. The list used to be thirty
// menu->addAction() calls in the constructor, so the Inspector's Analysis tab
// could not follow it and two entries were repeated as left-dock buttons.

#include "TestCatalogueToolGate.h"
#include "CatalogueToolGate.h"

#include <QTest>

#include <set>

using namespace CatalogueToolGate;

void TestCatalogueToolGate::theTableListsEveryToolExactlyOnce()
{
    std::set<int> seen;
    for (const Entry &e : kTable)
        seen.insert(int(e.tool));
    // A duplicate would put a tool twice in the menu; a missing one would leave
    // it on neither surface.
    QCOMPARE(seen.size(), kTable.size());
    QCOMPARE(seen.size(), kToolCount);
    for (std::size_t i = 0; i < kToolCount; ++i)
        QVERIFY2(seen.count(int(i)) == 1, "a Tool is missing from kTable");
}

void TestCatalogueToolGate::theTableKeepsAGroupTogether()
{
    // The menu opens a submenu when the group changes: a group split in two would
    // make two submenus of the same name.
    QString current;
    std::set<QString> closed;
    for (const Entry &e : kTable) {
        const QString g = QString::fromUtf16(e.group);
        if (g != current) {
            QVERIFY2(closed.count(g) == 0, qPrintable(g + QStringLiteral(" appears in two runs")));
            if (!current.isEmpty())
                closed.insert(current);
            current = g;
        }
    }
}

void TestCatalogueToolGate::theMovedLeftDockEntriesAreInTheTable()
{
    // What left the left dock (the COSMOLOGY card's two buttons and "Add another
    // quantity") is reachable from the table.
    QCOMPARE(groupOf(Tool::CosmologyCalculator), QStringLiteral("Cosmology"));
    QCOMPARE(groupOf(Tool::UnplacedSources), QStringLiteral("Cosmology"));
    QCOMPARE(groupOf(Tool::AddQuantity), QStringLiteral("Quantities"));
    // The filters are a tool too: the Tools menu reveals them in the Inspector.
    QCOMPARE(groupOf(Tool::Filters), QStringLiteral("Selection"));
}

void TestCatalogueToolGate::subfindToolsAreOfferedInSubfindWindowsOnly()
{
    Inputs plain;
    Inputs subfind;
    subfind.subfind = true;
    for (Tool t : { Tool::ObjectProfiles, Tool::ObjectStarFormation, Tool::ObjectProperties }) {
        QVERIFY(!decide(t, plain).visible);
        QVERIFY(decide(t, subfind).visible);
        // Offered means usable: no further state greys them (they say why on click).
        QVERIFY(decide(t, subfind).enabled);
    }
    // The others are listed in every window.
    QVERIFY(decide(Tool::CosmologyCalculator, plain).visible);
    QVERIFY(decide(Tool::Filters, plain).visible);
}

void TestCatalogueToolGate::theBlackHoleHistoryIsOfferedOnBlackHoleTablesOnly()
{
    Inputs gas;
    gas.pointTable = true;
    gas.datasetOpen = true;
    QVERIFY(!decide(Tool::BlackHoleHistory, gas).visible);
    Inputs holes = gas;
    holes.blackHoleTable = true;
    QVERIFY(decide(Tool::BlackHoleHistory, holes).visible);
    // Clickable without a pick: the window lists the black holes of the logs.
    QVERIFY(decide(Tool::BlackHoleHistory, holes).enabled);
    QCOMPARE(groupOf(Tool::BlackHoleHistory), QStringLiteral("Black holes"));
}

void TestCatalogueToolGate::quantityToolsNeedATableOnTheBackend()
{
    Inputs in;
    QVERIFY(!decide(Tool::AddQuantity, in).enabled);
    in.pointTable = true;
    QVERIFY(!decide(Tool::AddQuantity, in).enabled);   // no dataset yet
    in.datasetOpen = true;
    QVERIFY(decide(Tool::AddQuantity, in).enabled);

    // The presets and the restore also need what the pane presets decided.
    QVERIFY(!decide(Tool::CompareQuantities, in).enabled);
    QVERIFY(!decide(Tool::ObjectMaps, in).enabled);
    QVERIFY(!decide(Tool::RestoreComparison, in).enabled);
    in.compareQuantitiesReady = true;
    in.objectMapsReady = true;
    in.comparisonToRestore = true;
    QVERIFY(decide(Tool::CompareQuantities, in).enabled);
    QVERIFY(decide(Tool::ObjectMaps, in).enabled);
    QVERIFY(decide(Tool::RestoreComparison, in).enabled);

    // A catalogue of objects has no quantity to add, whatever the presets say.
    in.pointTable = false;
    QVERIFY(!decide(Tool::AddQuantity, in).enabled);
    QVERIFY(!decide(Tool::CompareQuantities, in).enabled);
}

void TestCatalogueToolGate::selectionDiagnosticsNeedACartesianTable()
{
    Inputs in;
    in.datasetOpen = true;
    QVERIFY(!decide(Tool::SelectionDiagnostics, in).enabled);
    in.cartesian = true;
    QVERIFY(decide(Tool::SelectionDiagnostics, in).enabled);
    in.datasetOpen = false;
    QVERIFY(!decide(Tool::SelectionDiagnostics, in).enabled);
}

void TestCatalogueToolGate::unplacedSourcesFollowTheCount()
{
    Inputs in;
    QVERIFY(!decide(Tool::UnplacedSources, in).enabled);
    in.unplacedCount = 3;
    QVERIFY(decide(Tool::UnplacedSources, in).enabled);
    // Still listed when there are none: it appears with its reason, not out of nowhere.
    in.unplacedCount = 0;
    QVERIFY(decide(Tool::UnplacedSources, in).visible);
}

void TestCatalogueToolGate::unplacedLabelCarriesTheCount()
{
    QCOMPARE(unplacedLabel(0), QStringLiteral("Unplaced Sources…"));
    QVERIFY(unplacedLabel(12).contains(QLatin1String("12")));
    QVERIFY(unplacedLabel(12).endsWith(QChar(0x2026)));
}

void TestCatalogueToolGate::treatAsParticlesFollowsTheReopenRoute()
{
    Inputs in;
    QVERIFY(!decide(Tool::TreatAsParticles, in).enabled);
    in.particleChoiceReady = true;
    QVERIFY(decide(Tool::TreatAsParticles, in).enabled);
}

void TestCatalogueToolGate::theSimulationToolsStayClickableToSayWhy()
{
    // Whatever the data, these four are never greyed: a native macOS menu shows
    // no tooltip for a greyed entry, so the click explains.
    const Inputs none;
    for (Tool t : { Tool::PhaseDiagram, Tool::SmoothedSlice, Tool::VelocityField,
                    Tool::CopyRegion }) {
        const Decision d = decide(t, none);
        QVERIFY(d.visible);
        QVERIFY(d.enabled);
    }
}

void TestCatalogueToolGate::theDiagnosticsAreTheToolsWithAnInspectorBlock()
{
    // The four diagnostics and the two smoothing tools keep their parameters in the Inspector's
    // Parameters tab (#685, #818);
    // the window makes their actions checkable from this. A tool added to the table is a
    // command until it is listed here.
    QStringList withBlock;
    for (const CatalogueToolGate::Entry &e : CatalogueToolGate::kTable)
        if (CatalogueToolGate::hasParameterBlock(e.tool))
            withBlock << QString::number(static_cast<int>(e.tool));
    const QStringList expected = {
        QString::number(static_cast<int>(Tool::SelectionDiagnostics)),
        QString::number(static_cast<int>(Tool::PhaseDiagram)),
        QString::number(static_cast<int>(Tool::ObjectProfiles)),
        QString::number(static_cast<int>(Tool::ObjectStarFormation)),
        QString::number(static_cast<int>(Tool::SmoothedSlice)),
        QString::number(static_cast<int>(Tool::VelocityField)),
    };
    QCOMPARE(withBlock.size(), expected.size());
    for (const QString &tool : expected)
        QVERIFY(withBlock.contains(tool));
    // Not the tools that stay dialogs of several steps or open a view of their own.
    QVERIFY(!CatalogueToolGate::hasParameterBlock(Tool::CopyRegion));
    QVERIFY(!CatalogueToolGate::hasParameterBlock(Tool::ObjectProperties));
}
