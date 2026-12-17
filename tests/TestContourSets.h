#pragma once
// TestContourSets.h
// QTest class for the "Contours of" box of the image and cube windows (issues #578,
// #681): which
// layers and files it lists, which set a layer has, which sets go when a layer is
// removed, and where the box stands after it was rebuilt. Header-only logic; no
// window, no VTK.

#include <QObject>

class TestContourSets : public QObject
{
    Q_OBJECT

private slots:
    void everyLayerIsListedMasterFirstAsThisImage();
    void aLayerWithoutASetIsStillListed();
    void aLayerFindsItsSetByIdentityNotByRow();
    void filesFollowTheLayers();
    void aHiddenSetSaysSo();
    void theMasterSetIsItsOwn();
    void aRemovedLayerTakesItsSetOnly();
    void aFilesSetIsNeverStale();
    void aSetWhoseLayerIsGoneIsStale();
    void theBoxStaysOnWhatItStoodOn();
    void theBoxFallsBackToTheSelectedLayer();
    void rowsMovingKeepTheSetsWithTheirLayers();

    // The cube window (#681): the slice and the maps its panes show.
    void cubeListsTheSliceThenEveryMap();
    void cubeSliceIsListedOnlyWhenShownOrStarted();
    void cubeMapWithoutASetIsStillListed();
    void cubeChannelsPaneIsAMapLikeTheOthers();
    void cubeSetsAreFoundByProductId();
    void cubeHiddenAndOffScreenSetsSayso();
    void cubeRemovedMapTakesItsSetOnly();
    void cubeBoxStaysOnItsSourceThenOnThePreferredMap();

    // Maps added from other files as one more source of the cube's box (#584).
    void addedMapsAreListedAfterTheMapsWithTheirOwnKind();
    void addedMapSetsAreFoundByMapIdAndSayso();
    void addedMapIsNotAProductAndTheBoxFollowsIt();

    // The PV diagram as one more source of the cube's box (#581).
    void pvIsListedWhileShownAfterTheMaps();
    void pvWithASetStaysListedOffScreenAndHidden();
    void pvIsNotListedWhenGoneOrNeverStarted();
    void pvBoxStaysOnTheDiagramAndFollowsTheActivePane();
    void showContoursStartsTheSourceInUseBeforeTurningOff();
    void showContoursGoesOffOnlyWithItsLastSetAndNotOverASourceBeingSetUp();
};
