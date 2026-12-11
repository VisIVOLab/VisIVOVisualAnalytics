#ifndef COMMAND_GATE_H
#define COMMAND_GATE_H
// CommandGate.h
// When a command of the image window can run, and what to tell the user when it
// cannot (issue #858).
//
// The rule of the app: a command that cannot run is greyed and its tooltip says
// what it needs (Extract Spectrum, Show Catalogue Overlay). These commands were
// left enabled and answered a click with a line in the status bar, bottom-left,
// so the click looked dead: the linked-cube commands with no cube in the Link
// Views group, and the polarisation tools on a plain continuum image.
//
// Pure logic, no widgets: the window reads its state, asks the rule, and applies
// the answer to the QAction with applyGate() below. Unit-tested in
// tests/test_command_gate.cpp.

#include <QString>
#include <QStringList>
#include <QVariant>

namespace CommandGate {

/// The answer for one command: may it run, and if not, the sentence that goes on
/// its tooltip (what it needs, and how to get it).
struct Gate
{
    bool enabled{ true };
    QString reason;   ///< empty when enabled
};

inline Gate allow()
{
    return {};
}

inline Gate deny(const QString &reason)
{
    Gate g;
    g.enabled = false;
    g.reason = reason;
    return g;
}

// ── Linked cube ─────────────────────────────────────────────────────────────

/// How to get a cube into the group: the words on the tooltip of every linked-cube command.
inline QString needLinkedCube()
{
    return QStringLiteral(
            "Needs a cube window with Link Views on: turn on Linked in the cube window "
            "(and Link Views here, Tools ▸ Views, to keep the two in step).");
}

/// Send Selected Region / Send All Regions to Linked Cube.
/// @p regionCount counts the regions of the list; @p haveSelection says one is selected.
inline Gate sendRegionsToLinkedCube(bool cubeLinked, bool selectedOnly, int regionCount,
                                    bool haveSelection)
{
    if (!cubeLinked)
        return deny(needLinkedCube());
    if (selectedOnly)
        return haveSelection ? allow()
                             : deny(QStringLiteral("Select a region first (click it on the image)."));
    return regionCount > 0 ? allow() : deny(QStringLiteral("There are no regions to send: draw one first."));
}

/// Extract PV in Linked Cube, and the "PV in linked cube" button of Profile Along Path:
/// both cut along the selected line, in the cubes of the group.
inline Gate pvInLinkedCube(bool cubeLinked, bool lineSelected)
{
    if (!cubeLinked)
        return deny(needLinkedCube());
    return lineSelected ? allow()
                        : deny(QStringLiteral("Select a line or polyline region first: its vertices "
                                              "are the path of the PV cut."));
}

// ── Polarisation ────────────────────────────────────────────────────────────

inline QString loadCompanionsHint()
{
    return QStringLiteral("load them first with Tools ▸ Polarisation ▸ Load Stokes Q/U/V Companions.");
}

inline QString missingStokes(bool haveQ, bool haveU, bool haveI = true)
{
    QStringList missing;
    if (!haveI)
        missing << QStringLiteral("I");
    if (!haveQ)
        missing << QStringLiteral("Q");
    if (!haveU)
        missing << QStringLiteral("U");
    return missing.join(QStringLiteral(", "));
}

/// Polarisation vectors, P, PA and debiased P: they read the Stokes Q and U layers.
inline Gate needsStokesQU(bool haveQ, bool haveU)
{
    if (haveQ && haveU)
        return allow();
    return deny(QStringLiteral("Needs the Stokes Q and U layers of this image (missing: %1); %2")
                        .arg(missingStokes(haveQ, haveU), loadCompanionsHint()));
}

/// Fractional polarisation P/I: Stokes I, Q and U.
inline Gate needsStokesIQU(bool haveI, bool haveQ, bool haveU)
{
    if (haveI && haveQ && haveU)
        return allow();
    return deny(QStringLiteral("Needs the Stokes I, Q and U layers of this image (missing: %1); %2")
                        .arg(missingStokes(haveQ, haveU, haveI), loadCompanionsHint()));
}

/// The Faraday RM fit takes at least three (Q, U, frequency) triplets: six layers.
/// Its dialog lets the user pick any layer as Q or U, so layers added by hand
/// (which carry no Stokes role) count: the rule is the number of layers, the
/// same one the tool applies when it opens.
inline constexpr int kFaradayMinLayers = 6;

inline Gate faradayRm(int layerCount)
{
    if (layerCount >= kFaradayMinLayers)
        return allow();
    return deny(QStringLiteral("Needs at least 3 Q/U pairs at different frequencies (6 layers); "
                               "this window has %1. Load the Stokes companions "
                               "(Tools \u25b8 Polarisation) and add the Q and U layers of more "
                               "frequencies with \"Add layer\" in the left dock.")
                        .arg(layerCount));
}

/// The spectral index compares two layers at different frequencies.
inline Gate spectralIndex(int layerCount)
{
    if (layerCount >= 2)
        return allow();
    return deny(QStringLiteral("Needs a second layer at another frequency: add one with \"Add layer\" in the left dock."));
}

// ── Applying a gate ─────────────────────────────────────────────────────────

/// Greys @p action and puts the reason on its tooltip and status tip, or gives it
/// back its own tooltip. The tooltip the action had when first gated is kept as a
/// property, so the Tools menu and Inspector > Analysis (both built from the same
/// action) say the same thing. @p keepOn leaves a checked toggle clickable, so a
/// tool that is on can always be turned off.
template <class Action>
void applyGate(Action *action, const Gate &gate, bool keepOn = false)
{
    if (!action)
        return;
    static const char *const kBase = "commandGateBaseTip";
    if (!action->property(kBase).isValid())
        action->setProperty(kBase, action->toolTip());
    const bool enabled = gate.enabled || (keepOn && action->isChecked());
    const QString tip = enabled ? action->property(kBase).toString() : gate.reason;
    action->setEnabled(enabled);
    action->setToolTip(tip);
    action->setStatusTip(tip);
}

}   // namespace CommandGate

#endif   // COMMAND_GATE_H
