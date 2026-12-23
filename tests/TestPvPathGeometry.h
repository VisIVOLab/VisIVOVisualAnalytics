#ifndef TestPvPathGeometry_h
#define TestPvPathGeometry_h

#include <QObject>

class TestPvPathGeometry : public QObject
{
    Q_OBJECT

private slots:
    void hitVertexPicksTheNearestWithinTolerance();
    void hitSegmentReportsSegmentAndPosition();
    void translateAndRotate();
    void insertAndRemoveVertices();
    void smoothCurvePassesThroughControlVertices();
    void smoothCurveOfTwoVerticesIsTheLine();
    void controlVerticesAreMarkedOnTheSmoothCurveOnly();
    void controlIndicesOfAnUnsmoothedPathAreTheVertices();
    void descendingSpectralAxisRowsAreReversed();
    void nonLinearSpectralAxisIsPlacedByValue();
    // #520
    void widthInArcsecAndBackToPixels();
    void bandEdgesAreTheBackendsBand();
    void bandPolygonGoesAlongAndBack();
    void verticesAreNumberedFromOne();
    // #1028
    void diagramNumbersReuseTheLowestFreeOne();
    void diagramIdAndLabelAreNumbered();
    void newPvRowStaysHighlightedWhileItsPaneIsInFront();
};

#endif
