// test_viewer_mode_state.cpp
// See TestViewerModeState.h.

#include "TestViewerModeState.h"

#include "ViewerModeState.h"

#include <QTest>

using visivo::PointerTool;
using visivo::ViewerModeKind;
using visivo::viewerModeFor;
using namespace Qt::StringLiterals;

void TestViewerModeState::nothingArmedIsPan()
{
    QCOMPARE(viewerModeFor(false, false, false, false), ViewerModeKind::Pan);
}

void TestViewerModeState::eachModeIsReportedOnItsOwn()
{
    QCOMPARE(viewerModeFor(true, false, false, false), ViewerModeKind::Region);
    QCOMPARE(viewerModeFor(false, true, false, false), ViewerModeKind::Ruler);
    QCOMPARE(viewerModeFor(false, false, true, false), ViewerModeKind::Annotate);
    QCOMPARE(viewerModeFor(false, false, false, true), ViewerModeKind::Probe);
}

void TestViewerModeState::theModeHoldingTheMouseWins()
{
    // The four flags are cleared by four different code paths, reachable from
    // the menu, the palette and each other's cleanup. If two ever say "on", the
    // strip must name the one that will consume the next click — showing the
    // other is worse than showing nothing, because the user acts on it.
    //
    // The order is toggleProbeFreeze()'s own dispatch order, which is where a
    // click really goes: annotation placement, then measurement, then region.
    QCOMPARE(viewerModeFor(true, true, false, false), ViewerModeKind::Ruler);
    QCOMPARE(viewerModeFor(true, false, true, false), ViewerModeKind::Annotate);
    QCOMPARE(viewerModeFor(false, true, true, false), ViewerModeKind::Annotate);
    QCOMPARE(viewerModeFor(true, true, true, true), ViewerModeKind::Annotate);
}

void TestViewerModeState::probeYieldsToEveryTool()
{
    // Probe is passive: it follows the cursor and consumes no click, so any
    // armed tool is the mode the user is in.
    QCOMPARE(viewerModeFor(true, false, false, true), ViewerModeKind::Region);
    QCOMPARE(viewerModeFor(false, true, false, true), ViewerModeKind::Ruler);
    QCOMPARE(viewerModeFor(false, false, true, true), ViewerModeKind::Annotate);
}

void TestViewerModeState::everyPointerToolHasAHintAndProfileAsksForALine()
{
    for (PointerTool tool : { PointerTool::Probe, PointerTool::Box, PointerTool::Circle,
                              PointerTool::Polygon, PointerTool::Annulus, PointerTool::Point,
                              PointerTool::Line, PointerTool::Polyline, PointerTool::ProfileLine,
                              PointerTool::ProfilePath, PointerTool::VlkbPick })
        QVERIFY2(!visivo::pointerToolHint(tool).isEmpty(), "a tool without a hint");
    // The profile names the one gesture of its draw mode, never both (#963).
    QCOMPARE(visivo::pointerToolHint(PointerTool::ProfileLine),
             u"Profile: drag a line on the image"_s);
    QCOMPARE(visivo::pointerToolHint(PointerTool::ProfilePath),
             u"Profile: click points, double-click to finish"_s);
    QVERIFY(!visivo::pointerToolHint(PointerTool::ProfileLine).contains(u"double-click"_s));
    QVERIFY(!visivo::pointerToolHint(PointerTool::ProfilePath).contains(u"drag"_s));
    QVERIFY(!visivo::pointerToolShortHint(PointerTool::ProfileLine).contains(u"click"_s));
    QVERIFY(!visivo::pointerToolShortHint(PointerTool::ProfilePath).contains(u"drag"_s));
    QVERIFY(visivo::pointerToolHint(PointerTool::Polyline).startsWith(u"Path:"_s));
    QVERIFY(visivo::pointerToolHint(PointerTool::VlkbPick).contains(u"rectangle"_s));
    // A point, a line, a path and a profile draw from a press inside a region; the area
    // tools move the region there.
    for (PointerTool t : { PointerTool::Point, PointerTool::Line, PointerTool::Polyline,
                           PointerTool::ProfileLine, PointerTool::ProfilePath })
        QVERIFY(visivo::pointerToolStartsInsideRegions(t));
    for (PointerTool t : { PointerTool::Box, PointerTool::Circle, PointerTool::Polygon,
                           PointerTool::Annulus, PointerTool::Probe, PointerTool::VlkbPick })
        QVERIFY(!visivo::pointerToolStartsInsideRegions(t));
    // The strip shows a short form that stays short and still names the gesture.
    for (PointerTool t : { PointerTool::Probe, PointerTool::Box, PointerTool::Polygon,
                           PointerTool::Point, PointerTool::Line, PointerTool::Polyline,
                           PointerTool::ProfileLine, PointerTool::ProfilePath,
                           PointerTool::VlkbPick }) {
        const QString shortHint = visivo::pointerToolShortHint(t);
        QVERIFY(!shortHint.isEmpty());
        QVERIFY(shortHint.size() <= 24);
        QVERIFY(shortHint.size() <= visivo::pointerToolHint(t).size());
    }
    QCOMPARE(visivo::pointerToolShortHint(PointerTool::ProfileLine), u"Profile: drag a line"_s);
    // The probe takes no click: Esc keeps its other uses while it is the only thing on.
    QVERIFY(!visivo::pointerToolCancelsOnEsc(PointerTool::Probe));
    QVERIFY(visivo::pointerToolCancelsOnEsc(PointerTool::ProfileLine));
    QVERIFY(visivo::pointerToolCancelsOnEsc(PointerTool::ProfilePath));
    QVERIFY(visivo::pointerToolCancelsOnEsc(PointerTool::VlkbPick));
}
