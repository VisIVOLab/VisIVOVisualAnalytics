#pragma once
// TestCatalogueOverlays.h
// QTest class for CatalogueOverlayPolicy.h and VlkbBandColours.h - several catalogue
// overlays on one image (#889) and the colours of the VLKB bands (#887). Core-only.

#include <QObject>

class TestCatalogueOverlays : public QObject
{
    Q_OBJECT

private slots:
    void eachNewOverlayTakesTheFirstFreeColour();
    void theNthOverlayStillGetsAColourWhenThePaletteIsUsed();
    void aBandHasItsDefaultColourUntilChanged();
    void aChosenBandColourSurvivesAnotherSession();
    void aColourEqualToTheDefaultLeavesNothingBehind();
    void resetGivesBackTheDefaults();
    void unreadableSavedColoursAreIgnored();
    void twoFilesOfTheSameNameAreToldApartByTheirFolder();
    void bandColoursAreRoundedTheSameWhereverTheyAreUsed();
    void aFileFromTheBackendKeepsItsIdentityAcrossLoads();
    void theChosenSourceFollowsTheTableSelection();
};
