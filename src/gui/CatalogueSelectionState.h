#pragma once

// CatalogueSelectionState.h
// Two pieces of a 3-D catalogue window's selection bookkeeping (issue #448):
//
// - Named 3-D regions: each gets its own default name ("Region 1",
//   "Region 2", ...) and a name already in use is refused, so a region can be
//   told apart in the filter list, the diagnostics and the backend's labels.
// - Region centres: a sphere can be centred on the particle picked in the
//   window or on the SubFind object selected in the session (issue #414).
// - Applied filters: the filter list is edited freely, but the rows on
//   screen, the next page and the diagnostics follow what was last applied.
//   Apply makes the edited list the applied one; a failed query puts the
//   previous one back.
//
// Header-only, no widgets, so it can be tested.

#include "app/BackendClient.h"

#include <QString>
#include <QStringList>

#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace visivo::selection {

/// Names compare trimmed and without case: "Halo A" and " halo a" are one.
inline QString nameKey(const QString &name)
{
    return name.trimmed().toCaseFolded();
}

/// The names of the 3-D regions in @p filters, skipping @p exceptIndex (the
/// region being edited, whose own name is not a clash).
inline QStringList regionNames(const std::vector<BackendTabularFilter> &filters,
                               int exceptIndex = -1)
{
    QStringList names;
    for (std::size_t i = 0; i < filters.size(); ++i) {
        if (static_cast<int>(i) == exceptIndex || !filters[i].isSpatial())
            continue;
        if (!filters[i].name.trimmed().isEmpty())
            names << filters[i].name;
    }
    return names;
}

/// Whether @p name is already one of @p taken. An empty name is never a
/// clash: the list then shows the shape ("Box selection").
inline bool isTakenName(const QString &name, const QStringList &taken)
{
    const QString key = nameKey(name);
    if (key.isEmpty())
        return false;
    for (const QString &other : taken)
        if (nameKey(other) == key)
            return true;
    return false;
}

/// The first "Region N" (N from 1) that is not in @p taken.
inline QString nextRegionName(const QStringList &taken)
{
    for (int n = 1;; ++n) {
        const QString candidate = QStringLiteral("Region %1").arg(n);
        if (!isTakenName(candidate, taken))
            return candidate;
    }
}

/// A place the window's own selections give a 3-D region to be centred on: the
/// position in the table's coordinates and, for a SubFind object, the radius
/// the catalogue gives it (R_200 or the column its markers are sized by); 0
/// when there is none. @p fields: the three columns the position is in, which
/// the region's axes are set to (empty: leave them as they are).
struct RegionCentre
{
    std::array<double, 3> position{};
    double radius{ 0.0 };
    QString label;
    QStringList fields;
};

/// The radius a sphere centred on @p centre starts with: the object's own when
/// it has one, else @p current (what the dialog had).
inline double radiusAround(const RegionCentre &centre, double current)
{
    return std::isfinite(centre.radius) && centre.radius > 0.0 ? centre.radius : current;
}

/// The bounds a new 3-D region starts from ({x0, x1, y0, y1, z0, z1}): the scene's when
/// they are a real box, else the unit cube around the origin.
inline std::array<double, 6> startingRegionBounds(const std::array<double, 6> &scene)
{
    for (int i = 0; i < 3; ++i) {
        const double lo = scene[std::size_t(i * 2)];
        const double hi = scene[std::size_t(i * 2 + 1)];
        if (!std::isfinite(lo) || !std::isfinite(hi) || !(lo < hi))
            return { -1.0, 1.0, -1.0, 1.0, -1.0, 1.0 };
    }
    return scene;
}

/// The radius a new sphere over @p bounds starts with: a quarter of the box's diagonal.
inline double startingSphereRadius(const std::array<double, 6> &bounds)
{
    double diagonal2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double extent = bounds[std::size_t(i * 2 + 1)] - bounds[std::size_t(i * 2)];
        diagonal2 += extent * extent;
    }
    return std::sqrt(diagonal2) * 0.25;
}

/// The first axis (0 = x) of a box whose minimum is not below its maximum, or -1 when the
/// box has volume.
inline int firstEmptyBoxAxis(const std::array<double, 3> &minimum,
                             const std::array<double, 3> &maximum)
{
    for (int i = 0; i < 3; ++i)
        if (!(minimum[std::size_t(i)] < maximum[std::size_t(i)]))
            return i;
    return -1;
}

/// The condition ``field op value`` the editor holds, with its text trimmed; nothing while
/// the field or the value is empty (there is nothing to test).
inline std::optional<BackendTabularFilter> fieldCondition(const QString &field, const QString &op,
                                                          const QString &value)
{
    const QString f = field.trimmed();
    const QString v = value.trimmed();
    if (f.isEmpty() || v.isEmpty())
        return std::nullopt;
    return BackendTabularFilter{ f, op, v };
}

inline bool sameFilter(const BackendTabularFilter &a, const BackendTabularFilter &b)
{
    return a.field == b.field && a.op == b.op && a.value == b.value && a.shape == b.shape
            && a.name == b.name && a.fields == b.fields && a.minimum == b.minimum
            && a.maximum == b.maximum && a.centre == b.centre && a.radius == b.radius;
}

inline bool sameFilters(const std::vector<BackendTabularFilter> &a,
                        const std::vector<BackendTabularFilter> &b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!sameFilter(a[i], b[i]))
            return false;
    return true;
}

/// @p filters with ``field op value`` as the only condition on that column:
/// its other conditions (type = 4 with type = 0) would leave nothing, and are
/// replaced. Spatial selections are kept, in their order.
inline std::vector<BackendTabularFilter> withOnlyCondition(
        const std::vector<BackendTabularFilter> &filters, const QString &field, const QString &op,
        const QString &value)
{
    std::vector<BackendTabularFilter> out;
    out.reserve(filters.size() + 1);
    for (const BackendTabularFilter &f : filters)
        if (f.isSpatial() || f.field != field)
            out.push_back(f);
    BackendTabularFilter condition;
    condition.field = field;
    condition.op = op;
    condition.value = value;
    out.push_back(condition);
    return out;
}

/// The filters the rows on screen were queried with.
class AppliedFilters
{
public:
    const std::vector<BackendTabularFilter> &filters() const { return m_applied; }

    /// Apply was pressed with @p edited: it is the applied list from now on
    /// (the Remote view is sent it at once). True when it differs from the
    /// list applied before. The window refuses Apply while a query is out,
    /// so there is never one pending here. A query of the applied list
    /// itself (Load all) does not begin: succeed and fail are then no-ops.
    bool begin(const std::vector<BackendTabularFilter> &edited)
    {
        m_previous = m_applied;
        m_applied = edited;
        m_pending = true;
        return !sameFilters(m_previous, m_applied);
    }

    /// The query answered with rows: nothing to undo any more. True when the
    /// rows are now filtered differently from before (what a view of the
    /// population, such as Selection Diagnostics, must follow).
    bool succeed()
    {
        if (!m_pending)
            return false;
        m_pending = false;
        const bool changed = !sameFilters(m_previous, m_applied);
        m_previous.clear();
        return changed;
    }

    /// The query failed: the rows on screen are still the previous list's.
    /// True when that changed the applied list back.
    bool fail()
    {
        if (!m_pending)
            return false;
        m_pending = false;
        const bool changed = !sameFilters(m_previous, m_applied);
        m_applied = std::move(m_previous);
        m_previous.clear();
        return changed;
    }

    /// The list the rows on screen were actually queried with: while an
    /// Apply is out, still the one before it (it may yet fail).
    const std::vector<BackendTabularFilter> &settled() const
    {
        return m_pending ? m_previous : m_applied;
    }

    /// A window opened on another's rows (Compare Quantity) starts from its
    /// settled list, the one its copied rows were queried with.
    void adopt(const std::vector<BackendTabularFilter> &applied)
    {
        m_applied = applied;
        m_previous.clear();
        m_pending = false;
    }

private:
    std::vector<BackendTabularFilter> m_applied;
    std::vector<BackendTabularFilter> m_previous;
    bool m_pending = false;
};

} // namespace visivo::selection
