#pragma once
// TestLayerSwipe.h
// QTest class for LayerSwipe.h: which pixels of a layer lie on its side of the
// Swipe divider (issue #48). Core-only; no widget.

#include <QObject>

class TestLayerSwipe : public QObject
{
    Q_OBJECT

private slots:
    void sides_ofOneGridArePartition();
    void sides_aNegativeSpacingKeepsThePartition();
    void sides_theDividerBeyondTheLayerLeavesOneSideEmpty();
    void sides_theDividerOnAPixelCentreGoesToTheHighSide();
    void crop_verticalCutsColumnsAndKeepsRows();
    void crop_horizontalCutsRowsAndKeepsColumns();
    void crop_theLayerOffsetInThePlaneIsAccountedFor();
    void crop_twoLayersOfDifferentGridsMeetAtTheDivider();
    void side_firstIsLeftOrAbove();
    void rotation_isNotAxisAligned();
    void anotherPixelScale_isAxisAlignedDespiteFitNoise();
    void span_coversTheEdgesWhateverTheSign();
    void pair_baseAgainstTheActiveLayer();
    void pair_baseActiveTakesTheNextVisible();
    void pair_needsTwoLayers();
    void pair_choosingTheOtherSidesLayerSwaps();
    void divider_isHeldToTheSpan();
    void divider_grabIsWithinTolerance();
};
