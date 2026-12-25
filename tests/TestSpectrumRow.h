#pragma once
// TestSpectrumRow.h
// QTest class for the cube window's spectrum row (#843): its height rule and the share the user
// leaves it at, how its curves are grouped into plots (Layered, Tabs, and the units that are
// never drawn on one axis), which curve of a plot the controls act on, and the saved token.

#include <QObject>

class TestSpectrumRow : public QObject
{
    Q_OBJECT

private slots:
    void height_startsAtAQuarterOfTheGrid();
    void height_neverBelowTheFloorNorAboveTheCeiling();
    void height_aTallerFloorIsKept();
    void height_aVeryShortGridKeepsItsPanes();
    void height_noGridNoHeight();
    void height_dragRemembersTheShare();
    void height_aBadShareFallsBackToTheDefault();
    void height_theCeilingHeldDuringADragIsTheCeilingHeightOfTheGrid();
    void unit_readsTheLastParentheses();
    void unit_keepsTheCaseOfSiPrefixes();
    void groups_layeredPutsSameUnitCurvesInOnePlot();
    void groups_layeredNeverMixesUnits();
    void groups_layeredNeverMixesSpectralAxes();
    void groups_tabsGivesEveryCurveItsOwnPlot();
    void groups_noCurvesNoPlots();
    void groups_tabbedByUnitsOnlyInLayered();
    void groups_twoSpectraOfOneUnitShareOnePlotNotTwoTabs();
    void groups_mixedUnitsNeverStackInLayered();
    void tabTitle_tabsNameEachSpectrum();
    void tabTitle_layeredNamesTheUnitWhenTheUnitsSplitThePlots();
    void tabTitle_aLonePlotIsNamedByItsSpectraNotAUnit();
    void tabTitle_aUnitOnTwoAxesNamesTheAxisToo();
    void tabTitle_theLivePreviewNamesItsTab();
    void primary_theLivePreviewElseTheFirst();
    void groupOf_findsThePlotOfACurve();
    void regroup_onlyWhenTheCubeAxisChanged();
    void colours_areDistinctAndCycle();
    void state_roundTrips();
    void state_aLayoutSavedBeforeTheRowReadsClosed();
    void state_aGarbledTokenReadsAsTheDefault();
    void state_theDefaultIsNotWritten();
    void mode_tokens();
    void curveKeys_anEmptyTitleIsTheCubesOwnAxis();
    void curveKeys_theRecordedUnitWinsOverTheTitle();
    void layout_sameCurvesOnAnotherAxisAreNotTheSamePlot();
    void layout_theLiveCurveBecomingPrimaryChangesTheLayout();
    void layout_theOrderOfTheOverlaysDoesNotMatter();
    void layout_aFrequencySwitchKeepsTheCursorOnTheLiveCurve();
    void plotHeight_aLonePlotKeepsItsCurve();
    void rowFloor_countsEverythingAroundTheFirstPlot();
    void yTicks_followTheHeightOfTheAxis();
    void legend_besideAShortPlotWithHysteresis();
    void fit_totalColourIsNoKeptSpectrumsColour();
    void yTitle_stackedPlotsShowTheUnitOnly();
    void channels_aCutStartsAtItsOriginAndStepsBySpacing();
    void channels_theWholeCubeIsTheIndex();
    void pick_theNearestKeyIsTheChannel();
    void pick_aDescendingAxisPicksToo();
    void pick_nothingToPickFrom();
    void probeText_liveHeldAndKept();
    void probeText_heldNeverSaysPinned();
    void keepHint_onlyForOneLiveCurve();
    void keepChoice_probeOnly();
    void keepChoice_regionOnlyKeepsTheRegionNotAnOldProbe();
    void keepChoice_keptOnlyOffersNothing();
    void keepChoice_aKeptCurveIsNotOfferedTwice();
    void sameCurve_blanksAndRoundingStillMatch();
    void keepChoice_aKeptRegionSpectrumIsNotOfferedTwice();
    void keepChoice_bothFollowTheSelectedPlot();
    void saveWording_aSpectrumIsSavedAsASpectrum();
    void stats_carryTheUnitOfTheValueAxis();
    void stats_noUnitWhenTheAxisNamesNone();
    void stats_theIntegralIsInValueTimesAxisUnit();
    void stats_followShowAs();
    void stats_numbersOfAKnownSpectrum();
    void stats_aLineBreaksOnlyBetweenStatistics();
    void stats_allNaNIsSaidSo();
    void retitle_replacesOnlyTheUnit();
    void rescale_aKeptCurveInTheOldUnitFollowsShowAs();
    void rescale_aRegionCurveWithARecordedUnitFollows();
    void rescale_aCurveInAnotherUnitIsLeftAlone();
    void rescale_theLiveProbeIsNotDoneTwice();
    void focus_followsTheSpectrumWhenATabBeforeItCloses();
    void focus_aClosedFocusedTabGivesWayToItsNeighbour();
    void tabTitles_changeOnlyWhenALabelOrUnitDoes();
};
