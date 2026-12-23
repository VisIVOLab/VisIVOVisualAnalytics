#pragma once
// TestCubeToolGate.h
// QTest class for CubeToolGate — the cube viewer's tool-availability table.
// Header-only pure logic; no GUI/VTK link.

#include <QObject>

class TestCubeToolGate : public QObject
{
    Q_OBJECT

private slots:
    void slice2dTools_followTheSliceViewBeingOnScreen();
    void view3dTools_followThe3dViewBeingOnScreen();
    void families_areIndependentNotExclusive();
    void slice2dTools_alsoOnAMomentPane();
    void regionTools_alsoOnAnySkyMap();
    void noViews_disablesBothFamilies();

    void exportRegion_followsRegionExistence();
    void regionList_selectionAndUndoGates();
    void sendSlice_followsAnOpenImageViewer();
    void linkViews_followsLinkTargets();
    void stateGates_ignoreTheLayout();

    void dataKind_spatialAxisTypes();
    void dataKind_hidesSpectralAndCelestialTools();
    void sliceAcrossXorY_disablesTheSliceFamily();

    void contours_followTheSliceOrAMapOnScreen();
    void isoLevels_needThe3dViewDrawnLocally();

    void reasons_sayWhereAToolActsAndWhatToDo();
    void toolRowText_checkableRowsShowTheirState();
    void toolRowText_onlyComputeToolsAreOneAtATime();
};
