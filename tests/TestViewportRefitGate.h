#pragma once
// TestViewportRefitGate.h
// QTest class for the rule that asks a 2-D pane to fit its image again when its
// render window has drawn at a size the last fit did not use (ViewportRefitGate.h).

#include <QObject>

class TestViewportRefitGate : public QObject
{
    Q_OBJECT

private slots:
    void sameSizeAsTheLastFitAsksNothing();
    void newSizeAsksOnce();
    void failedFitIsNotAskedAgainForTheSameSize();
    void sizeComingBackToTheFittedOneResetsTheMemory();
    void eachNewSizeAsksAgain();
    void hiddenPaneAsksNothing();
    void noFitYetAsksForTheFirstSize();
    void resetForgetsTheLastAsk();
    void aNewChannelOfTheSameCubeKeepsTheZoom();
    void anotherPlaneOrTheFirstSliceIsFramed();
};
