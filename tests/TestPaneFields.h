#pragma once
// TestPaneFields.h
// QTest class for Add Field on a pane that shows another variable of a simulation output (#825):
// which pane Add Field goes to, what a pane's list may offer, which variables the lists keep
// read, and the layout tokens (PaneFields.h).

#include <QObject>

class TestPaneFields : public QObject
{
    Q_OBJECT

private slots:
    void target_theActivePaneWhenItShowsAVariable();
    void target_theWindowsOwnViewOtherwise();
    void target_noPaneAtAll();
    void normalised_neverThePanesOwnVariableNorTwice();
    void limit_thePanesVariableCountsTowardsIt();
    void offered_notTheOwnFieldNorWhatIsThereAlready();
    void offered_aPlainCubeOffersNone();
    void whyNone_saysTheLimitOrTheEmptyList();
    void needed_onlyVisiblePanesThatShowAVariable();
    void needed_twoPanesOnOneVariableAreOneRead();
    void needed_fourToOneFreesWhatTheHiddenPanesDrew();
    void reconcile_aFieldOnlyAPaneDrawsIsReadOnceAndLetGo();
    void reconcile_theCombinedViewKeepsItsOwn();
    void tokens_roundTrip();
    void tokens_anAwkwardNameCannotSplitTheToken();
    void tokens_aSaveBeforeTheListIsKnownKeepsTheNames();
    void tokens_anotherRunsNamesAreLeftOut();
    void tokens_theNextOutputGetsTheSameLists();
    void tokens_aVariablePickedAsTheBaseLeavesTheList();
    void layout_anotherLayoutReplacesTheListsNotAddsToThem();
    void layout_keptAndRestoredFieldsTakeTheLayoutsOrder();
    void looks_roundTripKeepsMapScaleGammaAndOpacity();
    void looks_anAwkwardNameOrMapCannotSplitTheToken();
    void looks_anOlderLayoutHasNoLooksAndStillReads();
    void looks_aDamagedTokenKeepsWhatReads();
    void looks_aReorderKeepsEachFieldsOwnMap();
    void looks_anUnknownMapFallsBackToTheDefault();
    void looks_scaleNamesCoverEveryStretch();
    void mainView_looksRoundTripSliceAndFieldsInOrder();
    void mainView_aSliceLookAloneSavesNoFields();
    void mainView_anOlderLayoutRestoresWithDefaults();
    void mainView_aFieldCannotTakeTheSlicesEntry();
    void mainView_reorderKeepsEachFieldsLook();
    void mainView_aNameTheRunLacksIsLeftOutAndTheLimitHolds();
    void mainView_aSaveBeforeTheListIsKnownKeepsWhatWasRestored();
};
