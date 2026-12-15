#pragma once
// TestImagePanels.h
// QTest class for ImagePanels.h: where the panels of the image viewer sit and
// which layer each shows (issue #48). Core-only; no widget.

#include <QObject>

class TestImagePanels : public QObject
{
    Q_OBJECT

private slots:
    void layout_countsRowsAndColumns();
    void cells_tileTheWindowWithNothingLeftOver();
    void cells_areNumberedFromTheTopLeft();
    void viewport_gapOnlyOnSharedEdges();
    void viewport_noGapForASinglePanelOrAnEmptyWindow();
    void panelAt_everyPointHasOnePanel();
    void panelAt_outsideTheWindowIsNone();
    void panelAt_matchesTheCellItIsIn();
    void fitted_newPanelsTakeTheFirstUnshownLayers();
    void fitted_keepsWhatAPanelShowed();
    void fitted_dropsLayersThatAreGone();
    void fitted_moreLayersThanPanelsLeavesTheRestOff();
    void withPanel_aLayerIsOnOnePanelAtATime();
    void withPanel_emptyingAPanel();
    void insert_shiftsRowsAndFillsAnEmptyPanel();
    void insert_withNoEmptyPanelOnlyShifts();
    void removal_shiftsRowsAndRefillsThePanel();
    void removal_lastLayerLeavesThePanelEmpty();
    void move_panelsFollowTheirLayers();
    void shownRows_flagsTheLayersOnScreen();
    void layoutFor_followsTheToolbarChoice();
    void slots_followTheCubeAndParticleGrid();
    void slots_panelAndSlotAreInverse();
    void toPixels_sharedEdgesShareAPixel();
    void chrome_headerBodyAndPlotAreNested();
    void chrome_gutterNeverTakesMoreThanTheBody();
    void chrome_theBlockIsCentredInTheFrame();
    void chrome_theBarIsLevelWithThePictureNotThePanel();
    void chrome_aVeryWideLevelBarKeepsAReadableLength();
    void frameOf_maximisedFillsTheWindow();
    void panelShown_onlyTheMaximisedOne();
    void zoomOut_keepsWhatTheSingleViewShowedWhole();
    void sliceDepth_isBehindTheOverlays();
    void aRotatedLayerIsToldFromAnUpright();
};
