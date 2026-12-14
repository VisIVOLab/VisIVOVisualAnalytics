#pragma once
// TestBrightnessUnitPrefs.h
// QTest class for the brightness unit shown in a window (issue #582): the choice
// remembered per file, and the scaling of the image routes' pixels. No widgets.

#include <QObject>

class TestBrightnessUnitPrefs : public QObject
{
    Q_OBJECT

private slots:
    void theKeyIsStableAndHoldsNoPath();
    void aChoiceIsRememberedPerFile();
    void theSamePathOnAnotherBackendIsAnotherFile();
    void theFilesOwnUnitForgetsTheChoice();
    void aChoiceIsRestoredOnlyForTheUnitItWasMadeFor();
    void aChoiceIsRestoredOnlyWhenTheBackendStillOffersIt();

    void pixelsFollowTheScaleAndBlanksStayBlank();
    void theFilesOwnScaleTouchesNothing();
    void oneRoundingInDoubleForAnExtremeScale();
    void theDisplayUnitLabelFollowsTheDataset();
    void imageQualityBrightnessesFollowTheScale();

    // A layer has its own unit (#882).
    void aLayerIsRescaledByTheRatioOfItsScales();
    void aLayerBufferIsScaledInPlaceAndBlanksStayBlank();
    void onlyAFileWithAUnitIsConvertedAsALayer();
    void aLayerIsNamedInItsChoiceElseItsFilesUnit();
    void aLayerMadeTheBaseOpensInTheUnitItWasShownIn();
    void aLayerThatWouldOverflowIsRefused();
    void aChainOfUnitsReturnsTheFilesValuesExactly();
};
