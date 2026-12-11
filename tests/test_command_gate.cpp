// test_command_gate.cpp
// Unit tests for CommandGate: a command that cannot run is greyed and says what
// it needs (issue #858). The linked-cube commands used to stay enabled with no
// cube in the Link Views group, and the polarisation tools on a plain continuum
// image, and answered a click with a line in the status bar.

#include "TestCommandGate.h"
#include "CommandGate.h"

#include <QMap>
#include <QTest>
#include <QVariant>

using namespace CommandGate;

namespace {

/// The few members of QAction that applyGate() uses, so the rule that applies a
/// gate is tested without QtGui.
struct FakeAction
{
    bool enabled{ true };
    bool checked{ false };
    QString tip;
    QString status;
    QMap<QString, QVariant> props;

    QVariant property(const char *name) const { return props.value(QString::fromLatin1(name)); }
    void setProperty(const char *name, const QVariant &v) { props.insert(QString::fromLatin1(name), v); }
    QString toolTip() const { return tip; }
    void setToolTip(const QString &t) { tip = t; }
    void setStatusTip(const QString &t) { status = t; }
    void setEnabled(bool e) { enabled = e; }
    bool isChecked() const { return checked; }
};

}   // namespace

void TestCommandGate::sendingRegionsNeedsACubeInTheGroup()
{
    // No cube linked: both commands are greyed, even with regions and a selection,
    // and the tooltip says how to link one.
    for (const bool selectedOnly : { true, false }) {
        const Gate none = sendRegionsToLinkedCube(/*cubeLinked=*/false, selectedOnly, 3, true);
        QVERIFY(!none.enabled);
        QVERIFY(none.reason.contains(QStringLiteral("Link Views")));
        QVERIFY(none.reason.contains(QStringLiteral("Linked")));
        // With a cube in the group they run.
        QVERIFY(sendRegionsToLinkedCube(true, selectedOnly, 3, true).enabled);
    }
}

void TestCommandGate::sendAllIsGreyWithoutRegionsAndSelectedWithoutSelection()
{
    const Gate noRegions = sendRegionsToLinkedCube(true, /*selectedOnly=*/false, 0, false);
    QVERIFY(!noRegions.enabled);
    QVERIFY(noRegions.reason.contains(QStringLiteral("no regions")));
    // Send All does not need a selection.
    QVERIFY(sendRegionsToLinkedCube(true, false, 2, /*haveSelection=*/false).enabled);

    const Gate noSelection = sendRegionsToLinkedCube(true, /*selectedOnly=*/true, 2, false);
    QVERIFY(!noSelection.enabled);
    QVERIFY(noSelection.reason.contains(QStringLiteral("Select a region")));
}

void TestCommandGate::pvInLinkedCubeNeedsACubeAndALine()
{
    QVERIFY(!pvInLinkedCube(false, true).enabled);
    QVERIFY(pvInLinkedCube(false, true).reason.contains(QStringLiteral("Link Views")));
    const Gate noLine = pvInLinkedCube(true, false);
    QVERIFY(!noLine.enabled);
    QVERIFY(noLine.reason.contains(QStringLiteral("line")));
    QVERIFY(pvInLinkedCube(true, true).enabled);
    // Both missing: the way to get a cube is the first thing said.
    QVERIFY(pvInLinkedCube(false, false).reason.contains(QStringLiteral("Link Views")));
}

void TestCommandGate::polarisationToolsNeedQAndU()
{
    // A plain continuum image: nothing to compute from.
    const Gate none = needsStokesQU(false, false);
    QVERIFY(!none.enabled);
    QVERIFY(none.reason.contains(QStringLiteral("Q, U")));
    QVERIFY(none.reason.contains(QStringLiteral("Load Stokes Q/U/V Companions")));
    // One of the two is still not enough, and the missing one is named.
    const Gate onlyQ = needsStokesQU(true, false);
    QVERIFY(!onlyQ.enabled);
    QVERIFY(onlyQ.reason.contains(QStringLiteral("missing: U")));
    QVERIFY(needsStokesQU(true, true).enabled);
}

void TestCommandGate::fractionalPolarisationAlsoNeedsI()
{
    QVERIFY(!needsStokesIQU(false, true, true).enabled);
    QVERIFY(needsStokesIQU(false, true, true).reason.contains(QStringLiteral("missing: I")));
    QVERIFY(!needsStokesIQU(true, false, false).enabled);
    QVERIFY(needsStokesIQU(true, true, true).enabled);
}

void TestCommandGate::faradayRmNeedsThreePairs()
{
    // A plain image, or I, Q, U (one pair): not enough for a fit.
    QVERIFY(!faradayRm(1).enabled);
    const Gate onePair = faradayRm(3);
    QVERIFY(!onePair.enabled);
    QVERIFY(onePair.reason.contains(QStringLiteral("3 Q/U pairs")));
    QVERIFY(onePair.reason.contains(QStringLiteral("has 3")));
    // Layers added by hand carry no Stokes role, and the dialog lets the user pick
    // any layer as Q or U: six layers are enough.
    QVERIFY(faradayRm(kFaradayMinLayers).enabled);
}

void TestCommandGate::spectralIndexNeedsASecondLayer()
{
    QVERIFY(!spectralIndex(1).enabled);
    QVERIFY(spectralIndex(1).reason.contains(QStringLiteral("second layer")));
    QVERIFY(spectralIndex(2).enabled);
}

void TestCommandGate::applyingAGateKeepsTheOwnTooltip()
{
    FakeAction a;
    a.tip = QStringLiteral("Compute P = sqrt(Q^2 + U^2).");
    applyGate(&a, needsStokesQU(false, false));
    QVERIFY(!a.enabled);
    QCOMPARE(a.tip, needsStokesQU(false, false).reason);
    QCOMPARE(a.status, a.tip);
    // The companions arrive: the action is back, with its own sentence.
    applyGate(&a, needsStokesQU(true, true));
    QVERIFY(a.enabled);
    QCOMPARE(a.tip, QStringLiteral("Compute P = sqrt(Q^2 + U^2)."));
    // And grey again keeps that sentence for later.
    applyGate(&a, needsStokesQU(true, false));
    applyGate(&a, allow());
    QCOMPARE(a.tip, QStringLiteral("Compute P = sqrt(Q^2 + U^2)."));
}

void TestCommandGate::aToggleThatIsOnStaysClickable()
{
    // The vector overlay is on and the Q layer is removed: the toggle must stay
    // clickable, or the overlay could not be switched off.
    FakeAction a;
    a.tip = QStringLiteral("Overlay polarization vectors.");
    a.checked = true;
    applyGate(&a, needsStokesQU(false, true), /*keepOn=*/true);
    QVERIFY(a.enabled);
    a.checked = false;
    applyGate(&a, needsStokesQU(false, true), /*keepOn=*/true);
    QVERIFY(!a.enabled);
}
