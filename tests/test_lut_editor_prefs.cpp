// test_lut_editor_prefs.cpp
// See TestLutEditorPrefs.h.

#include "TestLutEditorPrefs.h"

#include "LutEditorPrefs.h"
#include "LutPanelTarget.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

using visivo::LutEditorPrefs;
namespace prefs = visivo::lutEditorPrefs;

namespace {
// A settings file of its own, so a run never touches the user's.
QString iniIn(const QTemporaryDir &dir)
{
    return dir.filePath(QStringLiteral("prefs.ini"));
}
}  // namespace

void TestLutEditorPrefs::defaultsKeepTheFloatingWindow()
{
    QTemporaryDir dir;
    QSettings settings(iniIn(dir), QSettings::IniFormat);
    const LutEditorPrefs p = prefs::load(settings);
    QVERIFY(!p.preferPanel);
    QVERIFY(!p.panelShown);
    QVERIFY(!prefs::reopenPanelOnStart(p));
}

void TestLutEditorPrefs::roundTripsThroughSettings()
{
    QTemporaryDir dir;
    {
        QSettings settings(iniIn(dir), QSettings::IniFormat);
        prefs::save(settings, LutEditorPrefs{ true, true });
    }
    // A second QSettings on the same file is what the next session sees.
    QSettings reopened(iniIn(dir), QSettings::IniFormat);
    QCOMPARE(prefs::load(reopened), (LutEditorPrefs{ true, true }));
    prefs::save(reopened, LutEditorPrefs{ true, false });
    QCOMPARE(prefs::load(reopened), (LutEditorPrefs{ true, false }));
    // Under the layout group, beside the other window layout settings.
    QVERIFY(reopened.contains(prefs::group() + QStringLiteral("/preferPanel")));
}

void TestLutEditorPrefs::openingThePanelAlsoChoosesIt()
{
    const LutEditorPrefs p = prefs::afterPanelToggled(LutEditorPrefs{}, true);
    QVERIFY(p.preferPanel);
    QVERIFY(p.panelShown);
}

void TestLutEditorPrefs::closingThePanelKeepsTheChoice()
{
    const LutEditorPrefs p = prefs::afterPanelToggled(LutEditorPrefs{ true, true }, false);
    // The next Edit click still opens the panel; it just does not reopen at start.
    QVERIFY(p.preferPanel);
    QVERIFY(!p.panelShown);
    QVERIFY(!prefs::reopenPanelOnStart(p));
}

void TestLutEditorPrefs::poppingOutGoesBackToTheWindow()
{
    const LutEditorPrefs p = prefs::afterPopOut(LutEditorPrefs{ true, true });
    QVERIFY(!p.preferPanel);
    QVERIFY(!p.panelShown);
}

void TestLutEditorPrefs::shownWithoutTheChoiceIsNotRestored()
{
    QTemporaryDir dir;
    QSettings settings(iniIn(dir), QSettings::IniFormat);
    // A file edited by hand (or from an older build) must not open a panel the
    // user never chose.
    settings.setValue(prefs::group() + QStringLiteral("/panelShown"), true);
    settings.setValue(prefs::group() + QStringLiteral("/preferPanel"), false);
    QVERIFY(!prefs::load(settings).panelShown);
}

void TestLutEditorPrefs::onlyAPanelLeftOpenReopens()
{
    QVERIFY(prefs::reopenPanelOnStart(LutEditorPrefs{ true, true }));
    QVERIFY(!prefs::reopenPanelOnStart(LutEditorPrefs{ true, false }));
    QVERIFY(!prefs::reopenPanelOnStart(LutEditorPrefs{ false, false }));
}

void TestLutEditorPrefs::thePanelFollowsTheActivePane()
{
    using visivo::LutPaneKind;
    using visivo::LutPanelTarget;
    const auto target = [](LutPaneKind kind) {
        return visivo::resolveLutPanelTarget(LutPanelTarget::None, {}, {}, kind);
    };
    QCOMPARE(target(LutPaneKind::Slice2D), LutPanelTarget::Slice);
    QCOMPARE(target(LutPaneKind::View3D), LutPanelTarget::Volume);
    QCOMPARE(target(LutPaneKind::ImageProduct), LutPanelTarget::Pane);
    // A spectrum or an empty pane has no colour map to edit.
    QCOMPARE(target(LutPaneKind::Other), LutPanelTarget::None);
}

void TestLutEditorPrefs::anEditButtonsRequestHoldsOnItsPaneOnly()
{
    using visivo::LutPaneId;
    using visivo::LutPaneKind;
    using visivo::LutPanelTarget;
    constexpr int kSlice = 1, kVolume = 2;   // the window's own view kinds
    // The 3-D Advanced button pressed while pane 1 (a slice) is active.
    const LutPaneId slice{ 1, kSlice, {} };
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Volume, slice, slice,
                                           LutPaneKind::Slice2D),
             LutPanelTarget::Volume);
    // Another pane becomes active: the panel follows that one again.
    const LutPaneId other{ 2, kVolume, {} };
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Volume, slice, other,
                                           LutPaneKind::View3D),
             LutPanelTarget::Volume);
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Volume, slice, other,
                                           LutPaneKind::Slice2D),
             LutPanelTarget::Slice);
}

void TestLutEditorPrefs::aRefilledSlotEndsTheRequest()
{
    using visivo::LutPaneId;
    using visivo::LutPaneKind;
    using visivo::LutPanelTarget;
    constexpr int kVolume = 2, kProduct = 3;
    // Edit pressed on a product pane; the same slot is then given the 3-D view.
    const LutPaneId product{ 0, kProduct, "moment0" };
    const LutPaneId refilled{ 0, kVolume, {} };
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Pane, product, refilled,
                                           LutPaneKind::View3D),
             LutPanelTarget::Volume);
    // Another product in the same slot is a different pane as well.
    const LutPaneId otherProduct{ 0, kProduct, "moment1" };
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Slice, product, otherProduct,
                                           LutPaneKind::ImageProduct),
             LutPanelTarget::Pane);
    // The same pane, unchanged: the request holds.
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Slice, product, product,
                                           LutPaneKind::ImageProduct),
             LutPanelTarget::Slice);
}
