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

#include <limits>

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
        const Gate none = sendRegionsToLinkedCube(/*cubeLinked=*/false, /*imageLinked=*/true,
                                                  selectedOnly, 3, true);
        QVERIFY(!none.enabled);
        QVERIFY(none.reason.contains(QStringLiteral("cube window with Linked on")));
        // A cube in the group, but this window not: the tooltip says that instead.
        const Gate notHere = sendRegionsToLinkedCube(true, /*imageLinked=*/false, selectedOnly, 3, true);
        QVERIFY(!notHere.enabled);
        QVERIFY(notHere.reason.contains(QStringLiteral("Link Views on in this window")));
        // With both ends in the group they run.
        QVERIFY(sendRegionsToLinkedCube(true, true, selectedOnly, 3, true).enabled);
    }
}

void TestCommandGate::sendAllIsGreyWithoutRegionsAndSelectedWithoutSelection()
{
    const Gate noRegions = sendRegionsToLinkedCube(true, true, /*selectedOnly=*/false, 0, false);
    QVERIFY(!noRegions.enabled);
    QVERIFY(noRegions.reason.contains(QStringLiteral("no regions")));
    // Send All does not need a selection.
    QVERIFY(sendRegionsToLinkedCube(true, true, false, 2, /*haveSelection=*/false).enabled);

    const Gate noSelection = sendRegionsToLinkedCube(true, true, /*selectedOnly=*/true, 2, false);
    QVERIFY(!noSelection.enabled);
    QVERIFY(noSelection.reason.contains(QStringLiteral("Select a region")));
}

void TestCommandGate::pvInLinkedCubeNeedsACubeAndALine()
{
    QVERIFY(!pvInLinkedCube(false, true, true).enabled);
    QVERIFY(pvInLinkedCube(false, true, true).reason.contains(QStringLiteral("Linked on")));
    QVERIFY(!pvInLinkedCube(true, false, true).enabled);
    const Gate noLine = pvInLinkedCube(true, true, false);
    QVERIFY(!noLine.enabled);
    QVERIFY(noLine.reason.contains(QStringLiteral("line")));
    QVERIFY(pvInLinkedCube(true, true, true).enabled);
    // Both missing: the way to get a cube is the first thing said.
    QVERIFY(pvInLinkedCube(false, false, false).reason.contains(QStringLiteral("Linked on")));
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

void TestCommandGate::spectralIndexNeedsTwoFrequencies()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    // Fewer than two layers: nothing to compare.
    QVERIFY(!spectralIndex({}).enabled);
    QVERIFY(!spectralIndex({ 0.21 }).enabled);
    // I, Q, U at one frequency (the Stokes companions): not a spectral index.
    const Gate stokes = spectralIndex({ 0.21, 0.21, 0.21 });
    QVERIFY(!stokes.enabled);
    QVERIFY(stokes.reason.contains(QStringLiteral("different frequencies")));
    QVERIFY(stokes.reason.contains(QStringLiteral("all 3")));
    // Two maps whose headers give no frequency still reach the dialog, where the user types
    // them (#920); so does one with a header and one without.
    QVERIFY(spectralIndex({ nan, nan }).enabled);
    QVERIFY(spectralIndex({ 0.21, nan }).enabled);
    // A map computed in the window (P, PA, P/I) has no file: it is not a layer whose frequency
    // the user could type, so I/Q/U plus computed maps stay refused.
    const QStringList paths{ QStringLiteral("/d/i.fits"), QStringLiteral("/d/q.fits"),
                             QStringLiteral("/d/u.fits"), QString(), QString() };
    const std::vector<double> lambdas{ 0.21, 0.21, 0.21, nan, nan };
    QCOMPARE(int(fileLayerWavelengths(paths, lambdas).size()), 3);
    QVERIFY(!spectralIndex(fileLayerWavelengths(paths, lambdas)).enabled);
    // Headers still being read: unknown for now, and the tooltip says so.
    const Gate reading = spectralIndex({ 0.21, nan }, /*unreadHeaders=*/1);
    QVERIFY(!reading.enabled);
    QVERIFY(reading.reason.contains(QStringLiteral("Reading layer frequencies")));
    // Once two known frequencies differ it runs, whatever is still being read.
    QVERIFY(spectralIndex({ 0.21, 0.30, nan }, 1).enabled);
    // Two layers at different frequencies, wherever they are in the list.
    QVERIFY(spectralIndex({ 0.21, 0.30 }).enabled);
    QVERIFY(spectralIndex({ nan, 0.21, 0.21, 0.30 }).enabled);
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

void TestCommandGate::dataNeedsSaySkyBackendAndLayers()
{
    // Issue #860: a tool that needs a property of the image is greyed, with the property named.
    QVERIFY(needsSkyAxes(true).enabled);
    const Gate noSky = needsSkyAxes(false);
    QVERIFY(!noSky.enabled);
    QVERIFY(noSky.reason.contains(QStringLiteral("sky")));
    QVERIFY(needsBackendDataset(true).enabled);
    const Gate noBackend = needsBackendDataset(false);
    QVERIFY(!noBackend.enabled);
    QVERIFY(noBackend.reason.contains(QStringLiteral("backend")));
    // Swipe, Step and the additive blend compare layers: two at least, and the tooltip
    // names the mode.
    QVERIFY(needsTwoLayers(2, QStringLiteral("Swipe")).enabled);
    const Gate one = needsTwoLayers(1, QStringLiteral("Swipe"));
    QVERIFY(!one.enabled);
    QVERIFY(one.reason.startsWith(QStringLiteral("Swipe")));
    QVERIFY(!needsTwoLayers(0, QStringLiteral("Step")).enabled);
}

void TestCommandGate::lteNeedsTwoInputsAndSaysWhichOnes()
{
    using namespace CommandGate;
    QVERIFY(!lteInputs(0).enabled);
    QVERIFY(!lteInputs(1).enabled);
    QVERIFY(lteInputs(2).enabled);
    QVERIFY(lteInputs(5).enabled);
    const Gate g = lteInputs(1);
    QVERIFY(g.reason.startsWith(QStringLiteral("Needs ")));
    QVERIFY(g.reason.endsWith(QStringLiteral("open in this session.")));
    QVERIFY(g.reason.contains(QStringLiteral("K km/s")));
    QVERIFY(lteInputs(2).reason.isEmpty());
}
