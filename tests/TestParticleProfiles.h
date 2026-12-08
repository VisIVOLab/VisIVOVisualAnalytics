#ifndef TestParticleProfiles_h
#define TestParticleProfiles_h

// TestParticleProfiles.h
// The radial profile and phase diagram requests and answers (issue #426):
// app/ParticleProfiles.h, and BackendClient following their tasks against a
// mock backend.

#include <QObject>

class TestParticleProfiles : public QObject
{
    Q_OBJECT

private slots:
    void theProfileBodyCarriesTheCentreAndOnlyTheRangesGiven();
    void thePhaseBodySendsACentreOnlyForRadialAxes();
    void theRadialMachNumberNeedsACentreAndASoundSpeedColumn();
    void aProfileAnswerIsParsedWithEmptyShellsAsNaN();
    void aProfileWithShellsOfDifferentLengthsIsRefused();
    void aPhaseAnswerIsParsedAndItsTotalsClose();
    void theCsvFilesCarryTheirProvenance();
    void theProfileRunsAsATask();
    void thePhaseDiagramRunsAsATaskAndCancels();
    void anOlderBackendIsToldToUpdate();
    void theGeometryGoesInTheBodyWithItsSlab();
    void cylindricalAndAxialAnswersAreParsed();
    void theTotalsRunAsATaskWithReasonsForMissingValues();
    void theGasPresetRequestIsTheOneThePhaseRouteDocuments();
    void aSaveAsksAgainForOnlyTheFileItNeeds();
    void aDownloadNeverReplacesAFileUnlessItCompletes();
    void aPhaseAnswerCarriesContoursUnitsAndExports();
    void theGasPresetIsOfferedForGasOnly();
    void theGroupsPhaseDiagramNeedsTheStoredTemperatureBlock();
    void aNamedObjectDefinitionLeavesTheChoicesToTheBackend();
    void aContourOutlinesTheBinsAtOrAboveItsLevel();
    void aSmoothedSliceRunsAsATaskAndNamesItsFile();
    void aSmoothedCubeIsPlannedAndAnOlderBackendIsToldToUpdate();
    // A simulation still running (issue #601)
    void aSeriesPollAsksForTheStateOfTheNewestOutputs();
    void aSnapshotBeingWrittenIsAnsweredAsASentenceNotAsJson();
    void aRerunKeepsTheRequestOnAnotherDataset();
    void aSubFindCentreIsNotCarriedToAnotherOutput();
    void thePointFieldsFollowTheCentreChoice();
    void aShrinkingSphereCanStartNearAKnownPlace();
    void aSnapshotCropRunsAsATaskAndBringsItsPlanAndFile();
    void aCropTooLargeKeepsItsPlanAndIsWorded();
    // Object profiles and star formation (issue #597)
    void aProfileCarriesItsRadiusUnitAndParsesTheRadiusAxis();
    void theRadiusUnitsAreGreyedWithTheirReason();
    void theStarFormationRunsAsATaskAndItsAnswerIsParsed();
    void aStarFormationAnswerWithBinsOfDifferentLengthsIsRefused();
    void theStarFormationCsvIsTheBackendsLayout();
    void theStarFormationNeedsTheGasOrTheStarsOfAGadgetSnapshot();
    void aStarFormationRequestIsRefusedBeforeItGoesOut();
    void theGasOfACatalogueIsToldByWhereItsFilesLie();
    // Per-object properties (issue #596)
    void objectPropertiesRunAsATaskAndTheAnswerIsParsed();
    void theObjectTableMapsToTheCatalogueRowsAndBack();
    void anObjectAnswerWithColumnsOfDifferentLengthsIsRefused();
    void aBlackHoleIdIsReadAsAnIntegerNotThroughADouble();
    void theObjectRequestHasTheDefinitionsInItsBody();
    void theObjectDefaultsFollowTheCatalogueAndTheSnapshot();
    void anObjectRequestIsRefusedBeforeItGoesOut();
    void theObservedRelationsAreDrawnAsPublished();
    void theObjectScatterDropsWhatCannotBeDrawn();
    void theObjectRowFilterAndTheClickPickTheirRows();
    void theDensityIsPhysicalOnlyWithARadiusInKpc();
    void aResultIsLabelledOnlyByTheObjectOfItsOwnRun();
    // Black-hole histories from the run's logs (issue #708)
    void theBlackHoleListIsParsedWithItsMergersAndUnits();
    void theAxesFollowWhatTheRunCanSay();
    void theBlackHoleIndexRunsAsATaskAndTheSeriesIsAsked();
    void aBlackHoleSeriesIsParsedAndWrittenAsCsv();
    // Run logs (issue #595)
    void aRunLogIsReadAfterTheOffsetTheLastAnswerGave();
    void anOlderBackendIsToldToUpdateItsRunLogRoute();
    void theLogsFolderIsRememberedPerRun();
    void anOlderBackendIsToldToUpdateForTheBlackHoleRoutes();
    void anObjectOfAnotherSnapshotIsNeverACentre();
};

#endif
