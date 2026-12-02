#pragma once
// TestPvDisplay.h
// QTest class for the PV diagram's colour map and contours (issue #581): the
// gradient a registry colour map becomes, the stretch on it, the contour levels
// on the diagram's own noise and the lines placed on its axes. Header-only
// logic; no widget, no VTK.

#include <QObject>

class TestPvDisplay : public QObject
{
    Q_OBJECT

private slots:
    void gradientRunsFromTheFirstToTheLastColourOfTheTable();
    void gradientOfALinearStretchFollowsTheTable();
    void gradientStretchTakesTheColourAtTheExponent();
    void aTableWithNoColoursGivesNoGradient();
    void aBadExponentIsLinear();
    void cellsAreSpreadFromFirstToLastCentre();
    void noiseOfADiagramIgnoresTheEmission();
    void sigmaLevelsAreThreeFiveAndTenTimesTheNoise();
    void aRadioDiagramStartsWithTheNegativeSideToo();
    void linesOfOneStyleShareAPathWithGaps();
    void closedLinesAreClosedAgain();
    void dashedAndSolidLinesAreSeparatePaths();
    void linesAreMovedOntoTheAxes();
};
