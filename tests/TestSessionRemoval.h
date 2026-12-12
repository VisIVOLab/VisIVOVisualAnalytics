#pragma once
// TestSessionRemoval.h
// QTest class for SessionRemoval.h — what removing products from Session Data
// covers, asks and deletes (issue #580). Core-only; no widget.

#include <QObject>

class TestSessionRemoval : public QObject
{
    Q_OBJECT

private slots:
    void savedPermanently_onlyAWorkspaceExportCounts();
    void rowOfIdentity_followsTheLayerNotTheRow();
    void aQueuedRemoval_isLookedUpAgainWhenItRuns();
    void plan_dropsUnknownAndRepeatedIds();
    void plan_aRunningOrLiveProductStays();
    void plan_aToolThatNamesItselfRunningInItsParametersStays();
    void plan_theWindowCanRefuseAProduct();
    void plan_listsWhatWasMadeFromTheProductsThatGo();
    void plan_aDependantAskedForIsNotListedTwice();
    void plan_aDependantThatCannotGoIsLeftOut();
    void settle_whatWasShownGoesWhenNothingChanged();
    void settle_aProductThatBecameBusyOrWasReplacedStays();
    void settle_aProductNotShownStays();
    void settle_aRewrittenOrReRegisteredProductStays();
    void settle_aNewDependantIsAskedAboutOrLeftAlone();
    void confirmation_onlyWhenSomethingWouldBeLost();
    void confirmationText_namesTheProductsAndWhatWasMadeFromThem();
    void layerRowState_followsTheLayersBelowTheRemovedOne();
    void replacementMaster_theNextUsableLayerThenTheNearestBefore();
    void rebuildPlan_countsWhatIsAddedAgainAndNotACopyOfTheNewBase();
    void rebuildPlan_carriesTheDisplayOfEachLayerAndOfTheNewBase();
    void rebuildPlan_aCubeLayerComesBackAsALayerNeverAsTheBase();
    void handover_closesTheSourceOnlyWhenEverythingMoved();
    void temporaryFile_onlyATemporaryOneUnderTheTempRoot();
};
