#pragma once
// TestBoxAxisTicks.h
// QTest class for the tick values and labels of the cube window's 3-D WCS axes
// (BoxAxisTicks.h): a sky axis that runs backwards, labels that stay distinct,
// the spectral axis in a readable unit, and the axis seen end-on left out.

#include <QObject>

class TestBoxAxisTicks : public QObject
{
    Q_OBJECT

private slots:
    void aDescendingRaAxisHasFiveTicksFromTheLeftEdge();
    void raTicksAtDec56SpanTheFieldNotTheLinearGuess();
    void everyRaLabelIsDistinctAndInRange();
    void aFieldAcrossRaZeroKeepsItsDirection();
    void aPointOffTheProjectionIsBlank();
    void aFrequencyInHzReadsInGhz();
    void spectralLabelsKeepAUsersOwnUnit();
    void aChannelAxisPrintsWholeNumbers();
    void aSingleChannelCubePrintsItsOneValueOnce();
    void theSharedCornerCarriesOneLabel();
    void everyRefreshAsksTheActorForARangeOfItsOwnWithFiveTicks();
    void theSpectralAxisIsEndOnLookingDownTheCube();
    void aRotatedViewBringsTheSpectralAxisBack();
};
