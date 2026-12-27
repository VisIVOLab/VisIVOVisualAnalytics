#pragma once
// TestResultPlots.h
// QTest class for the pure rules behind the image window's result plots (#862): the tab titles
// of the result row, the horizontal axis of the row / column profile in sky coordinates, and
// the pixel histogram (binning, which marker a press takes, how far it can be dragged, on
// which side its label sits).

#include <QObject>

class TestResultPlots : public QObject
{
    Q_OBJECT

private slots:
    void title_isKeptWhenFree();
    void title_isNumberedWhenTaken();
    void title_emptyBecomesPlot();

    void offers_openPlotsAreNotOfferedAgain();
    void offers_severalAndGreyedStayListed();
    void offers_textCarriesTheReason();
    void arrangement_tokenRoundTrips();
    void arrangement_choiceWinsElseTheShapeDecides();
    void regionStatisticsKey_isOnePerRegion();

    void info_namesWhatTheSliceShows();
    void sample_smallRowIsTakenWhole();
    void sample_longRowKeepsBothEnds();
    void unwrap_acrossZeroIsContinuous();
    void unwrap_otherDirection();
    void centre_rowAcrossZeroReadsNegativeToPositive();
    void centre_rowAwayFromZeroIsUntouched();
    void turn_probeLongitudeJoinsTheRow();
    void interpolate_isLinearBetweenSamples();
    void interpolate_noSamplesNoKeys();
    void backwards_whenTheCoordinateFalls();
    void axis_alignedRowIsLongitude();
    void axis_alignedColumnIsLatitude();
    void axis_longitudeAcrossZeroIsContinuous();
    void axis_rotatedRowIsAnOffset();
    void axis_otherFrameRowIsAnOffset();
    void axis_rowOverThePoleIsAnOffsetAndMonotone();
    void axis_noExtentOrBadSkyIsPixels();
    void axis_offsetIsSignedBySideOfThePointer();
    void axis_offsetUnits();
    void separation_knownValues();
    void nearest_indexOfTheProbe();

    void bins_everyValueCountedOnce();
    void bins_outliersGoToTheEndBins();
    void bins_hugeOutlierDoesNotOverflow();
    void percentile_picksTheRank();
    void marker_nearestWithinReachIsPicked();
    void marker_nothingOutsideReach();
    void marker_markersOnEachOtherSplitByThePress();
    void drag_staysInsideTheData();
    void drag_neverCrossesTheOtherMarker();
    void drag_edgeMarkerMovesOnlyInward();
    void drag_ignoresNonFinite();
    void label_runsInwardFromBothEdges();
    void label_closeMarkersGetTwoRows();
    void label_text();
    void axis_titleNamesTheUnit();

    void binning_unclippedIsTheWholeData();
    void binning_clipKeepsBothMarkersOnThePlot();
    void binning_clipInsideTheRobustRangeIsUnchanged();
    void binning_neverBeyondTheData();
    void binning_defaultMarkersAtTheDataEndsDoNotCancelTheClip();

    void grid_fillsColumnByColumn();
    void grid_everyRowHasItsOwnCell();
    void grid_columnsKeepRowsWithinTheHeight();
    void grid_sectionsStandSideBySideWhenTheyFit();
    void grid_aTallerStripWhenTheLineIsTooWide();
    void grid_wrapsToLinesOnlyAsALastResort();
    void grid_askingForOneRowGivesTheFlattestLine();
    void grid_sentencesAreNotesNotRows();

    void resultKey_isPerProduct();
    void productTabKey_isPerKindAndProduct();
    void productTabKey_roundTripsAndIgnoresOtherKinds();
    void productTabKey_rerunFindsItsTabAndNoOtherKindDoes();
    void reopenStep_routesByWhatTheRowHolds();
    void powerSpectrumStem_isOnePerSource();
    void resultKey_replacementFindsTheSameKeyOnly();
    void resultTabTitle_isTheToolsTitle();
    void cubeOffers_listHistogramAndRegionStatistics();
    void staleRegionNote_saysWhatToDo();
    void staleChannelNote_namesBothChannelsAndWhatHappens();
};
