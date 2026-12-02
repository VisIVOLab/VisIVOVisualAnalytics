#pragma once
// TestToolParams.h
// QTest class for the pure parts of the tool parameters that live in the
// Inspector (issue #685): the moment parameters and how they are remembered per
// cube (MomentParams.h), and the Channel Maps panel count (ChannelMapsLayout.h).

#include <QObject>

class TestToolParams : public QObject
{
    Q_OBJECT

private slots:
    void momentSaved_roundTrips();
    void momentSaved_neverKeepsTheOrder();
    void momentSaved_keepsTheThresholdInTheFilesUnit();
    void momentSaved_emptyMeansDefaultsAndFullCube();
    void momentSaved_clampsToTheCubeDepth();
    void momentSaved_invertedRangeMeansFullCube();
    void momentRange_validity();
    void momentThreshold_decimalsShowASmallSigma();

    void channelMaps_panelCountAndRows();
};
