#pragma once
// TestToolParams.h
// QTest class for the pure parts of the tool parameters that live in the
// Inspector (issue #685): the moment parameters and how they are remembered per
// cube (MomentParams.h), and the Channel Maps panel count (ChannelMapsLayout.h).

#include <QObject>

class TestToolParams : public QObject
{
    Q_OBJECT

private slots:
    void momentSaved_roundTrips();
    void momentSaved_neverKeepsTheOrder();
    void momentSaved_keepsTheThresholdInTheFilesUnit();
    void momentSaved_emptyMeansDefaultsAndFullCube();
    void momentSaved_clampsToTheCubeDepth();
    void momentSaved_invertedRangeMeansFullCube();
    void momentRange_validity();
    void momentThreshold_decimalsShowASmallSigma();

    void channelMaps_panelCountAndRows();

    void linewidthAxis_isClassifiedFromTheHeader();
    void linewidthProblem_checksRangeAndRestFrequency();
    void linewidthMethod_picksPathAndFrame();
    void linewidthRecipe_saysHowTheMapWasMade();
    void baselineRanges_parseOneBasedInclusive();
    void baselineRanges_rejectWhatCannotRun();
    void stackEntries_oneRowPerFileCurrentWins();
    void stackEntries_shapeDecidesWhoCanJoin();
    void stackReady_needsTwo();
    void stackAxis_theWindowsOwnAxisWhenItIsTheReference();
    void stackAxis_cubesOnDifferentAxesAreStackedInChannels();
    void stackAxis_theReferenceCubesAxisWhenItIsNotTheWindows();
    void stackAxis_aCubeWithNoAxisIsInChannelsButKeepsItsUnit();
    void stackAxis_anAxisOfAnotherLengthIsNotUsed();
    void stackOrder_theWindowsCubeGoesFirst();
    void stackCube_refusedWithTheReasonWhenTheShapesDiffer();
    void resultCube_recordKeepsTheFileAndSaysWorkspaceExports();
    void resultCube_labelsAreNumberedPerSource();
    void resultCube_equivalentRangesAreOneSelection();
    void resultCube_sameParametersSameKey();
    void resultCube_pickerNamesADerivedCubeLikeItsRow();
    void spectralTools_goWithTheSpectralAxis();
    void spectrumFits_isReadBackWithItsAxisAndUnits();
    void spectrumFits_aChannelAxisAndMismatchedArrays();
    void spectrumFits_savedFromASpectrumNotAProfile();
    void profileWording_neverSaysSpectrum();

    void provenanceWrap_breaksAfterSeparators();
    void provenanceWrap_breaksAWordWithNone();
    void provenanceWrap_escapesWithoutSplittingEntities();
    void provenanceValue_numbersAreCutToTenDigits();
    void provenanceValue_longTextGoesUnderItsLabel();
};
