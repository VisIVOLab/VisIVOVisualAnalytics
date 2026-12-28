// test_viewer_mode_state.cpp
// See TestViewerModeState.h.

#include "TestViewerModeState.h"

#include "ProfileSaveWording.h"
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

void TestViewerModeState::everyPointerToolHasAHintAndProfileNamesOneGesture()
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

void TestViewerModeState::everyCubePointerToolHasAPromptFromTheSameTable()
{
    using visivo::CubePointerTool;
    // The cube's tools are the ones its pointer group arms: none is left without a prompt (#984).
    // The probe (Extract Spectrum) takes no click and says nothing, as in the 2-D window; every
    // other tool has a hint.
    for (const CubePointerTool tool : visivo::kCubePointerTools) {
        if (tool == CubePointerTool::ExtractSpectrum)
            QVERIFY(visivo::cubePointerToolHint(tool).isEmpty());
        else
            QVERIFY2(!visivo::cubePointerToolHint(tool).isEmpty(), "a cube tool without a hint");
    }
    // "Esc cancels" follows the 2-D rule for the shared gestures, and is always there for the rest.
    QVERIFY(!visivo::cubePointerToolCancelsOnEsc(CubePointerTool::ExtractSpectrum));
    for (const CubePointerTool tool : visivo::kCubePointerTools)
        if (tool != CubePointerTool::ExtractSpectrum)
            QVERIFY(visivo::cubePointerToolCancelsOnEsc(tool));
    // Every 2-D tool has a short form for a small view, the gestures of the 2-D window from
    // its own table.
    for (const CubePointerTool tool : visivo::kCubePointerTools)
        if (tool != CubePointerTool::ExtractSpectrum && !visivo::cubePointerToolActsIn3d(tool))
            QVERIFY(!visivo::cubePointerToolShortHint(tool).isEmpty());
    QCOMPARE(visivo::cubePointerToolShortHint(CubePointerTool::BoxRegion),
             visivo::pointerToolShortHint(PointerTool::Box));
    QVERIFY(visivo::cubePointerToolShortHint(CubePointerTool::PvPath, true)
            != visivo::cubePointerToolShortHint(CubePointerTool::PvPath));
    // The gestures the 2-D window has are read from ITS table, not worded again.
    QCOMPARE(visivo::cubePointerToolHint(CubePointerTool::BoxRegion),
             visivo::pointerToolHint(PointerTool::Box));
    QCOMPARE(visivo::cubePointerToolHint(CubePointerTool::PolygonRegion),
             visivo::pointerToolHint(PointerTool::Polygon));
    QCOMPARE(visivo::cubePointerToolHint(CubePointerTool::PolylineRegion),
             visivo::pointerToolHint(PointerTool::Polyline));
    // The cube's own tools name their gesture.
    QVERIFY(visivo::cubePointerToolHint(CubePointerTool::PvPath).contains(u"double-click"_s));
    // The PV tool says what it does now (#1028): drawing a new path, or editing the one of a
    // diagram, where a click on the image does nothing but grab a vertex or the path.
    QCOMPARE(visivo::cubePointerToolHint(CubePointerTool::PvPath, false),
             visivo::cubePointerToolHint(CubePointerTool::PvPath));
    const QString editing = visivo::cubePointerToolHint(CubePointerTool::PvPath, true);
    QVERIFY(editing.contains(u"drag"_s));
    QVERIFY(editing.contains(u"vertex"_s));
    QVERIFY(!editing.contains(u"click points"_s));
    // Only the PV tool changes with it.
    QCOMPARE(visivo::cubePointerToolHint(CubePointerTool::KinematicLasso, true),
             visivo::cubePointerToolHint(CubePointerTool::KinematicLasso));
    QCOMPARE(visivo::cubePointerToolHint(CubePointerTool::BoxRegion, true),
             visivo::cubePointerToolHint(CubePointerTool::BoxRegion));
    QVERIFY(visivo::cubePointerToolHint(CubePointerTool::KinematicLasso).contains(u"double-click"_s));
    QVERIFY(visivo::cubePointerToolHint(CubePointerTool::KinematicLasso).contains(u"rotate"_s));
    QVERIFY(visivo::cubePointerToolHint(CubePointerTool::Pick3dSpectrum).contains(u"plane"_s));
    // The lasso and the 3-D pick act in the 3-D view, the rest on the slice.
    for (const CubePointerTool tool : visivo::kCubePointerTools)
        QCOMPARE(visivo::cubePointerToolActsIn3d(tool),
                 tool == CubePointerTool::KinematicLasso || tool == CubePointerTool::Pick3dSpectrum);
    // One wording for how to leave, in both windows.
    QCOMPARE(visivo::pointerToolPrompt(u"drag"_s), u"drag  \u00b7  Esc cancels"_s);
    QCOMPARE(visivo::pointerToolPrompt(u"drag"_s, /*escCancels=*/false), u"drag"_s);
    QVERIFY(visivo::pointerToolPrompt({}).isEmpty());
}

void TestViewerModeState::aProfileSavesAsAProfileAndASpectrumAsASpectrum()
{
    // The widget's Save buttons, dialogs and file names come from this one table (#963); a
    // slot reused for a spectrum asks for the spectrum wording again.
    const visivo::ProfileSaveWording profile = visivo::profileSaveWording(true, 12, 34);
    QCOMPARE(profile.pngButton, u"Save profile as PNG…"_s);
    QCOMPARE(profile.csvButton, u"Save profile as CSV…"_s);
    QCOMPARE(profile.pngTitle, u"Save profile as PNG"_s);
    QCOMPARE(profile.pngName, u"profile.png"_s);
    QCOMPARE(profile.csvName, u"profile.csv"_s);   // a profile is not of a pixel
    const visivo::ProfileSaveWording spectrum = visivo::profileSaveWording(false, 12, 34);
    QCOMPARE(spectrum.pngButton, u"Save spectrum as PNG…"_s);
    QCOMPARE(spectrum.csvButton, u"Save spectrum as CSV…"_s);
    QCOMPARE(spectrum.pngTitle, u"Save spectrum as PNG"_s);
    QCOMPARE(spectrum.pngName, u"spectrum.png"_s);
    QCOMPARE(spectrum.csvName, u"spectrum_x12_y34.csv"_s);
    QCOMPARE(visivo::profileSaveWording(false).csvName, u"spectrum.csv"_s);
    QVERIFY(profile.noDataText.contains(u"profile"_s));
    QVERIFY(spectrum.noDataText.contains(u"spectrum"_s));
}

void TestViewerModeState::aToolHintStandsAboveThePlot()
{
    using visivo::placeToolHint;
    // The PV prompt as measured in a 4-pane cube: the full words in 14, 12 and 11 px, then the
    // short ones; 256 px left of the bar, the picture 25 px under the pane's top.
    const std::vector<visivo::ToolHintLine> lines{ { 430, 19 }, { 370, 17 }, { 340, 15 },
                                                   { 270, 19 }, { 230, 17 }, { 210, 15 } };
    // Two wrapped lines (36 px) do not fit: one line, above the picture, all its words.
    auto at = placeToolHint(25, 256, 36, lines);
    QCOMPARE(at.line, 4);
    QVERIFY(!at.elided);
    QVERIFY(at.top >= 0 && at.top + at.height <= 25);
    // A wider plot takes the full words in smaller letters.
    at = placeToolHint(25, 380, 36, lines);
    QCOMPARE(at.line, 1);
    // No line is narrow enough: the shortest, smallest one, elided, still above the picture.
    at = placeToolHint(25, 150, 53, lines);
    QCOMPARE(at.line, 5);
    QVERIFY(at.elided);
    QVERIFY(at.top + at.height <= 25);
    // A letterboxed picture: the full words, wrapped, just above it.
    at = placeToolHint(200, 256, 36, lines);
    QCOMPARE(at.line, -1);
    QCOMPARE(at.top + at.height, 198);
    // A one-line prompt that fits as it is (Box).
    at = placeToolHint(25, 256, 19, lines);
    QCOMPARE(at.line, -1);
    QCOMPARE(at.top, 4);
    // No room at all: the lowest line at the very top, not cut when it fits sideways.
    at = placeToolHint(10, 256, 36, lines);
    QCOMPARE(at.line, 5);
    QCOMPARE(at.top, 0);
    QVERIFY(!at.elided);
    QVERIFY(placeToolHint(0, 150, 36, lines).elided);
    // A 395 x 110 px pane whose picture is a sliver: the short words, smallest letters.
    at = placeToolHint(5, 90, 53, lines);
    QCOMPARE(at.line, 5);
    QCOMPARE(at.top, 0);
    QVERIFY(at.elided);
}

void TestViewerModeState::aToolHintIsNeverCutInsideAWord()
{
    const auto advance = [](const QString &t) { return 7 * int(t.size()); };
    const QString box = visivo::pointerToolPrompt(u"drag on the image"_s);
    QCOMPARE(visivo::elideAtWords(box, 1000, advance), box);
    QCOMPARE(visivo::elideAtWords(box, 100, advance), u"drag on the\u2026"_s);
    // No separator hangs before the ellipsis.
    QCOMPARE(visivo::elideAtWords(u"drag  \u00b7  Esc cancels"_s, 60, advance), u"drag\u2026"_s);
    // Not even the first word: no hint.
    QVERIFY(visivo::elideAtWords(box, 30, advance).isEmpty());
    QVERIFY(visivo::elideAtWords(u"drag"_s, 20, advance).isEmpty());
}
