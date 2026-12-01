#pragma once

// Following one object from output to output of a simulation (issue #395): where
// it is in the next snapshot, so the camera of a movie stays on it. Pure rules
// with no widgets and no backend, so they can be tested; SnapshotMovie asks the
// backend for the candidates and applies them.
//
// The methods, in the order they are tried (each frame says which one it used):
//   1. The most bound particle (MBID): the group catalogue's subhalo of the next
//      output that carries the same most-bound particle ID. The ID is the
//      object's name across outputs, so this is the match to trust; it is only
//      refused when that subhalo lies implausibly far from where the object was.
//   2. The nearest object: the subhalo of the next output closest to where the
//      object is expected, of a similar mass, within a few of its radii.
//   3. The density peak: the shrinking-sphere centre (Power et al. 2003) of the
//      particles near where the object is expected, found by the backend from the
//      snapshot's own particles, which needs no group catalogue.
//   4. Coasting: none of them found it, and the camera stays where the object
//      was expected, which is said.
// The expected place is the last one plus its last step, so an object that moves
// across the view is followed rather than lost; the step is never longer than the
// search reach.

#include <QList>
#include <QString>
#include <QVariant>
#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::track {

using Vec = std::array<double, 3>;

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// A candidate match is searched within this many radii of the expected place.
inline constexpr double kReachRadii = 3.0;
/// A subhalo carrying the tracked ID is accepted within this many search reaches.
inline constexpr double kIdReaches = 10.0;
/// A nearest object must weigh within this factor of the tracked one.
inline constexpr double kMassFactor = 4.0;
/// A density peak is accepted within this many search reaches of the expected place.
inline constexpr double kPeakReaches = 1.0;

/// An object as a group catalogue lists it. Unknown numbers are NaN, an unknown
/// ID is 0 (no particle has it).
struct Object
{
    Vec position{ kNaN, kNaN, kNaN };
    /// The most bound particle's ID. Unsigned and whole: the IDs of a large run
    /// pass 2^53, where a double no longer tells one from the next.
    quint64 id = 0;
    double mass = kNaN;
    double radius = kNaN;    ///< the radius it is framed by
    qint64 row = -1;         ///< its row in its catalogue
};

enum class Method { Start, MostBoundId, NearestObject, DensityPeak, Coasting };

inline QString methodName(Method method)
{
    switch (method) {
    case Method::Start: return QStringLiteral("the object picked");
    case Method::MostBoundId: return QStringLiteral("most bound particle ID");
    case Method::NearestObject: return QStringLiteral("nearest object in the catalogue");
    case Method::DensityPeak: return QStringLiteral("density peak of the particles");
    case Method::Coasting: return QStringLiteral("not found, the camera coasts");
    }
    return {};
}

/// One output's answer: where the object is, and how that was found.
struct Step
{
    Method method = Method::Coasting;
    Object object;
};

inline bool finite(const Vec &v)
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

/// The difference @p a - @p b in a periodic box of side @p box (0: not periodic),
/// the shortest way round.
inline Vec difference(const Vec &a, const Vec &b, double box)
{
    Vec d{ a[0] - b[0], a[1] - b[1], a[2] - b[2] };
    if (box > 0.0)
        for (double &c : d)
            c -= box * std::round(c / box);
    return d;
}

inline double distance(const Vec &a, const Vec &b, double box)
{
    const Vec d = difference(a, b, box);
    return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

/// Wraps @p v into [origin, origin + box) per axis when the box is periodic. The
/// origin is where the snapshot's own coordinates start: 0, or -box/2 for a box
/// kept centred on the origin, where a wrap into [0, box) would put a target at
/// -10 on the far side of the box.
inline Vec wrapped(const Vec &v, double box, double origin = 0.0)
{
    if (!(box > 0.0))
        return v;
    Vec out = v;
    for (double &c : out)
        c -= box * std::floor((c - origin) / box);
    return out;
}

/// The lower edge of the box's coordinates from the extremes @p lowest and
/// @p highest of the positions seen: -box/2 only on clear evidence, the
/// backend's rule for a legacy catalogue's shift: the positions reach a quarter
/// of a box below zero and none lies beyond half a box. A tiny negative value (a
/// [0, box) patch with a position just below zero) is not evidence and gives 0.
/// A centred catalogue whose positions do not reach that far is not guessed: the
/// frame the backend states (position_shift) is used where it gives one, else
/// the box is taken as written, [0, box).
inline double boxOrigin(double lowest, double highest, double box)
{
    if (!(box > 0.0) || !std::isfinite(lowest) || !std::isfinite(highest))
        return 0.0;
    const double half = 0.5 * box * 1.001;
    if (lowest <= -0.25 * box && lowest >= -half && highest <= half)
        return -0.5 * box;
    return 0.0;
}

/// An ID from a catalogue cell as the backend sent it, 0 when there is none or
/// it cannot be told exactly. An integer or a decimal string is exact. A number
/// that came as a double is trusted only below 2^53, where doubles hold whole
/// numbers one by one; above it the ID may be another particle's, and matching
/// by it is switched off for that object (the nearest-object match still works).
inline quint64 idFromVariant(const QVariant &value)
{
    if (value.isNull() || !value.isValid())
        return 0;
    switch (value.typeId()) {
    case QMetaType::Double:
    case QMetaType::Float: {
        const double d = value.toDouble();
        constexpr double kExact = 9007199254740992.0;   // 2^53
        if (std::isfinite(d) && d >= 1.0 && d < kExact && d == std::floor(d))
            return static_cast<quint64>(d);
        return 0;
    }
    default:
        break;
    }
    bool ok = false;
    const quint64 id = value.toULongLong(&ok);   // exact for integers and strings
    return ok ? id : 0;
}

/// The object followed so far.
class Track
{
public:
    /// @p box: the periodic box's side in the positions' unit, 0 when there is
    /// none. @p reachFloor: the search reach for an object with no radius.
    /// @p origin: the lower edge of the snapshots' coordinates (boxOrigin).
    Track(const Object &start, double box, double reachFloor, double origin = 0.0)
        : m_last(start), m_box(box), m_origin(origin),
          m_reachFloor(reachFloor > 0.0 ? reachFloor : 1.0)
    {
    }

    const Object &last() const { return m_last; }
    double box() const { return m_box; }
    double origin() const { return m_origin; }
    int steps() const { return m_steps; }

    /// How far from the expected place a match is looked for.
    double reach() const
    {
        const double fromRadius = std::isfinite(m_last.radius) && m_last.radius > 0.0
                ? kReachRadii * m_last.radius : 0.0;
        return std::max(fromRadius, m_reachFloor);
    }

    /// Where the object is expected in the next output: where it was, plus its
    /// last step (never longer than the reach).
    Vec expected() const
    {
        Vec out = m_last.position;
        double length = std::sqrt(m_step[0] * m_step[0] + m_step[1] * m_step[1]
                                  + m_step[2] * m_step[2]);
        const double cap = reach();
        const double scale = length > cap ? cap / length : 1.0;
        for (std::size_t i = 0; i < 3; ++i)
            out[i] += m_step[i] * scale;
        return wrapped(out, m_box, m_origin);
    }

    /// The object of the next output is @p found: it becomes the last, and its
    /// step the next expectation. A coasting step keeps the old step so the
    /// camera keeps its heading; fields the new object lacks keep the old values
    /// (a density peak has no ID, mass or radius).
    void accept(const Step &step)
    {
        Object next = step.object;
        if (next.id == 0)
            next.id = m_last.id;
        if (!std::isfinite(next.mass))
            next.mass = m_last.mass;
        if (!std::isfinite(next.radius))
            next.radius = m_last.radius;
        if (step.method != Method::Coasting)
            m_step = difference(next.position, m_last.position, m_box);
        m_last = next;
        ++m_steps;
    }

private:
    Object m_last;
    double m_box;
    double m_origin;
    double m_reachFloor;
    Vec m_step{ 0.0, 0.0, 0.0 };
    int m_steps = 0;
};

/// Whether @p candidate weighs about as much as the tracked object (when either
/// mass is unknown, it does).
inline bool similarMass(const Object &tracked, const Object &candidate)
{
    if (!(tracked.mass > 0.0) || !(candidate.mass > 0.0))
        return true;
    const double ratio = candidate.mass / tracked.mass;
    return ratio <= kMassFactor && ratio >= 1.0 / kMassFactor;
}

/// The object of a group catalogue that is the tracked one: the one with its
/// most bound particle's ID (@p sameId, from a catalogue query by that ID), or
/// else the nearest of @p nearby (the objects around the expected place) of a
/// similar mass within the reach. Nothing when the catalogue has neither.
inline std::optional<Step> matchInCatalogue(const Track &track, const QList<Object> &sameId,
                                            const QList<Object> &nearby)
{
    const Vec expected = track.expected();
    const double reach = track.reach();
    if (track.last().id != 0) {
        const Object *best = nullptr;
        double bestDistance = kIdReaches * reach;
        for (const Object &candidate : sameId) {
            if (candidate.id != track.last().id || !finite(candidate.position))
                continue;
            const double d = distance(candidate.position, expected, track.box());
            if (d <= bestDistance) {
                best = &candidate;
                bestDistance = d;
            }
        }
        if (best)
            return Step{ Method::MostBoundId, *best };
    }
    const Object *best = nullptr;
    double bestDistance = reach;
    for (const Object &candidate : nearby) {
        if (!finite(candidate.position) || !similarMass(track.last(), candidate))
            continue;
        const double d = distance(candidate.position, expected, track.box());
        if (d <= bestDistance) {
            best = &candidate;
            bestDistance = d;
        }
    }
    if (best)
        return Step{ Method::NearestObject, *best };
    return std::nullopt;
}

/// The density peak the backend found, taken when it lies within the reach of
/// where the object is expected (a peak far away is another object's); else the
/// camera coasts to the expected place.
inline Step fromPeak(const Track &track, const std::optional<Vec> &peak)
{
    Step step;
    if (peak && finite(*peak)
        && distance(*peak, track.expected(), track.box()) <= kPeakReaches * track.reach()) {
        step.method = Method::DensityPeak;
        step.object.position = wrapped(*peak, track.box(), track.origin());
        return step;
    }
    step.method = Method::Coasting;
    step.object.position = track.expected();
    return step;
}

} // namespace visivo::track
