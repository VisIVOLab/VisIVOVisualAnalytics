#pragma once
// TestPlaneRayPick.h
// QTest class for the click on the cutting plane of a Remote 3-D view: the ray
// built from the backend's camera, the voxel of the plane it meets, and that it
// is the voxel the local picker reaches through the same camera. No window.

#include <QObject>

class TestPlaneRayPick : public QObject
{
    Q_OBJECT

private slots:
    void aClickOnThePlaneCentreOfThePictureFindsTheCentreVoxel();
    void everyVoxelIsFoundUnderItsOwnProjection();
    void theSameClickGivesTheSameVoxelAsTheLocalUnprojection();
    void aParallelCameraPicksTheSameWay();
    void aWidePictureUsesItsOwnAspect();
    void aPictureMovedUpByTheWindowCentreIsPickedWhereItIsDrawn();
    void theBackendsCameraJsonIsTakenAsIs();
    void aClickPastTheCubeIsOutsideAndABackFacingPlaneIsNoHit();
    void aDelayedAnswerIsUsedOnlyInTheViewItWasAskedFor();
    void theCameraIsAskedOnlyOnceTheViewHasBeenStill();
};
