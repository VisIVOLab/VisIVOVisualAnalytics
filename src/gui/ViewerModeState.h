#ifndef ViewerModeState_h
#define ViewerModeState_h

// ViewerModeState.h
// Which of the image viewer's mutually exclusive modes is the one on screen.
//
// Pan, Probe, Region, Ruler and Annotate cannot be on at once: arming one
// disarms the others. But the "off" is done by four different code paths — an
// action group, a setter that unchecks its neighbours, a placement flag cleared
// at the end of a click — and any of them can be reached from the menu, the
// command palette, or another mode's cleanup.
//
// Rather than keep a fifth copy of the state and hope it agrees with the other
// four, the strip DERIVES what to show from them. The derivation is this
// function, in a header with no widgets in it, so the precedence — the answer
// to "what if two are somehow on at once" — can be tested directly.

#include <QAction>
#include <QActionGroup>
#include <QObject>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <vector>

namespace visivo {

enum class ViewerModeKind
{
    Pan = 0,
    Probe,
    Region,
    Ruler,
    Annotate,
};

/// The mode to display, given what is armed.
///
/// The order is not a preference: it is the order `toggleProbeFreeze()`
/// dispatches a click in — annotation placement first, then a measurement, then
/// a region, then the probe. If two flags ever say "on", the strip has to name
/// the one that will actually consume the next click; naming the other is worse
/// than naming nothing, because the user acts on it. Pan is what is left when
/// nothing is armed.
///
/// Keep this in step with that handler: it is the definition, not a copy of it.
inline ViewerModeKind viewerModeFor(bool regionArmed, bool measurementArmed,
                                    bool annotationPlacing, bool probeActive)
{
    if (annotationPlacing)
        return ViewerModeKind::Annotate;
    if (measurementArmed)
        return ViewerModeKind::Ruler;
    if (regionArmed)
        return ViewerModeKind::Region;
    if (probeActive)
        return ViewerModeKind::Probe;
    return ViewerModeKind::Pan;
}

/// A tool that takes the pointer: arming one turns off the one before (#947). The ones that
/// are not here stack by design (display toggles) or run once (commands).
enum class PointerTool
{
    Probe,
    Box,
    Circle,
    Polygon,
    Annulus,
    Point,
    Line,
    Polyline,
    ProfileLine,   ///< Profile, drawing a straight line (Inspector > Parameters > Draw = Line)
    ProfilePath,   ///< Profile, drawing a path of several points (Draw = Polyline)
    VlkbPick,  ///< the rectangle of a VLKB catalogue overlay
};

/// What the armed tool wants the user to do, in one line: the text of the mode strip's hint
/// and of the prompt over the image. The measurement and annotation tools word theirs by the
/// point that is next, so they are not in this table.
inline QString pointerToolHint(PointerTool tool)
{
    switch (tool) {
    case PointerTool::Probe:
        return QStringLiteral("move over the image \u00b7 click to freeze");
    case PointerTool::Box:
    case PointerTool::Circle:
    case PointerTool::Annulus:
        return QStringLiteral("drag on the image");
    case PointerTool::Polygon:
        return QStringLiteral("click each vertex \u00b7 double-click to close");
    case PointerTool::Polyline:
        return QStringLiteral("Path: click points, double-click to finish");
    case PointerTool::Point:
        return QStringLiteral("click a pixel");
    case PointerTool::Line:
        return QStringLiteral("drag a line on the image");
    case PointerTool::ProfileLine:
        // One gesture per draw mode: a drag, or clicks that a double-click ends. Naming both
        // told a user drawing a line that a double-click did something.
        return QStringLiteral("Profile: drag a line on the image");
    case PointerTool::ProfilePath:
        return QStringLiteral("Profile: click points, double-click to finish");
    case PointerTool::VlkbPick:
        return QStringLiteral("drag a rectangle for that area, or click once for the whole image");
    }
    return {};
}

/// The same, short enough for the mode strip, which shares its row with the segments and is
/// often narrow (the full text is its tooltip and the prompt over the image).
inline QString pointerToolShortHint(PointerTool tool)
{
    switch (tool) {
    case PointerTool::Probe:
        return QStringLiteral("click to freeze");
    case PointerTool::Box:
    case PointerTool::Circle:
    case PointerTool::Annulus:
        return QStringLiteral("drag");
    case PointerTool::Polygon:
        return QStringLiteral("click the vertices");
    case PointerTool::Polyline:
        return QStringLiteral("Path: click points");
    case PointerTool::Point:
        return QStringLiteral("click a pixel");
    case PointerTool::Line:
        return QStringLiteral("drag a line");
    case PointerTool::ProfileLine:
        return QStringLiteral("Profile: drag a line");
    case PointerTool::ProfilePath:
        return QStringLiteral("Profile: click points");
    case PointerTool::VlkbPick:
        return QStringLiteral("drag a rectangle");
    }
    return {};
}

/// True when Esc leaves the tool. The probe is passive (it takes no click), so Esc keeps its
/// other uses while it is the only thing on.
inline bool pointerToolCancelsOnEsc(PointerTool tool)
{
    return tool != PointerTool::Probe;
}

/// True for the tools whose gesture starts on a press: a point, a line, a path, a profile.
/// A press that is only inside an existing region (not on its edge or a handle) belongs to the
/// new shape there, not to a move of the region (#947).
inline bool pointerToolStartsInsideRegions(PointerTool tool)
{
    return tool == PointerTool::Point || tool == PointerTool::Line
            || tool == PointerTool::Polyline || tool == PointerTool::ProfileLine
            || tool == PointerTool::ProfilePath;
}

/// The group that makes the pointer tools exclusive: any one of them, or none (clicking the
/// armed one turns it off). Each action keeps its own toggled() handler, which tears its mode
/// down; the group only guarantees that arming B unchecks A first. An action can belong to one
/// group, so a window builds ONE and adds every pointer tool to it.
inline QActionGroup *makePointerGroup(QObject *parent, std::initializer_list<QAction *> actions = {})
{
    auto *group = new QActionGroup(parent);
    group->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    for (QAction *action : actions) {
        if (!action)
            continue;
        action->setCheckable(true);
        group->addAction(action);
    }
    return group;
}

/// Add one more tool to a pointer group.
inline void addToPointerGroup(QActionGroup *group, QAction *action)
{
    if (!group || !action)
        return;
    action->setCheckable(true);
    group->addAction(action);
}

/// The tools of the cube window that take the pointer. The window builds its group from this
/// list (one switch maps each to its action, so a new entry cannot be left without one), and a
/// test pins what is in it: dropping the lasso or the 3-D pick fails there.
enum class CubePointerTool
{
    BoxRegion,
    CircleRegion,
    PolygonRegion,
    AnnulusRegion,
    PolylineRegion,
    ExtractSpectrum,   ///< the probe
    PvPath,
    KinematicLasso,    ///< acts in the 3-D view
    Pick3dSpectrum,    ///< acts in the 3-D view
};

inline constexpr std::array<CubePointerTool, 9> kCubePointerTools{
    CubePointerTool::BoxRegion,       CubePointerTool::CircleRegion,
    CubePointerTool::PolygonRegion,   CubePointerTool::AnnulusRegion,
    CubePointerTool::PolylineRegion,  CubePointerTool::ExtractSpectrum,
    CubePointerTool::PvPath,          CubePointerTool::KinematicLasso,
    CubePointerTool::Pick3dSpectrum,
};

/// The prompt over a view while a tool is armed: the hint and how to leave. One wording for
/// the 2-D window and the cube.
inline QString pointerToolPrompt(const QString &hint, bool escCancels = true)
{
    return escCancels && !hint.isEmpty() ? hint + QStringLiteral("  \u00b7  Esc cancels") : hint;
}

/// One way of writing a tool's hint on one line (a wording in a letter size), measured.
struct ToolHintLine
{
    int width;
    int height;
};

/// How a tool's hint is written and where its top goes.
struct ToolHintPlace
{
    int line;   ///< which ToolHintLine; -1 for the full words, wrapped in the normal size
    int top;
    int height;
    bool elided;   ///< the line is wider than the room: cut its end
};

/// Places a tool's hint over a view whose picture starts @p plotTop under the view's top edge,
/// with @p width for it left of the colour bar (all logical pixels), so that it covers none of
/// the picture (#1093). The full words, @p wrappedHeight tall at that width, when they fit
/// above the picture; else the first of @p lines (best first) that fits there on one line;
/// else the last one low enough, elided. With no room for any line: the last one (the
/// smallest) at the very top, covering as little as it can.
inline ToolHintPlace placeToolHint(int plotTop, int width, int wrappedHeight,
                                   const std::vector<ToolHintLine> &lines)
{
    constexpr int kAbovePlot = 2;
    const int room = plotTop - kAbovePlot;
    const auto at = [room](int line, int height, bool elided) {
        return ToolHintPlace{ line, std::max(0, room - height), height, elided };
    };
    if (wrappedHeight <= room || lines.empty())
        return at(-1, wrappedHeight, false);
    int low = static_cast<int>(lines.size()) - 1;
    bool found = false;
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        const ToolHintLine &l = lines[static_cast<std::size_t>(i)];
        if (l.height > room)
            continue;
        if (l.width <= width)
            return at(i, l.height, false);
        low = i;
        found = true;
    }
    const ToolHintLine &l = lines[static_cast<std::size_t>(low)];
    // Nothing fits above the picture: a lower hint that also shows all its words beats a cut one.
    return at(low, l.height, found || l.width > width);
}

/// @p text as it is when @p advance says it fits in @p width, else cut after the last whole word
/// that leaves room for an ellipsis. Empty when not even its first word does: a prompt is never
/// cut inside a word, so it is then not shown.
template <typename Advance>
inline QString elideAtWords(const QString &text, int width, Advance advance)
{
    if (advance(text) <= width)
        return text;
    const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int n = words.size() - 1; n > 0; --n) {
        QString kept = words.mid(0, n).join(QLatin1Char(' '));
        // No separator left hanging before the ellipsis.
        while (!kept.isEmpty() && QStringLiteral(" \u00b7-,:").contains(kept.back()))
            kept.chop(1);
        if (kept.isEmpty())
            break;
        const QString shown = kept + QChar(0x2026);
        if (advance(shown) <= width)
            return shown;
    }
    return {};
}

/// The 2-D table's tool that a cube pointer tool is, when the cube's tool is the same gesture
/// (a region shape, the probe): its hint is then read from pointerToolHint(), not copied. False
/// for the tools only the cube has.
inline bool cubeToPointerTool(CubePointerTool tool, PointerTool *out)
{
    switch (tool) {
    case CubePointerTool::BoxRegion:      *out = PointerTool::Box;      return true;
    case CubePointerTool::CircleRegion:   *out = PointerTool::Circle;   return true;
    case CubePointerTool::PolygonRegion:  *out = PointerTool::Polygon;  return true;
    case CubePointerTool::AnnulusRegion:  *out = PointerTool::Annulus;  return true;
    case CubePointerTool::PolylineRegion: *out = PointerTool::Polyline; return true;
    case CubePointerTool::ExtractSpectrum: *out = PointerTool::Probe;   return true;
    case CubePointerTool::PvPath:
    case CubePointerTool::KinematicLasso:
    case CubePointerTool::Pick3dSpectrum:
        break;
    }
    return false;
}

/// What the armed cube tool wants the user to do, in one line (the prompt over its view). The
/// gestures the 2-D window has come from its table; the PV path, the lasso and the 3-D pick
/// are the cube's own. Empty for the probe (Extract Spectrum), as in the 2-D window: it takes
/// no click, so it says nothing.
inline QString cubePointerToolHint(CubePointerTool tool)
{
    PointerTool shared{};
    if (cubeToPointerTool(tool, &shared))
        return shared == PointerTool::Probe ? QString() : pointerToolHint(shared);
    switch (tool) {
    case CubePointerTool::PvPath:
        return QStringLiteral("PV path: click points, double-click to finish");
    case CubePointerTool::KinematicLasso:
        return QStringLiteral("Drag to rotate \u00b7 double-click a source to select it "
                              "\u00b7 Shift adds, Alt subtracts");
    case CubePointerTool::Pick3dSpectrum:
        return QStringLiteral("click the cutting plane for the spectrum at that voxel");
    default:
        break;
    }
    return {};
}

/// The same, told what the PV tool does now (#1028): it draws a new path, or it edits the one a
/// diagram came from (Edit path), and the prompt must say which. Other tools: as above.
inline QString cubePointerToolHint(CubePointerTool tool, bool editingPvPath)
{
    if (tool == CubePointerTool::PvPath && editingPvPath)
        return QStringLiteral("PV path: drag a vertex or the path (Shift rotates) \u00b7 "
                              "double-click the path to add a vertex \u00b7 right-click a "
                              "vertex to remove it");
    return cubePointerToolHint(tool);
}

/// The short form of cubePointerToolHint(), for a view too small for the long one: the 2-D
/// table's where it has the gesture, else the cube's own. Empty for the tools of the 3-D view,
/// whose hint wraps.
inline QString cubePointerToolShortHint(CubePointerTool tool, bool editingPvPath = false)
{
    PointerTool shared{};
    if (cubeToPointerTool(tool, &shared))
        return shared == PointerTool::Probe ? QString() : pointerToolShortHint(shared);
    if (tool == CubePointerTool::PvPath)
        return editingPvPath ? QStringLiteral("PV path: drag to edit")
                             : QStringLiteral("PV path: click points");
    return {};
}

/// True when the prompt of a cube tool ends with "Esc cancels": the 2-D table's rule for the
/// gestures it has, always for the cube's own tools.
inline bool cubePointerToolCancelsOnEsc(CubePointerTool tool)
{
    PointerTool shared{};
    return !cubeToPointerTool(tool, &shared) || pointerToolCancelsOnEsc(shared);
}

/// The lasso's "Refine on 2-D map" takes the slice pointer too, without being a tool of the
/// group: what it wants on the slice.
inline QString cubeLassoRefineHint()
{
    return QStringLiteral("Mask edit: click points on the channel map \u00b7 right-click to "
                          "close the polygon");
}
inline QString cubeLassoRefineShortHint()
{
    return QStringLiteral("Mask edit: click points");
}

/// True for the cube tools that act in the 3-D view; the others act on the 2-D slice (and, for
/// the region shapes, on a map of the sky plane).
inline bool cubePointerToolActsIn3d(CubePointerTool tool)
{
    return tool == CubePointerTool::KinematicLasso || tool == CubePointerTool::Pick3dSpectrum;
}

/// True when some action of the group other than `self` is checked. Asked from `self`'s
/// toggled(false): the group unchecks the old tool only after the new one is already checked,
/// so a tool that is switched off by arming another sees it here, and one the user switched off
/// by clicking it again does not. A tool whose off path destroys work (the kinematic lasso's
/// selection) uses it to suspend instead of close.
inline bool pointerToolDisplacedBy(const QActionGroup *group, const QAction *self)
{
    if (!group)
        return false;
    for (const QAction *other : group->actions())
        if (other != self && other->isChecked())
            return true;
    return false;
}

}   // namespace visivo

#endif   // ViewerModeState_h
