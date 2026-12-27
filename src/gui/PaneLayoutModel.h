#ifndef PANELAYOUTMODEL_H
#define PANELAYOUTMODEL_H

// Pure rules of the 1 / 2 / 4 pane grid the cube and the particle windows share
// (PaneGrid is the widget side). Header-only and free of Qt Widgets and VTK so the
// rules can be unit-tested: which slots a layout shows, which column a slot sits
// in, how the layout grows when a pane is added, and which slot a pane added next
// takes. Slots are numbered like the grid: 0 and 2 in the left column (top and
// bottom), 1 and 3 in the right one.

#include <QCryptographicHash>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>

namespace visivo::panes {

constexpr int kSlots = 4;

/// 1, 2 or 4; anything else reads as 1.
constexpr int normalisedCount(int panes)
{
    return (panes == 1 || panes == 2 || panes == 4) ? panes : 1;
}

/// The count the 1 / 2 / 4 toggle reads: while a pane fills the grid (maximised) it is the one
/// pane on screen, whatever layout it will go back to (#993).
constexpr int shownCount(int panes, bool maximised)
{
    return maximised ? 1 : normalisedCount(panes);
}

/// Whether a click on segment @p index (0: "1", 1: "2", 2: "4") of the toggle asks for a layout
/// although the toggle already shows it: the "1" of a maximised pane makes that pane the
/// window's single pane. Any other click on the segment shown does nothing new.
constexpr bool clickLeavesMaximise(bool maximised, int index) { return maximised && index == 0; }

/// The slots a layout shows. Two panes sit side by side in slots {0, 1}, or one
/// above the other in {0, 2} when the grid is narrow (@p stacked).
constexpr std::array<bool, kSlots> visibleSlots(int panes, bool stacked)
{
    panes = normalisedCount(panes);
    if (panes == 1)
        return { true, false, false, false };
    if (panes == 2)
        return stacked ? std::array<bool, kSlots>{ true, false, true, false }
                       : std::array<bool, kSlots>{ true, true, false, false };
    return { true, true, true, true };
}

/// Whether two panes sit one above the other. A grid narrower than this many pixels (or,
/// while the grid has not been laid out yet, a window narrower than @ref kStackBelowWindow)
/// stacks them.
constexpr int kStackBelowGrid = 900;
constexpr int kStackBelowWindow = 1100;

/// @p gridWidth is the width the grid has once it is laid out, 0 while it is not (a grid
/// that was just built still has the default size of a new widget, which says nothing of
/// the window); then the window's width decides. A reopened window has to follow the
/// width it is shown in now, not the orientation it was saved in.
constexpr bool stackedForWidth(int gridWidth, int windowWidth)
{
    return gridWidth > 0 ? gridWidth < kStackBelowGrid : windowWidth < kStackBelowWindow;
}

constexpr bool inLeftColumn(int slot) { return slot == 0 || slot == 2; }

/// The layout one more pane needs: 1 -> 2 -> 4; 4 has no room for another.
constexpr int grownCount(int panes)
{
    panes = normalisedCount(panes);
    return panes == 1 ? 2 : 4;
}

constexpr bool canGrow(int panes) { return normalisedCount(panes) < 4; }

/// Whether the facet chips of the pane toolbar can be used: there has to be something to
/// link to (a second pane, or another window) and the Linked master has to be on.
constexpr bool linkChipsEnabled(bool hasTargets, bool linkedOn) { return hasTargets && linkedOn; }

/// The first free slot a new pane takes in @p visible, or -1 when every visible
/// slot is taken. @p taken[i] is true when slot i already holds a view.
constexpr int firstFreeSlot(const std::array<bool, kSlots> &visible,
                            const std::array<bool, kSlots> &taken)
{
    for (int i = 0; i < kSlots; ++i)
        if (visible[i] && !taken[i])
            return i;
    return -1;
}

/// What a pane holds, as far as a newly computed 2-D map is concerned, best home first.
/// Other: a pane the map never takes (3-D, a spectrum, a PV diagram, a lent or hidden pane).
enum class MapPane { Shows, Free, Map, Slice, Other };

/// The slot a newly computed 2-D map is shown in (#1087): one already showing it, else a
/// free one, else one showing another map, else the 2-D slice. The active pane goes first
/// among equals, except among free ones: the first of those, as for a new pane.
/// -1: no pane can take it, so the layout has to grow.
constexpr int slotForComputedMap(const std::array<MapPane, kSlots> &panes, int active)
{
    for (const MapPane wanted : { MapPane::Shows, MapPane::Free, MapPane::Map, MapPane::Slice }) {
        if (wanted != MapPane::Free && active >= 0 && active < kSlots && panes[active] == wanted)
            return active;
        for (int i = 0; i < kSlots; ++i)
            if (panes[i] == wanted)
                return i;
    }
    return -1;
}

/// Whether a pane has pixels on a 2-D image: the channel or a map.
constexpr bool showsImage(MapPane pane) { return pane == MapPane::Map || pane == MapPane::Slice; }

/// The pane the pixel histogram reads (#1105): the active one when it shows an image. A 3-D
/// view or a spectrum has no pixels to count, so the image pane worked in before (@p last)
/// stays; without one, the first with the channel, else the first map. -1: none.
constexpr int imagePaneToRead(const std::array<MapPane, kSlots> &panes, int active, int last)
{
    for (const int slot : { active, last })
        if (slot >= 0 && slot < kSlots && showsImage(panes[slot]))
            return slot;
    for (const MapPane wanted : { MapPane::Slice, MapPane::Map })
        for (int i = 0; i < kSlots; ++i)
            if (panes[i] == wanted)
                return i;
    return -1;
}

/// Whether a click on the "2D Slice" row of Session Data puts the slice in the active pane
/// (#1106): that pane shows a map (or nothing), and no pane shows the channels already (then
/// the click only goes there, as for the other rows). A 3-D view or a spectrum keeps its
/// pane: a double-click is what replaces it.
constexpr bool clickedSliceTakesPane(const std::array<MapPane, kSlots> &panes, int active)
{
    if (active < 0 || active >= kSlots
        || (panes[active] != MapPane::Map && panes[active] != MapPane::Free))
        return false;
    for (const MapPane pane : panes)
        if (pane == MapPane::Slice)
            return false;
    return true;
}

/// The slot a new pane goes to. The layout grows when every visible slot is taken
/// and sets @p newCount; when it cannot grow, or has a free slot, @p newCount stays.
/// -1: no room (4 panes, all taken).
constexpr int slotForNewPane(int panes, bool stacked, const std::array<bool, kSlots> &taken,
                             int *newCount = nullptr)
{
    panes = normalisedCount(panes);
    int slot = firstFreeSlot(visibleSlots(panes, stacked), taken);
    if (slot >= 0) {
        if (newCount)
            *newCount = panes;
        return slot;
    }
    if (!canGrow(panes))
        return -1;
    const int grown = grownCount(panes);
    // Growing 2 -> 4 from a stacked pair keeps the two views where they are.
    slot = firstFreeSlot(visibleSlots(grown, stacked), taken);
    if (newCount)
        *newCount = grown;
    return slot;
}

/// Where each pane goes when the layout shows @p visible: a pane in a visible slot stays;
/// one in a hidden slot takes a free visible slot, in slot order (4 -> 2 side by side keeps
/// the second view beside the first instead of in slot 2, which that layout hides; a
/// stacked pair that is widened moves its lower view to slot 1). Returns, per slot, the
/// slot its pane goes to: an empty slot maps to itself, and so does a pane that finds no
/// free visible slot (more panes than the layout shows: it stays, hidden).
constexpr std::array<int, kSlots> slotsForLayout(const std::array<bool, kSlots> &taken,
                                                 const std::array<bool, kSlots> &visible)
{
    std::array<int, kSlots> to{ 0, 1, 2, 3 };
    std::array<bool, kSlots> used{};
    for (int i = 0; i < kSlots; ++i)
        used[i] = taken[i] && visible[i];
    for (int i = 0; i < kSlots; ++i) {
        if (!taken[i] || visible[i])
            continue;
        for (int j = 0; j < kSlots; ++j) {
            if (visible[j] && !used[j]) {
                to[i] = j;
                used[j] = true;
                break;
            }
        }
    }
    return to;
}

/// Layout state shrinking to @p panes: when going 4/2 -> 1 the active pane's view
/// moves to slot 0. Returns the slot to swap into 0, or -1 for no swap.
constexpr int survivorSwapSlot(int panes, int currentCount, int activeSlot)
{
    return (normalisedCount(panes) == 1 && currentCount > 1 && activeSlot != 0) ? activeSlot : -1;
}

/// The settings group holding the pane arrangement of one dataset's cube window (empty for no
/// dataset: nothing is saved or restored). The arrangement names panes by view, product and
/// variable of that dataset, so another file does not take it over (a 4-pane layout from an
/// earlier session would otherwise come up on any file), and opening a second file does not
/// forget the first one's. The splitters that are not about the panes stay global
/// (layout_v2/cube).
inline QString savedLayoutGroup(const QString &dataset)
{
    if (dataset.isEmpty())
        return {};
    return QStringLiteral("layout_v2/cubePanes/%1").arg(QString::fromLatin1(
            QCryptographicHash::hash(dataset.toUtf8(), QCryptographicHash::Sha1).toHex()));
}

/// The size a pane or row pop-out opens at: 640 x 560, and no narrower than it was in the grid,
/// so a wide row is not cut off at its right side (#1049); never more than the screen's free area.
inline QSize popOutSize(const QSize &inGrid, const QSize &screen)
{
    const QSize size(std::max(640, inGrid.width()), 560);
    return screen.isValid() ? size.boundedTo(screen) : size;
}

/// What the grid has to remember between events: which panes are popped out into their
/// own window and whether one pane fills the workspace. Pure state, the widget side is
/// PaneGrid's: it asks before acting and tells after. The rules are the cube window's
/// from the start: a pane that is already out cannot be popped out again, maximise and
/// pop-out do not compose (a pop-out is refused while one pane is maximised), and docking
/// a pane that is not out is a no-op, so a close event or a second click is harmless.
struct GridState
{
    bool maximised{ false };
    std::array<bool, kSlots> detached{};

    static constexpr bool validSlot(int slot) { return slot >= 0 && slot < kSlots; }
    bool isDetached(int slot) const { return validSlot(slot) && detached[slot]; }
    bool canDetach(int slot) const { return validSlot(slot) && !detached[slot] && !maximised; }

    /// True when the pane went out (false: refused, nothing changed).
    bool detach(int slot)
    {
        if (!canDetach(slot))
            return false;
        detached[slot] = true;
        return true;
    }
    /// True when the pane was out and is back (false: it was not out).
    bool dock(int slot)
    {
        if (!isDetached(slot))
            return false;
        detached[slot] = false;
        return true;
    }
    void maximise() { maximised = true; }
    void restore() { maximised = false; }

    // The spectrum row under the grid follows the same rules as a pane (#1025): it can be
    // popped out and docked back, and pop-out and maximise do not compose, for the row too.
    bool rowDetached{ false };
    bool rowMaximised{ false };
    bool canDetachRow() const { return !rowDetached && !rowMaximised; }
    bool canMaximiseRow() const { return !rowDetached; }
    /// True when the row went out (false: refused, nothing changed).
    bool detachRow()
    {
        if (!canDetachRow())
            return false;
        rowDetached = true;
        return true;
    }
    /// True when the row was out and is back (false: it was not out).
    bool dockRow()
    {
        if (!rowDetached)
            return false;
        rowDetached = false;
        return true;
    }
    int detachedCount() const
    {
        int n = 0;
        for (bool d : detached)
            n += d ? 1 : 0;
        return n;
    }
};

/// The Session Data row text of each pane's quantity. Two panes may show the same
/// quantity (a pane switched to the one another already shows); their rows would
/// then read as a duplicate of each other (#642), so a repeated quantity says
/// which pane it is: "rho (pane 2)". @p paneSlots[i] is the 0-based slot of
/// @p quantities[i]. A quantity shown once keeps its plain name.
inline QStringList paneRowLabels(const QStringList &quantities, const QList<int> &paneSlots)
{
    QStringList labels;
    for (int i = 0; i < quantities.size(); ++i) {
        const bool repeated = quantities.count(quantities[i]) > 1;
        labels << (repeated ? QStringLiteral("%1 (pane %2)").arg(quantities[i]).arg(paneSlots.value(i) + 1)
                            : quantities[i]);
    }
    return labels;
}

/// The headline of the comparison card: "LINKED COMPARISON · 2 VIEWS". @p views are the panes
/// the layout shows now; @p hidden the group's views a smaller layout does not show (a 4 -> 2
/// switch keeps them, linked), said apart so the count follows the layout (#738).
inline QString comparisonHeadline(bool linked, int views, int hidden)
{
    QString text = QStringLiteral("%1 · %2 %3")
                           .arg(linked ? QStringLiteral("LINKED COMPARISON")
                                       : QStringLiteral("UNLINKED VIEW"))
                           .arg(views)
                           .arg(views == 1 ? QStringLiteral("VIEW") : QStringLiteral("VIEWS"));
    if (hidden > 0)
        text += QStringLiteral(" (+%1 NOT SHOWN)").arg(hidden);
    return text;
}

/// When the Session Data highlight follows the pane in front. It moves only when what that pane
/// shows changes (another pane, or another view in it): a row the user picked, or a product that
/// has just registered itself, stays selected through the chrome refreshes that come after.
class RowFollow
{
public:
    /// Whether the row of pane @p pane (view row @p viewTag or product row @p productId; both
    /// empty for a pane with no row) differs from the one last seen.
    bool moved(int pane, const QString &viewTag, const QString &productId) const
    {
        return pane != m_pane || viewTag != m_viewTag || productId != m_productId;
    }
    void seen(int pane, const QString &viewTag, const QString &productId)
    {
        m_pane = pane;
        m_viewTag = viewTag;
        m_productId = productId;
    }
    /// The tree was moved off the pane's row by something else (the spectrum row, a removal):
    /// the next look takes it back.
    void forget() { m_pane = -1; }

private:
    int m_pane{ -1 };
    QString m_viewTag;
    QString m_productId;
};

} // namespace visivo::panes

#endif // PANELAYOUTMODEL_H
