#pragma once
// TestMomentRange.h
// QTest class for the default colour range of a moment map (issue #752;
// MomentDisplayRange.h).
// Header-only logic; no window.

#include <QObject>

class TestMomentRange : public QObject
{
    Q_OBJECT

private slots:
    void aBoundedVelocityMapIsNotShownOnAWiderBar();
    void noiseSpikesDoNotSetTheVelocityRange();
    void aDegenerateMapKeepsItsTrueRange();
    void aResetClipIsADefaultAgain();
    void aChosenRangeEqualToTheCurrentOneIsStillChosen();
    void aColourMapOrScaleEditInTheEditorIsNoChoice();
    void aTypedMinOrMaxInTheEditorIsAChoice();
    void aRefusedRangeIsNoChoice();
    void aLinkedPeerAlreadyOnTheRangeIsMarkedToo();
};
