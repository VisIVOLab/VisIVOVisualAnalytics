#include "TestSliceToolRules.h"

#include "gui/SliceToolRules.h"

#include <QtTest>

using namespace visivo::slicetool;

namespace {
PaneFacts slice() { PaneFacts f; f.sliceView = true; return f; }
PaneFacts mirror() { PaneFacts f; f.channelMirror = true; f.regionMap = true; return f; }
PaneFacts moment() { PaneFacts f; f.backdropCandidate = true; f.regionMap = true; return f; }
PaneFacts cropped() { PaneFacts f; f.regionMap = true; return f; }   // a map off the slice's grid
}   // namespace

void TestSliceToolRules::withABackdropTheMapAndTheMirrorAreBothTargets()
{
    // The moment is the slice pane (a slice view); the channels sit in the mirror.
    for (const ToolFamily tool : { ToolFamily::SliceOnly, ToolFamily::Region }) {
        QVERIFY(isArmedTarget(tool, slice()));
        QVERIFY(isArmedTarget(tool, mirror()));
    }
    // With the slice on the channels, a moment in its own pane is the other target.
    QVERIFY(isArmedTarget(ToolFamily::SliceOnly, moment()));
}

void TestSliceToolRules::theSliceViewTakesEveryTool()
{
    for (const ToolFamily tool : { ToolFamily::SliceOnly, ToolFamily::Region })
        QVERIFY(isArmedTarget(tool, slice()));
}

void TestSliceToolRules::regionToolsKeepDrawingOnSkyMaps()
{
    QVERIFY(isArmedTarget(ToolFamily::Region, cropped()));
    // PV and Extract Spectrum cannot draw on a map that is not on the slice's grid.
    QVERIFY(!isArmedTarget(ToolFamily::SliceOnly, cropped()));
    PaneFacts other;   // a spectrum, the 3-D view, a PV diagram
    QVERIFY(!isArmedTarget(ToolFamily::SliceOnly, other));
    QVERIFY(!isArmedTarget(ToolFamily::Region, other));
}

void TestSliceToolRules::aPressOnTheOtherPaneMovesTheTool()
{
    QCOMPARE(retargetFor(ToolFamily::SliceOnly, mirror()), Retarget::ToChannels);
    QCOMPARE(retargetFor(ToolFamily::SliceOnly, moment()), Retarget::ToMap);
    QCOMPARE(retargetFor(ToolFamily::SliceOnly, slice()), Retarget::None);
    QCOMPARE(retargetFor(ToolFamily::SliceOnly, cropped()), Retarget::None);
    // Regions are drawn where they are pressed.
    QCOMPARE(retargetFor(ToolFamily::Region, mirror()), Retarget::None);
    QCOMPARE(retargetFor(ToolFamily::Region, moment()), Retarget::None);
}

void TestSliceToolRules::noToolArmedNoTarget()
{
    QVERIFY(!isArmedTarget(ToolFamily::None, slice()));
    QVERIFY(!isArmedTarget(ToolFamily::None, mirror()));
    QCOMPARE(retargetFor(ToolFamily::None, mirror()), Retarget::None);
}

void TestSliceToolRules::pathShowsWhereDrawnWhileItsDiagramIsOpen()
{
    QCOMPARE(pathLook(true, true, false), PathLook::Full);
    QCOMPARE(pathLook(true, true, true), PathLook::Full);
    // The diagram is closed or removed: nowhere, whatever the option says.
    QCOMPARE(pathLook(false, true, false), PathLook::Hidden);
    QCOMPARE(pathLook(false, true, true), PathLook::Hidden);
    QCOMPARE(pathLook(false, false, true), PathLook::Hidden);
}

void TestSliceToolRules::otherMapsWearAThinLineOnlyOnRequest()
{
    QCOMPARE(pathLook(true, false, false), PathLook::Hidden);
    QCOMPARE(pathLook(true, false, true), PathLook::Thin);
}
