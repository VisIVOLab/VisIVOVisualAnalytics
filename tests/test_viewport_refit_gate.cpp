#include "TestViewportRefitGate.h"

#include "gui/ViewportRefitGate.h"

#include <QtTest>

using Size = std::array<int, 2>;

void TestViewportRefitGate::sameSizeAsTheLastFitAsksNothing()
{
    visivo::ViewportRefitGate gate;
    QVERIFY(!gate.shouldRefit(Size{ 800, 600 }, Size{ 800, 600 }));
    QVERIFY(!gate.shouldRefit(Size{ 800, 600 }, Size{ 800, 600 }));
}

void TestViewportRefitGate::newSizeAsksOnce()
{
    visivo::ViewportRefitGate gate;
    // The window was resized: the first frame at the new size asks, the next
    // frames (before the fit has run) do not queue a second one.
    QVERIFY(gate.shouldRefit(Size{ 1000, 700 }, Size{ 800, 600 }));
    QVERIFY(!gate.shouldRefit(Size{ 1000, 700 }, Size{ 800, 600 }));
    // The fit ran: the pane now carries the new size.
    QVERIFY(!gate.shouldRefit(Size{ 1000, 700 }, Size{ 1000, 700 }));
}

void TestViewportRefitGate::failedFitIsNotAskedAgainForTheSameSize()
{
    visivo::ViewportRefitGate gate;
    QVERIFY(gate.shouldRefit(Size{ 300, 200 }, Size{ 800, 600 }));
    // The fit failed (fitted size unchanged) and the fit's own render comes back
    // here: no loop of fits.
    for (int i = 0; i < 5; ++i)
        QVERIFY(!gate.shouldRefit(Size{ 300, 200 }, Size{ 800, 600 }));
}

void TestViewportRefitGate::sizeComingBackToTheFittedOneResetsTheMemory()
{
    visivo::ViewportRefitGate gate;
    QVERIFY(gate.shouldRefit(Size{ 300, 200 }, Size{ 800, 600 }));   // fit fails
    QVERIFY(!gate.shouldRefit(Size{ 800, 600 }, Size{ 800, 600 }));   // back to the fitted size
    QVERIFY(gate.shouldRefit(Size{ 300, 200 }, Size{ 800, 600 }));    // and again, so asks again
}

void TestViewportRefitGate::eachNewSizeAsksAgain()
{
    visivo::ViewportRefitGate gate;
    // Dragging the window edge: every distinct size is one request.
    QVERIFY(gate.shouldRefit(Size{ 810, 600 }, Size{ 800, 600 }));
    QVERIFY(gate.shouldRefit(Size{ 820, 600 }, Size{ 800, 600 }));
    QVERIFY(gate.shouldRefit(Size{ 830, 600 }, Size{ 800, 600 }));
    QVERIFY(!gate.shouldRefit(Size{ 830, 600 }, Size{ 800, 600 }));
}

void TestViewportRefitGate::hiddenPaneAsksNothing()
{
    visivo::ViewportRefitGate gate;
    QVERIFY(!gate.shouldRefit(Size{ 0, 0 }, Size{ 800, 600 }));
    QVERIFY(!gate.shouldRefit(Size{ 800, 0 }, Size{ 800, 600 }));
    QVERIFY(!gate.shouldRefit(Size{ -1, -1 }, Size{ -1, -1 }));
}

void TestViewportRefitGate::noFitYetAsksForTheFirstSize()
{
    visivo::ViewportRefitGate gate;
    QVERIFY(gate.shouldRefit(Size{ 640, 480 }, Size{ -1, -1 }));
    QVERIFY(!gate.shouldRefit(Size{ 640, 480 }, Size{ -1, -1 }));
}

void TestViewportRefitGate::resetForgetsTheLastAsk()
{
    visivo::ViewportRefitGate gate;
    QVERIFY(gate.shouldRefit(Size{ 640, 480 }, Size{ -1, -1 }));
    gate.reset();
    QVERIFY(gate.shouldRefit(Size{ 640, 480 }, Size{ -1, -1 }));
}

void TestViewportRefitGate::aNewChannelOfTheSameCubeKeepsTheZoom()
{
    using Gate = visivo::ViewportRefitGate;
    const std::array<int, 3> framed = { 640, 480, 2 };
    // Step through the channels while zoomed: every slice has the frame already framed.
    QVERIFY(!Gate::newFrameNeedsFit(framed, std::array<int, 3>{ 640, 480, 2 }));
}

void TestViewportRefitGate::anotherPlaneOrTheFirstSliceIsFramed()
{
    using Gate = visivo::ViewportRefitGate;
    const std::array<int, 3> none = { -1, -1, -1 };
    QVERIFY(Gate::newFrameNeedsFit(none, std::array<int, 3>{ 640, 480, 2 }));       // the first slice
    const std::array<int, 3> framed = { 640, 480, 2 };
    QVERIFY(Gate::newFrameNeedsFit(framed, std::array<int, 3>{ 480, 640, 0 }));     // another axis
    QVERIFY(Gate::newFrameNeedsFit(framed, std::array<int, 3>{ 800, 480, 2 }));     // another size
    QVERIFY(!Gate::newFrameNeedsFit(none, std::array<int, 3>{ 0, 0, 2 }));          // no size: nothing to fit
}
