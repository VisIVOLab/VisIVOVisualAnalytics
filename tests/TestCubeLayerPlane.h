#pragma once
// TestCubeLayerPlane.h
// QTest class for CubeLayerPlane.h: which plane a cube layer shows and whether
// it can be shown (#875). Header-only logic, GUI/VTK-free.

#include <QObject>

class TestCubeLayerPlane : public QObject
{
    Q_OBJECT

private slots:
    void celestialAxes_areRecognised();
    void skyPlane_refusesAPositionVelocityCube();
    void skyPlane_acceptsASkyCubeAndNamesARealStokesAxis();
    void firstFinitePlane_skipsBlankChannels();
    void isCubeLayer_marksACubeOnEitherPath();
    void describePlane_saysWhichChannelAndStokes();
};
