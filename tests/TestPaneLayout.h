#pragma once
// TestPaneLayout.h
// QTest class for the pane layout rules shared by the cube and the particle window
// (PaneLayoutModel.h) and the particle panes' widget-free state (ParticlePaneState.h).

#include <QObject>

class TestPaneLayout : public QObject
{
    Q_OBJECT

private slots:
    void normalisedCount_acceptsOnlyOneTwoFour();
    void aMaximisedPaneReadsAsOne();
    void visibleSlots_perLayout();
    void visibleSlots_twoPanesStackedUseTheLeftColumn();
    void columns_leftHoldsSlotsZeroAndTwo();
    void growth_goesOneTwoFour();
    void linkChips_needTargetsAndTheMaster();
    void newPane_takesTheFirstFreeVisibleSlot();
    void newPane_growsWhenEverySlotIsTaken();
    void newPane_stackedPairGrowsIntoTheRightColumn();
    void newPane_refusedWhenFull();
    void computedMap_takesTheSlicePaneInTheDefaultLayout();
    void computedMap_prefersFreeThenMapThenSlice();
    void computedMap_activePaneFirstAmongEquals();
    void computedMap_asksForAPaneWhenNoneCanTakeIt();
    void histogram_readsTheActiveImagePane();
    void sliceRowClick_takesAMapPaneOnly();
    void survivor_activePaneMovesToSlotZero();
    void layoutSlots_visiblePanesStay();
    void stackedForWidth_followsTheWindowUntilTheGridIsLaidOut();
    void layoutSlots_fourToTwoSideBySideKeepsPaneBesideTheFirst();
    void layoutSlots_stackedPairWidenedMovesTheLowerPane();
    void layoutSlots_morePanesThanRoomStayHidden();
    void savedLayout_eachDatasetHasItsOwnGroup();
    void savedLayout_withoutADatasetIsNotSaved();
    void savedLayout_survivesOpeningAnotherFile();
    void rowFollow_movesOnlyWhenWhatThePaneShowsChanges();
    void rowFollow_takesTheHighlightBackEveryTimeTheViewChanges();

    void nextQuantity_prefersDensityThenTemperatureThenEntropy();
    void nextQuantity_skipsShownAndCoordinates();
    void nextQuantity_fallsBackToAnyColumn();
    void nextQuantity_noneLeft();
    void comparePreset_findsDensityTemperatureSoundSpeed();
    void comparePreset_greyWhenAnyOfTheThreeIsMissing();
    void comparePreset_needsRoomForTheMissingPanes();
    void objectMapsPreset_isDensityTemperatureEntropy();
    void mapKind_aDensityIsSummedAnythingElseAveraged();
    void mapSpecs_followThePanesInOrder();
    void objectMapCamera_centresOnTheTargetWithoutPerspective();
    void objectMapCamera_keepsWhatAPerspectiveViewShowedWithoutARadius();
    void objectMapCamera_keepsThePointOfViewWhenCameraIsDegenerate();
    void defaultMapDepth_isAsDeepAsTheMapIsWide();
    void objectMapsRequest_setsMapsCameraAndKeepsThePanesSettings();
    void objectMapsRequest_carriesTheWholeComponentAndTheFraming();
    void sizeDefaults_useTheSmoothingLengthsAndNameTheNeighbours();
    void kernelFields_areSentOnlyForAnSphMapAndSurviveTheSettings();
    void kpcPerUnit_readsTheComponentsPhysicalLengths();
    void objectFrame_usesTheCataloguesRadiusElseAPhysicalBox();
    void objectFrame_ofAGroupWithNoRadiusIsAMpcNotTheGroup();
    void objectCentre_askedInPhysicalKpcAndReadBack();
    void mapsFileBase_doesNotDoubleThePngSuffix();

    void grid_detachDockMaximiseState();
    void grid_detachRefusedWhileMaximised();
    void grid_dockIsIdempotent();
    void grid_invalidSlotsAreRefused();
    void grid_panesPopOutIndependently();
    void grid_rowPopsOutLikeAPane();
    void popOutSize_isNoNarrowerThanInTheGrid();

    void pauseStream_onlyAHiddenPaneOfAVisibleGrid();

    void session_roundTrips();
    void session_toleratesGarbage();
    void session_countCoversThePaneList();
    void session_hostGoesFirstWhateverItsSlot();
    void session_activeFollowsItsPaneInTheNewOrder();
    void session_noHostSlotKeepsSlotOrder();
    void session_keepsEachPanesSlotAndTheLayout();
    void session_withoutSlotsReadsAsNotKept();
    void restoredSlots_putEachPaneBack();
    void restoredSlots_followTheOrientationOfNow();
    void restoredSlots_unusableSessionKeepsCreationOrder();

    void filterTargets_linkedPanesOfTheSameTable();
    void filterTargets_anyLinkedPaneCanBeTheSource();
    void filterTargets_unlinkedSourceKeepsItsFiltersToItself();
    void filterTargets_unlinkedPaneIsNeverATarget();
    void filterTargets_pairWithOneUnlinkedPane();

    void paneRowLabels_aQuantityShownOnceKeepsItsName();
    void paneRowLabels_twoPanesOnTheSameQuantityAreToldApart();
    void comparisonHeadline_followsThePanesShown();
};
