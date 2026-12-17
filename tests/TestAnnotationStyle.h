#pragma once
// TestAnnotationStyle.h
// QTest class for the style of a text or arrow annotation (issue #949, gui/AnnotationStyle.h):
// the saved form and the defaults of an old file, what reaches the publication figure, and the
// click test of the image. No GUI.

#include <QObject>

class TestAnnotationStyle : public QObject
{
    Q_OBJECT

private slots:
    void theDistanceToAnnotationIsTheNearestOfTextAndShaft();
    void aNewArrowsHeadFollowsTheZoom();
    void aFileWithoutStyleLoadsAsTodaysLook();
    void aStyleSurvivesItsJson();
    void aMalformedStyleKeepsTheDefaults();
    void theDefaultsStandForTheWindowsOwnValues();
    void theFigureGetsOnlyWhatWasSet();
    void theFigureGetsTheWindowsSizeAtItsZoom();
    void theFigureCarriesColourSizeWeightHaloAndArrow();
    void aSolidShaftHasNoDashes();
    void aClickFindsTheTextOrTheShaft();
    void theSessionRowTakesTheAnnotationsColour();
    void editingANoteLeavesTheArrowFieldsOfTheLastStyle();
    void editingAnArrowSetsEveryField();
    void aNoteKeepsItsWordsWhenEmptied();
    void aDesktopNoteWithTheDefaultStyleGetsTheHalo();
    void aTextNotYetMeasuredIsStillClickableAcrossItsWidth();
};
