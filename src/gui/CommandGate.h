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

#include <cmath>
#include <vector>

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

/// The words on the tooltip of every linked-cube command: what is missing from the
/// Link Views group, which is a cube window with Linked on AND this image with Link
/// Views on, as the Link Views reference describes it.
inline QString needLinkedCube()
{
    return QStringLiteral(
            "Needs a cube window with Linked on: open the cube and switch on Linked in its "
            "window (cube window \u25b8 Linked).");
}

inline QString needImageLinkViews()
{
    return QStringLiteral(
            "Needs Link Views on in this window too (Tools \u25b8 Views \u25b8 Link Views), "
            "to join the cube's Link Views group.");
}

/// @p cubeLinked: a cube window has Linked on. @p imageLinked: this window has Link Views on.
inline Gate linkedGroup(bool cubeLinked, bool imageLinked)
{
    if (!cubeLinked)
        return deny(needLinkedCube());
    if (!imageLinked)
        return deny(needImageLinkViews());
    return allow();
}

/// Send Selected Region / Send All Regions to Linked Cube.
/// @p regionCount counts the regions of the list; @p haveSelection says one is selected.
inline Gate sendRegionsToLinkedCube(bool cubeLinked, bool imageLinked, bool selectedOnly,
                                    int regionCount, bool haveSelection)
{
    const Gate group = linkedGroup(cubeLinked, imageLinked);
    if (!group.enabled)
        return group;
    if (selectedOnly)
        return haveSelection ? allow()
                             : deny(QStringLiteral("Select a region first (click it on the image)."));
    return regionCount > 0 ? allow() : deny(QStringLiteral("There are no regions to send: draw one first."));
}

/// Extract PV in Linked Cube, and the "PV in linked cube" button of Profile Along Path:
/// both cut along the selected line, in the cubes of the group.
inline Gate pvInLinkedCube(bool cubeLinked, bool imageLinked, bool lineSelected)
{
    const Gate group = linkedGroup(cubeLinked, imageLinked);
    if (!group.enabled)
        return group;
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

/// The wavelengths that count for spectralIndex: those of the layers that are files. A map
/// computed in the window (P, PA, P/I) has no header to read, and its NaN would otherwise
/// read as "a layer whose frequency the user can type" (#920).
inline std::vector<double> fileLayerWavelengths(const QStringList &layerPaths,
                                                const std::vector<double> &wavelengths)
{
    std::vector<double> out;
    for (int i = 0; i < layerPaths.size() && i < static_cast<int>(wavelengths.size()); ++i)
        if (!layerPaths.at(i).isEmpty())
            out.push_back(wavelengths[static_cast<std::size_t>(i)]);
    return out;
}

/// The spectral index compares two layers at two frequencies. The dialog lets the user type
/// both, so two layers whose headers give none are enough (#920); the headers only prefill it.
/// @p wavelengthsMetres has one entry per layer, NaN where the layer's header gives no
/// wavelength or frequency (WAVELENG, or a FREQ/WAVE spectral axis). What the headers do rule
/// out is a window whose layers all say the same frequency (the Stokes companions share the
/// base's): there is no index to take. @p unreadHeaders counts the layers whose header has not
/// arrived yet (read on a worker thread): the answer waits for them, and the tooltip says the
/// frequencies are being read.
inline Gate spectralIndex(const std::vector<double> &wavelengthsMetres, int unreadHeaders = 0)
{
    const int layers = static_cast<int>(wavelengthsMetres.size());
    int known = 0;
    bool distinct = false;
    double first = 0.0;
    for (const double w : wavelengthsMetres) {
        if (!std::isfinite(w) || w <= 0.0)
            continue;
        if (known++ == 0)
            first = w;
        else if (std::abs(w - first) > 1e-6 * first)
            distinct = true;
    }
    if (distinct)
        return allow();
    // Headers still on their way: the answer is not known yet, so say so.
    if (unreadHeaders > 0)
        return deny(QStringLiteral("Reading layer frequencies\u2026"));
    if (layers < 2)
        return deny(QStringLiteral(
                "Needs two layers of the same field: add a second map with \"Add layer\" in "
                "the left dock."));
    // A layer without a frequency in its header: the user types it in the dialog.
    if (known < layers)
        return allow();
    return deny(QStringLiteral(
                        "Needs two layers at different frequencies (a WAVELENG header or a "
                        "frequency axis): all %1 here are at the same one (the Stokes "
                        "companions share the base image's). Add a layer of the same "
                        "field at another frequency with \"Add layer\" in the left dock.")
                        .arg(layers));
}

// ── What the data has (issue #860) ──────────────────────────────────────────
//
// A tool that needs a property of the image (a sky frame, a backend copy of the
// file, two layers) is greyed when the image lacks it, and its tooltip says which
// property and how to get it. These were answered by a message box after the click.

/// The tools that read the file on the backend (noise, fits, LTE, profiles).
inline Gate needsBackendDataset(bool onBackend)
{
    if (onBackend)
        return allow();
    return deny(QStringLiteral("Needs the image open on a backend: this tool reads the file there."));
}

/// The tools that place things by sky position (catalogues, cross-match, VLKB).
/// @p hasSky: the header has celestial axes (a plain pixel image or a time x
/// frequency plane has none).
inline Gate needsSkyAxes(bool hasSky)
{
    if (hasSky)
        return allow();
    return deny(QStringLiteral("Needs celestial coordinates: this image has no sky axes in its "
                               "header, so a position on the sky cannot be placed on it."));
}

/// Swipe, Step and Blend compare layers: they need two.
inline Gate needsTwoLayers(int layerCount, const QString &what)
{
    if (layerCount >= 2)
        return allow();
    return deny(QStringLiteral("%1 compares layers and needs at least two: add another with "
                               "\"Add layer\" in the left dock.")
                        .arg(what));
}

// ── CO Isotopologues (LTE), issue #885 ───────────────────────────────────────

/// The LTE analysis reads two lines (¹³CO and C¹⁸O): the session has to hold at least
/// two inputs, cubes or line maps (visivo::lte::countInputs). @p inputs is that count.
inline Gate lteInputs(int inputs)
{
    if (inputs >= 2)
        return allow();
    return deny(QStringLiteral("Needs \u00b9\u00b3CO and C\u00b9\u2078O cubes, or their "
                               "integrated maps in K km/s, open in this session."));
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

// ── Tool clarity (issue #863) ───────────────────────────────────────────────

/// Gaussian components: Fit needs a map to fit and an area region to fit inside.
/// @p haveMap: the window has a map the tool can read; @p noMapReason says what is
/// missing when it has not. @p haveAreaRegion: the selected region has an area (box,
/// circle, ellipse, polygon), as ImageFitRegions.h's fitRegionOf() decides.
inline Gate imageFitRun(bool haveMap, const QString &noMapReason, bool haveAreaRegion)
{
    if (!haveMap)
        return deny(noMapReason.isEmpty() ? QStringLiteral("There is no map to fit.")
                                          : noMapReason);
    if (!haveAreaRegion)
        return deny(QStringLiteral("Needs an area region: draw a box, circle, ellipse or "
                                   "polygon on the image and select it (step 1). The fit runs "
                                   "inside it."));
    return allow();
}

/// The HI mass of a region: the map shown has to be an HI flux (Jy/beam km/s, Jy km/s
/// and the like, of the 21-cm line). @p applies is visivo::flux::hiMassApplies() of the
/// shown unit; @p shownUnit the unit as shown, for the reason.
inline QString needHiFluxMap()
{
    return QStringLiteral("Needs a map of HI flux integrated over velocity (a moment 0 in "
                          "Jy/beam km/s or Jy km/s). The mass assumes the HI 21-cm line.");
}

/// @p beamMissing: the unit is per beam and the header gives no beam (BMAJ/BMIN), so the
/// flux, and the mass with it, cannot be computed.
inline Gate hiMass(bool applies, const QString &shownUnit, bool beamMissing = false)
{
    if (applies && beamMissing)
        return deny(QStringLiteral("Needs the beam (BMAJ/BMIN): the map is per beam and its "
                                   "header gives none, so the flux has no scale."));
    if (applies)
        return allow();
    const QString unit = shownUnit.trimmed();
    return deny(unit.isEmpty() ? needHiFluxMap()
                               : needHiFluxMap() + QStringLiteral(" The map shown is in %1.").arg(unit));
}

}   // namespace CommandGate

#endif   // COMMAND_GATE_H
