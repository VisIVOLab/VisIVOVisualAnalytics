#pragma once
// TestRegionModel.h
// QTest class for the per-window region list (issue #341): geometry, hit tests,
// handle drags, undo, the canonical JSON and the frame text of the properties
// editor. Header-only logic; no window.

#include <QObject>

class TestRegionModel : public QObject
{
    Q_OBJECT

private slots:
    void derivedRowsGoWithTheirRegion();
    void aLateSpectrumAnswerOfAnOlderAnalyseIsDropped();
    void containsFollowsTheBackendRules();
    void aBoxFromCornersHoldsTheSamePixelsAsBefore();
    void displayedBoundsAreTheVoxelsInside();
    void boundsCoverRotatedShapes();
    void hitTestPrefersSelectedHandlesThenTopmostBody();
    void hitSaysWhetherTheClickIsOnTheOutlineOrOnlyInside();
    void movingShiftsEveryPosition();
    void boxCornerDragKeepsTheOppositeCorner();
    void radiiAxesAndRotationFollowTheCursor();
    void polygonVertexDrag();
    void sizesNeverCollapse();
    void listAddsNamesAndSelects();
    void undoAndRedoRestoreTheList();
    void aDragIsOneUndoStep();
    void canonicalRoundTripEveryShape();
    void canonicalRejectsSkyAndDegenerateRegions();
    void sexagesimalFormatting();
    void coordinateParsing();
    void framesOfferedFollowTheWcs();
    void fieldsRoundTripThroughCanonical();
    void fieldsReportWhatIsWrong();
    void cubeSamplesFollowTheDisplaySampling();
    void addAllIsOneUndoStep();
    void newShapesRoundTripAndGeometry();
    void importKeepsEveryRegionAndSaysWhy();
    void planeAndRegionsShareOnePlacement();
    void momentPaneMatchesTheSlice();
    void croppedAndForeignMaps();
    void editsOnOnePaneShowOnTheOthers();
    void remotePlaneDrawingIsTheLocalOne();
    // Session Data (#388)
    void hiddenRegionsAreNotPickedOrDrawn();
    void visibilityRenameAndDeleteAreUndoable();
    void importsGroupByFile();
    void offProjectionIsNotAConversionFailure();
    void treeFollowsTheList();
    void aRowCarriesWhatWasMeasuredOnItsRegion();
    void aMovedRegionMarksItsMeasurementStale();
    void aPolygonIsStaleOnlyWhenItsPointsMove();
    void aLineGetsAndLosesVertices();
    void aPolylineIsDrawnAndNamedAsAPath();
    void theNearestVertexIsTheOneUnderTheClick();
    // Region style (#583)
    void styleWritesTheNamesDs9AndCrtfUse();
    void styleIsReadFromAFilesProperties();
    void theLabelIsShownOnlyWhenAsked();
    void aStyleChangeIsOneUndoStepAndKeepsTheOtherFields();
    void theDefaultStyleOfNewRegionsRoundTripsAndIsClamped();
    void dashesCutAnOutlineIntoPieces();
    // Vertex table (#883)
    void anAddedVertexSitsHalfwayAlongTheEdge();
    void aHandleIsAsFarAsTheKnobNotAtZero();
};
