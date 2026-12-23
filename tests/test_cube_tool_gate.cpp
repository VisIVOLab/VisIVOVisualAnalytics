// test_cube_tool_gate.cpp
// Unit tests for CubeToolGate, the decision table behind "which cube tools may
// act right now". The rules used to live inline in vtkWindowCube, where the only
// way to check them was to open the app, put a pane in front and look at thirty
// buttons — which is how the Kinematic Lasso came to sit enabled with no 3-D
// view on screen, arming an observer on an interactor nobody was looking at.
//
// A tool binds to a VIEW, not to the focused pane: the user must be able to
// select the spectrum pane (to reach its controls) without the slice tools
// greying out under them.

#include "TestCubeToolGate.h"
#include "CubeToolGate.h"
#include "ToolRowText.h"

#include <QTest>

using namespace CubeToolGate;
using namespace Qt::StringLiterals;

namespace {
Inputs layout(bool slice, bool view3d)
{
    Inputs in;
    in.slice2dVisible = slice;
    in.view3dVisible = view3d;
    return in;
}
}   // namespace

void TestCubeToolGate::slice2dTools_followTheSliceViewBeingOnScreen()
{
    QVERIFY(evaluate(layout(/*slice=*/true, /*view3d=*/false)).slice2dTools);
    QVERIFY(evaluate(layout(true, true)).slice2dTools);
    QVERIFY(!evaluate(layout(false, true)).slice2dTools);
}

void TestCubeToolGate::view3dTools_followThe3dViewBeingOnScreen()
{
    QVERIFY(evaluate(layout(false, true)).view3dTools);
    QVERIFY(evaluate(layout(true, true)).view3dTools);
    QVERIFY(!evaluate(layout(true, false)).view3dTools);
}

void TestCubeToolGate::families_areIndependentNotExclusive()
{
    // With both views on screen — the common 2-pane layout — both families are
    // available at once. Each acts on its own view, and the armed pane's amber
    // border says which one is listening.
    const Decision d = evaluate(layout(true, true));
    QVERIFY(d.slice2dTools);
    QVERIFY(d.view3dTools);
}

void TestCubeToolGate::slice2dTools_alsoOnAMomentPane()
{
    // A moment map on screen and no slice: the slice tools stay available —
    // arming one makes that pane the slice with the map as its background.
    Inputs in = layout(false, true);
    in.slicePaneAvailable = true;
    QVERIFY(evaluate(in).slice2dTools);
}

void TestCubeToolGate::regionTools_alsoOnAnySkyMap()
{
    // A cropped Faraday-depth map alone (no slice, no full-field map the slice
    // could take): the region tools draw on it (#355); Extract Spectrum and
    // PV still need the slice.
    Inputs in = layout(false, false);
    in.regionMapVisible = true;
    Decision d = evaluate(in);
    QVERIFY(d.regionTools);
    QVERIFY(!d.slice2dTools);
    QVERIFY(!d.analyseRegion);   // nothing selected yet
    in.haveRegion = true;
    in.haveSelectedRegion = true;
    QVERIFY(evaluate(in).analyseRegion);
    // The slice alone still enables them.
    QVERIFY(evaluate(layout(true, false)).regionTools);
    QVERIFY(!evaluate(layout(false, true)).regionTools);
}

void TestCubeToolGate::noViews_disablesBothFamilies()
{
    // e.g. two panes both showing derived products.
    const Decision d = evaluate(layout(false, false));
    QVERIFY(!d.slice2dTools);
    QVERIFY(!d.view3dTools);
}

// ── State gates ──────────────────────────────────────────────────────────────
void TestCubeToolGate::exportRegion_followsRegionExistence()
{
    Inputs in = layout(true, false);
    QVERIFY(!evaluate(in).exportRegion);
    in.haveRegion = true;
    QVERIFY(evaluate(in).exportRegion);
}

void TestCubeToolGate::regionList_selectionAndUndoGates()
{
    // Properties and Delete act on the selected region wherever it was drawn:
    // no view needed. Analyse measures on the slice, so it needs that view too.
    Inputs in = layout(false, true);
    in.haveRegion = true;
    Decision d = evaluate(in);
    QVERIFY(!d.editSelectedRegion);
    QVERIFY(!d.analyseRegion);
    in.haveSelectedRegion = true;
    d = evaluate(in);
    QVERIFY(d.editSelectedRegion);
    QVERIFY(!d.analyseRegion);   // no slice on screen
    in.slicePaneAvailable = true;   // a moment pane the slice can take over
    QVERIFY(evaluate(in).analyseRegion);
    // Hidden in Session Data (#388): not deleted or edited from the image
    // side; still measurable (the row's Analyse goes through the action).
    in.selectedRegionHidden = true;
    QVERIFY(!evaluate(in).editSelectedRegion);
    QVERIFY(evaluate(in).analyseRegion);
    in = layout(true, false);
    QVERIFY(!evaluate(in).undoRegion);
    QVERIFY(!evaluate(in).redoRegion);
    in.regionUndo = true;
    QVERIFY(evaluate(in).undoRegion);
    QVERIFY(!evaluate(in).redoRegion);
    in.regionRedo = true;
    QVERIFY(evaluate(in).redoRegion);
}

void TestCubeToolGate::sendSlice_followsAnOpenImageViewer()
{
    Inputs in = layout(true, false);
    QVERIFY(!evaluate(in).sendSliceToImageViewer);
    in.imageViewerOpen = true;
    QVERIFY(evaluate(in).sendSliceToImageViewer);
}

void TestCubeToolGate::linkViews_followsLinkTargets()
{
    Inputs in = layout(true, false);
    QVERIFY(!evaluate(in).linkViews);
    in.haveLinkTargets = true;
    QVERIFY(evaluate(in).linkViews);
}

void TestCubeToolGate::stateGates_ignoreTheLayout()
{
    // A region stays exportable and contours stay sendable whatever is on screen,
    // including a layout with neither the slice nor the 3-D view in it (the region
    // geometry and the other window outlive the pane the tool was used in).
    Inputs in = layout(false, false);
    in.haveRegion = true;
    in.imageViewerOpen = true;
    in.haveLinkTargets = true;
    const Decision d = evaluate(in);
    QVERIFY(d.exportRegion);
    QVERIFY(d.sendSliceToImageViewer);
    QVERIFY(d.linkViews);
    QVERIFY(!d.slice2dTools);
    QVERIFY(!d.view3dTools);
}

void TestCubeToolGate::dataKind_spatialAxisTypes()
{
    // A VBT volume's synthetic header names its axes X, Y, Z.
    QVERIFY(CubeToolGate::isSpatialAxisType(u"Z"));
    QVERIFY(CubeToolGate::isSpatialAxisType(u" linear "));
    QVERIFY(CubeToolGate::isSpatialAxisType(u"DEC--SIN"));
    QVERIFY(CubeToolGate::isSpatialAxisType(u"GLAT-CAR"));
    // Spectra, and a header that says nothing, keep every tool.
    QVERIFY(!CubeToolGate::isSpatialAxisType(u"FREQ"));
    QVERIFY(!CubeToolGate::isSpatialAxisType(u"VRAD"));
    QVERIFY(!CubeToolGate::isSpatialAxisType(u"VELO-LSR"));
    QVERIFY(!CubeToolGate::isSpatialAxisType(u"WAVE"));
    QVERIFY(!CubeToolGate::isSpatialAxisType(u"STOKES"));
    QVERIFY(!CubeToolGate::isSpatialAxisType(u""));
    QVERIFY(!CubeToolGate::isSpatialAxisType(u"RADIUS"));   // not RA
}

void TestCubeToolGate::dataKind_hidesSpectralAndCelestialTools()
{
    Inputs in = layout(true, true);
    QVERIFY(evaluate(in).spectralTools);   // the defaults keep every tool
    QVERIFY(evaluate(in).celestialTools);
    in.spectralAxis = false;
    in.celestialWcs = false;
    const Decision d = evaluate(in);
    QVERIFY(!d.spectralTools);
    QVERIFY(!d.celestialTools);
    // The view families do not depend on what the data is.
    QVERIFY(d.slice2dTools);
    QVERIFY(d.view3dTools);
}

void TestCubeToolGate::sliceAcrossXorY_disablesTheSliceFamily()
{
    // A simulation volume sliced along x or y (#524): Extract Spectrum, PV and
    // the region tools read cube pixel (x, y) and have nothing to act on.
    Inputs in = layout(true, true);
    in.slicePaneAvailable = true;
    QVERIFY(evaluate(in).slice2dTools);
    in.sliceAlongZ = false;
    Decision d = evaluate(in);
    QVERIFY(!d.slice2dTools);
    QVERIFY(!d.regionTools);
    QVERIFY(d.view3dTools);   // the 3-D view is not a slice
    // A sky map in another pane still takes the region tools.
    in.regionMapVisible = true;
    QVERIFY(evaluate(in).regionTools);
    QVERIFY(!evaluate(in).slice2dTools);
}

void TestCubeToolGate::contours_followTheSliceOrAMapOnScreen()
{
    // The slice alone, or a 3-D view with a map beside it, or a map alone.
    QVERIFY(evaluate(layout(/*slice=*/true, /*view3d=*/false)).contours);
    QVERIFY(!evaluate(layout(false, true)).contours);
    Inputs map = layout(false, true);
    map.regionMapVisible = true;
    QVERIFY(evaluate(map).contours);
    QVERIFY(evaluate(map).regionTools);
    // No view at all.
    QVERIFY(!evaluate(layout(false, false)).contours);
    // A slice cut along x or y still has contours (a simulation slice), though
    // the slice family waits for a z plane.
    Inputs across = layout(true, false);
    across.sliceAlongZ = false;
    QVERIFY(!evaluate(across).slice2dTools);
    QVERIFY(evaluate(across).contours);
    // A map pane the slice tools could take over is a map on screen too.
    Inputs pane = layout(false, false);
    pane.slicePaneAvailable = true;
    QVERIFY(evaluate(pane).contours);
    // The PV diagram alone is a source of contours, and takes no region tool.
    Inputs pv = layout(false, true);
    pv.pvPaneVisible = true;
    QVERIFY(evaluate(pv).contours);
    QVERIFY(!evaluate(pv).regionTools);
}

void TestCubeToolGate::isoLevels_needThe3dViewDrawnLocally()
{
    // Surfaces at several levels are built from the window's own 3-D mesh.
    QVERIFY(evaluate(layout(/*slice=*/false, /*view3d=*/true)).isoLevels);
    QVERIFY(evaluate(layout(true, true)).isoLevels);
    QVERIFY(!evaluate(layout(true, false)).isoLevels);
    QVERIFY(!evaluate(layout(false, false)).isoLevels);
    // The server draws the view with one surface: not available, whatever is on screen.
    Inputs remote = layout(true, true);
    remote.render3dLocal = false;
    QVERIFY(!evaluate(remote).isoLevels);
    // And it is not tied to the slice axis or the spectral axis.
    Inputs across = layout(false, true);
    across.sliceAlongZ = false;
    across.spectralAxis = false;
    QVERIFY(evaluate(across).isoLevels);
}

// ── Words ────────────────────────────────────────────────────────────────────
void TestCubeToolGate::reasons_sayWhereAToolActsAndWhatToDo()
{
    // A greyed row must say why and what to do. The region tools draw on the
    // slice, and the user looked for them while the 3-D view was the active pane.
    const QString regions = Reason::noSliceForRegions();
    QVERIFY(regions.contains(u"2D Slice"));
    QVERIFY(regions.contains(u"switch a pane"));
    QVERIFY(Reason::noSlice().contains(u"2D Slice"));
    QVERIFY(Reason::noSlice().contains(u"switch a pane"));
    QVERIFY(Reason::no3d().contains(u"3D"));
    QVERIFY(Reason::no3d().contains(u"switch a pane"));
    // Three different sentences: a tool is told its own view.
    QVERIFY(regions != Reason::noSlice());
    QVERIFY(Reason::noSlice() != Reason::no3d());
}

void TestCubeToolGate::toolRowText_checkableRowsShowTheirState()
{
    // A command keeps its plain text; a setting shows on or off.
    QCOMPARE(ToolRowText::rowLabel(u"Compute Moment"_s, false, false), u"Compute Moment"_s);
    QCOMPARE(ToolRowText::rowLabel(u"Compute Moment"_s, false, true), u"Compute Moment"_s);
    // A checkable tool that only opens its panel reads as a command; a setting or mode does not.
    QVERIFY(!ToolRowText::showsState(false, false));
    QVERIFY(!ToolRowText::showsState(true, true));
    QVERIFY(ToolRowText::showsState(true, false));
    QObject holder;
    ToolRowText::markPanelTool(&holder);
    QVERIFY(holder.property(ToolRowText::kPanelToolProperty).toBool());
    const QString on = ToolRowText::rowLabel(u"Live Region Spectrum"_s, true, true);
    const QString off = ToolRowText::rowLabel(u"Live Region Spectrum"_s, true, false);
    QVERIFY(on.endsWith(u"Live Region Spectrum"));
    QVERIFY(off.endsWith(u"Live Region Spectrum"));
    QVERIFY(on != off);
    QVERIFY(on.startsWith(ToolRowText::checkMark(true)));
    QVERIFY(off.startsWith(ToolRowText::checkMark(false)));
}

void TestCubeToolGate::toolRowText_onlyComputeToolsAreOneAtATime()
{
    // #1029: opening a compute tool switches off the one that was open. A pointer tool and a
    // gesture have their own group, a setting or mode stays as set, a command is never on.
    using R = ToolRowText::ToolRole;
    QVERIFY(ToolRowText::joinsComputeGroup(R::Compute));
    QVERIFY(!ToolRowText::joinsComputeGroup(R::Pointer));
    QVERIFY(!ToolRowText::joinsComputeGroup(R::Gesture));
    QVERIFY(!ToolRowText::joinsComputeGroup(R::Mode));
    QVERIFY(!ToolRowText::joinsComputeGroup(R::Command));
}
