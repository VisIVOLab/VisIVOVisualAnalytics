#ifndef PickTarget_h
#define PickTarget_h

// PickTarget.h
// What a double-click or a right click on the image lands on when a note or an arrow, a ruler
// or an angle, and a region are all near the pointer (#964): the closest one on the screen,
// and on a tie the smaller target first (a note, then a measurement, then a region), so a
// click on the line of a ruler that crosses a region's outline opens the ruler. One decision
// for the double-click and the right click. Plain values, so it is unit-tested.

#include <cmath>
#include <initializer_list>
#include <limits>

namespace visivo::pick {

/// In the order a tie is settled: the first is preferred.
enum class Target { None, Annotation, Measurement, Region };

struct Candidate
{
    Target kind{ Target::None };
    int id{ 0 };
    double distance{ std::numeric_limits<double>::infinity() };   ///< screen pixels
};

/// Two candidates this close (screen pixels) are a tie: the click cannot tell them apart.
inline constexpr double kTie = 0.75;

/// The candidate to act on among those given (a kind that is not near is None or has no
/// finite distance): the nearest, and among those within kTie of it the kind that comes first.
inline Candidate pickTarget(std::initializer_list<Candidate> candidates)
{
    double nearest = std::numeric_limits<double>::infinity();
    for (const Candidate &c : candidates)
        if (c.kind != Target::None && std::isfinite(c.distance))
            nearest = std::min(nearest, c.distance);
    Candidate best;
    for (const Candidate &c : candidates) {
        if (c.kind == Target::None || !std::isfinite(c.distance) || c.distance > nearest + kTie)
            continue;
        if (best.kind == Target::None || static_cast<int>(c.kind) < static_cast<int>(best.kind))
            best = c;
    }
    return best;
}

}   // namespace visivo::pick

#endif   // PickTarget_h
