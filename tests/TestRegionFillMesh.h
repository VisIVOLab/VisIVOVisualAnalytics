#pragma once
// TestRegionFillMesh.h
// QTest class for the triangles of a region's fill (issue #960): a concave
// polygon is filled inside its outline only, an annulus between its rings.
// Header-only logic (RegionFill.h); no window, no VTK.

#include <QObject>

class TestRegionFillMesh : public QObject
{
    Q_OBJECT

private slots:
    void aNotchIsNotFilled();
    void theFillDoesNotDependOnStartOrDirection();
    void aRepeatedClosingVertexChangesNothing();
    void anOutlineVtkContourTriangulatorOverFilledIsFilledExactly();
    void everyTriangleLiesInsideTheOutline();
    void randomSimplePolygonsAreFilledExactly();
    void collinearAndRepeatedVerticesChangeNothing();
    void aSelfIntersectingOutlineEndsWithoutAnAreaClaim();
    void aCrossingOutlineIsNotFilled();
    void aHoleOutsideTheOutlineIsDropped();
    void anAnnulusIsFilledBetweenItsRings();
    void aBoxAnnulusAndAnEmptyInnerLoop();
    void degenerateLoopsGiveNoFill();
};
