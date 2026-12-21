#pragma once
// TestCatalogueColumns.h
// QTest class for issue #950: the cross-match keeps the catalogue's own columns, the table
// leaves out empty Size/Angle columns and greys hidden sources, and hidden sources are left
// out of the drawn outlines. No window, no VTK.

#include <QObject>

class TestCatalogueColumns : public QObject
{
    Q_OBJECT

private slots:
    void crossmatchAnswerKeepsTheCataloguesColumnsInOrder();
    void crossmatchAnswerFromAnOlderBackendHasNoColumns();
    void crossmatchOverlayCarriesTheColumnsToTheEntries();
    void tableHasNoSizeAndAngleColumnsForAPointCatalogue();
    void tableKeepsSizeAndAngleWhenASourceHasASize();
    void tableCaptionsTheDrawnShapeAsShape();
    void tableShowsTheCataloguesColumnsAfterTheFixedOnes();
    void tableGreysTheHiddenSourcesAndSaysSo();
    void hiddenSourcesAreLeftOutOfTheOutlines();
    void aBandAndAHiddenSourceCombine();
    void hiddenSourcesSurviveTheSameCatalogueReadAgain();
    void overlayRowSaysHowManySourcesAreShown();
    void aGroupHeadStandsForItsBands();
    void twinsAreCarriedOneForOne();
    void bandsOfOneSourceCountAsOne();
    void theExportLeavesOutGeometryOfAPointCatalogue();
    void aSourceIsHiddenWhenAllItsBandsAre();
    void outlineAndLabelRulesSkipHiddenSourcesAsTheCubeUsesThem();
    void showOnlyHidesEverySourceButTheChosenOnes();
    void carryRulesKeepWhatWasHiddenWhenTheSameFileIsReadAgain();
    void layersRowSaysHowManySourcesAreShown();
    void aHiddenSourceHasNoRing();
    void cmdClickPicksSeveralOnlyWithoutAToolArmed();
    void tableFollowsShowOnlyAndShowAll();
    void tableTintsTheChosenSourcesRow();
    void clickRuleChoosesReplacesAddsAndClears();
};
