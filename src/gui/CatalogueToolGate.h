#ifndef CATALOGUE_TOOL_GATE_H
#define CATALOGUE_TOOL_GATE_H
// CatalogueToolGate.h
// The particle / catalogue window's tool table and its availability gate, as
// pure inline logic (issue #684).
//
// The cube and image windows each have ONE table of their tools that feeds the
// Tools menu and Inspector > Analysis (vtkWindowCube::cubeTools(),
// vtkWindowImage::imageTools()). This window's tools were thirty lines of
// menu->addAction() inside the constructor, with the cosmology calculator and
// "Add another quantity" repeated as buttons in the left dock, so the right dock
// had only the filters and a tool could exist on one surface and not another.
//
// Here the table is the ORDER and the GROUPS of the tools (what an astronomer is
// trying to do), and the gate says which of them make sense for the data that is
// on screen: a SubFind object tool is not offered on a plain catalogue, the unplaced
// sources are listed only when there are some, the region diagnostics need a
// Cartesian table open on the backend. The window maps a Tool to its QAction and
// applies the decision (visible / enabled); the Tools menu and the Inspector then
// follow the action, as they do in the other viewers.
//
// No Qt widgets, no VTK: unit-tested in tests/test_catalogue_tool_gate.cpp.

#include <QString>

#include <array>
#include <cstddef>

namespace CatalogueToolGate {

enum class Tool {
    // Selection
    Filters,                ///< reveals the filter list in Inspector > Analysis
    SelectionDiagnostics,
    // Quantities (linked panes of the same particles)
    AddQuantity,
    CompareQuantities,
    ObjectMaps,
    RestoreComparison,
    // Cosmology
    CosmologyCalculator,
    UnplacedSources,
    // Simulation
    PhaseDiagram,
    SmoothedSlice,
    VelocityField,
    CopyRegion,
    TreatAsParticles,
    // SubFind objects
    ObjectProfiles,
    ObjectStarFormation,
    ObjectProperties,
    // Black holes
    BlackHoleHistory,
    // Views
    OpenInVrHeadset,
};

inline constexpr std::size_t kToolCount = static_cast<std::size_t>(Tool::OpenInVrHeadset) + 1;

struct Entry
{
    Tool tool;
    const char16_t *group;
};

/// THE list, in the order the Tools menu and the Inspector show it, with each
/// tool's group. A tool added here is on both surfaces; one left out is on
/// neither.
inline constexpr std::array<Entry, kToolCount> kTable{ {
        { Tool::Filters, u"Selection" },
        { Tool::SelectionDiagnostics, u"Selection" },
        { Tool::AddQuantity, u"Quantities" },
        { Tool::CompareQuantities, u"Quantities" },
        { Tool::ObjectMaps, u"Quantities" },
        { Tool::RestoreComparison, u"Quantities" },
        { Tool::CosmologyCalculator, u"Cosmology" },
        { Tool::UnplacedSources, u"Cosmology" },
        { Tool::PhaseDiagram, u"Simulation" },
        { Tool::SmoothedSlice, u"Simulation" },
        { Tool::VelocityField, u"Simulation" },
        { Tool::CopyRegion, u"Simulation" },
        { Tool::TreatAsParticles, u"Simulation" },
        { Tool::ObjectProfiles, u"SubFind objects" },
        { Tool::ObjectStarFormation, u"SubFind objects" },
        { Tool::ObjectProperties, u"SubFind objects" },
        { Tool::BlackHoleHistory, u"Black holes" },
        { Tool::OpenInVrHeadset, u"Views" },
} };

inline QString groupOf(Tool tool)
{
    for (const Entry &e : kTable)
        if (e.tool == tool)
            return QString::fromUtf16(e.group);
    return {};
}

/// The tools whose parameters are a block of the right Inspector's Parameters tab while
/// the tool is on (issue #685): the four diagnostics of SimulationDiagnosticsDialog, with a
/// result window of their own, and the smoothed slice / cube and the velocity field (issue
/// #818), whose result is the product the main window opens. Their action is checkable and
/// follows the block.
/// Every other tool is a command, a dialog of several steps, or a toggle without
/// parameters.
inline constexpr bool hasParameterBlock(Tool tool)
{
    return tool == Tool::SelectionDiagnostics || tool == Tool::PhaseDiagram
            || tool == Tool::ObjectProfiles || tool == Tool::ObjectStarFormation
            || tool == Tool::SmoothedSlice || tool == Tool::VelocityField;
}

/// What the window knows about the data and the screen, as plain numbers.
struct Inputs
{
    /// The rows are simulation particles (a point table), not a catalogue of objects.
    bool pointTable{ false };
    /// The table is open on the backend (it has a dataset there).
    bool datasetOpen{ false };
    /// The coordinates are Cartesian (X/Y/Z), not RA/Dec/redshift.
    bool cartesian{ false };
    /// A SubFind group or subhalo catalogue.
    bool subfind{ false };
    /// Sources left out of the scene for want of a distance.
    int unplacedCount{ 0 };
    /// The three-quantity preset can run (the table has density, temperature and
    /// the sound speed is derivable); decided by the pane presets.
    bool compareQuantitiesReady{ false };
    /// The three projected maps of an object can run.
    bool objectMapsReady{ false };
    /// This table was compared in two or more panes before, and the window is
    /// back to one.
    bool comparisonToRestore{ false };
    /// The table can be read as particles AND something is there to open it again
    /// (File > Open's windows), not a timeline step's or a SKAVA result's.
    bool particleChoiceReady{ false };
    /// The rows are the black-hole particles of a snapshot (Gadget type 5) and carry their IDs.
    bool blackHoleTable{ false };
};

struct Decision
{
    bool visible{ true };
    bool enabled{ true };
};

/// Whether @p tool is offered, and whether it may run, for @p in.
///
/// Four tools are never greyed although they can fail for want of a column or a
/// dataset: the phase diagram, the smoothed slice, the velocity field and the
/// copied region. A native macOS menu shows no tooltip for a greyed entry, so
/// they stay clickable and say why in a message (their reason is the window's:
/// it names the missing column).
inline Decision decide(Tool tool, const Inputs &in)
{
    Decision d;
    switch (tool) {
    case Tool::SelectionDiagnostics:
        d.enabled = in.cartesian && in.datasetOpen;
        break;
    case Tool::AddQuantity:
        d.enabled = in.pointTable && in.datasetOpen;
        break;
    case Tool::CompareQuantities:
        d.enabled = in.pointTable && in.datasetOpen && in.compareQuantitiesReady;
        break;
    case Tool::ObjectMaps:
        d.enabled = in.pointTable && in.datasetOpen && in.objectMapsReady;
        break;
    case Tool::RestoreComparison:
        d.enabled = in.pointTable && in.datasetOpen && in.comparisonToRestore;
        break;
    case Tool::UnplacedSources:
        d.enabled = in.unplacedCount > 0;
        break;
    case Tool::TreatAsParticles:
        d.enabled = in.particleChoiceReady;
        break;
    case Tool::ObjectProfiles:
    case Tool::ObjectStarFormation:
    case Tool::ObjectProperties:
        // Listed in SubFind windows only: no state would ever make them apply
        // to a plain catalogue.
        d.visible = in.subfind;
        break;
    case Tool::BlackHoleHistory:
        // Listed on black-hole tables only; clickable without a pick (the window lists the
        // black holes of the logs), and the reason it cannot run is said in a message.
        d.visible = in.blackHoleTable;
        break;
    case Tool::Filters:
    case Tool::CosmologyCalculator:
    case Tool::PhaseDiagram:
    case Tool::SmoothedSlice:
    case Tool::VelocityField:
    case Tool::CopyRegion:
    case Tool::OpenInVrHeadset:
        break;
    }
    return d;
}

/// "Unplaced Sources (12)…" — the count rides on the label, where the left
/// dock's button used to carry it, so the Tools menu and the Inspector show it.
inline QString unplacedLabel(int count)
{
    return count > 0 ? QStringLiteral("Unplaced Sources (%L1)…").arg(count)
                     : QStringLiteral("Unplaced Sources…");
}

}   // namespace CatalogueToolGate

#endif   // CATALOGUE_TOOL_GATE_H
