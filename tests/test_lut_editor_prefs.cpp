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
        return visivo::resolveLutPanelTarget(LutPanelTarget::None, -1, 0, kind);
    };
    QCOMPARE(target(LutPaneKind::Slice2D), LutPanelTarget::Slice);
    QCOMPARE(target(LutPaneKind::View3D), LutPanelTarget::Volume);
    QCOMPARE(target(LutPaneKind::ImageProduct), LutPanelTarget::Pane);
    // A spectrum or an empty pane has no colour map to edit.
    QCOMPARE(target(LutPaneKind::Other), LutPanelTarget::None);
}

void TestLutEditorPrefs::anEditButtonsRequestHoldsOnItsPaneOnly()
{
    using visivo::LutPaneKind;
    using visivo::LutPanelTarget;
    // The 3-D Advanced button pressed while pane 1 (a slice) is active.
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Volume, 1, 1, LutPaneKind::Slice2D),
             LutPanelTarget::Volume);
    // Another pane becomes active: the panel follows that one again.
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Volume, 1, 2, LutPaneKind::View3D),
             LutPanelTarget::Volume);
    QCOMPARE(visivo::resolveLutPanelTarget(LutPanelTarget::Volume, 1, 2, LutPaneKind::Slice2D),
             LutPanelTarget::Slice);
}
