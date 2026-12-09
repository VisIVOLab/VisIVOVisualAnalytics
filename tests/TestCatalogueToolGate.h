#pragma once
// TestCatalogueToolGate.h
// QTest class for CatalogueToolGate, the particle / catalogue window's tool
// table and gate (issue #684). Header-only pure logic; no GUI/VTK link.

#include <QObject>

class TestCatalogueToolGate : public QObject
{
    Q_OBJECT

private slots:
    void theTableListsEveryToolExactlyOnce();
    void theTableKeepsAGroupTogether();
    void theMovedLeftDockEntriesAreInTheTable();
    void subfindToolsAreOfferedInSubfindWindowsOnly();
    void theBlackHoleHistoryIsOfferedOnBlackHoleTablesOnly();
    void quantityToolsNeedATableOnTheBackend();
    void selectionDiagnosticsNeedACartesianTable();
    void unplacedSourcesFollowTheCount();
    void unplacedLabelCarriesTheCount();
    void treatAsParticlesFollowsTheReopenRoute();
    void theSimulationToolsStayClickableToSayWhy();
    void theDiagnosticsAreTheToolsWithAnInspectorBlock();
};
