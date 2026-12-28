#pragma once
// TestDefaultMask.h
// QTest class for the default line mask of a spectral-line cube (#755): the
// answer's parsing (preview and render session), the choice of view when the
// switch changes, and drawing the volume through the mask on any grid.
// Header-only logic and BackendClient's parser; no window.

#include <QObject>

class TestDefaultMask : public QObject
{
    Q_OBJECT

private slots:
    void theMasksNumbersAreRead();
    void noMaskWhereTheAnswerHasNone();
    void aSessionAnswerCarriesTheMask();
    void theStartViewIsTheMasksAndTheSwitchGoesBackToThePlainOne();
    void aTypedThresholdOrRangeSurvivesTheSwitch();
    void aPlainViewWithoutItsOwnRangeGoesBackToTheDataRange();
    void aMaskOnTheViewsOwnGridMapsToItself();
    void aFullResolutionCubeRepeatsEachMaskVoxel();
    void aBlockMeanPreviewMapsEachCubeVoxelToItsBlock();
    void aRegionMapsFromItsOwnOrigin();
    void aGridPastTheMasksLastSampleIsClamped();
    void voxelsOutsideTheMaskTakeTheInvisibleValue();
    void theShareThroughTheMaskCountsOnlyTheVoxelsDrawn();
    void aSampledShareVisitsEveryColumn();
    void aRefinedBlockKeepsTheVoxelsThePreviewKeeps();
    void aMaskSwitchReplaysTheRequestOnItsWayFirst();
    void aSessionIsToldTheSwitchOnceItsMaskIsKnown();
    void aMaskStartBelowMinIsNotWarnedAbout();
    void theExcludedValueIsNeutralInEveryBlendMode();
    void aMinimumIntensityRayIgnoresTheExcludedVoxels();
    void theBlendModeChoosesHowTheVolumeReadsBetweenVoxels();
    void aLinearSampleOnTheEdgeIsTheMinIpRim();
    void theLargestFiniteValueSkipsBlanks();
    void backInLocalAnUntypedPlainViewTakesTheMasksOne();
    void aPreviewAnswerCarriesTheDecodedMask();
    void aMaskThatDoesNotFitLeavesThePlainPreview();
    void throughTheMaskTheRampStartsFromTheFloor();
    void theFloorNeverReachesTheMinimumWhereTheExcludedVoxelsSit();
    void theFloorIsTheBackendsFloor();
    void aThresholdThatIsNotTheMasksStartIsPutBack();
    void aUnitChangeRescalesTheMasksNumbers();
    void aMasksRangeThatComesAgainReplacesTheLastOne();
    void aPreviewInAnotherUnitTakesNoRangeOfItsOwn();
    void aNewStretchOrMapKeepsTheRangeOnTheView();
    void anEditorApplyWithoutMinOrMaxLeavesTheRangeAsItWas();
    void anApplyWithoutARangeEditKeepsTheViewsRangeInEveryScale();
    void theEditorsLogFloorIsNotTheViewsMin();
    void aSessionsRangeReplacesTheLocalDefaultButNotATypedOne();
    void theIsosurfaceRequestCarriesTheMaskAndItsGrid();
    void aViewsCubeIsMaskedThroughThePreviewsGrid();
};
