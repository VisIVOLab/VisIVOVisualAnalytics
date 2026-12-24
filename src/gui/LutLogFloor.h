#ifndef LutLogFloor_h
#define LutLogFloor_h

// LutLogFloor.h
// What the colour map editor does with Min when the scale goes to Log and back.
//
// A logarithmic range needs a positive Min, so Apply on the Log scale replaces a
// Min at or below the data's smallest positive value by that value and writes it
// into the field (the colour bars read the applied range). Back on a linear
// scale the field kept that floor, so the map no longer began at the Min the
// view had (the data's, or the default mask's low end) and the threshold could
// lie under it. The editor remembers the Min the floor replaced and gives it
// back when the scale leaves Log and the field still shows what it wrote; a Min
// the user typed meanwhile stays. No widgets, so it can be tested.

#include <algorithm>
#include <optional>

namespace visivo {

/// An end of a range on the Log scale: raised to the data's positive floor, as
/// Apply does and as the Clip fields do for a typed value (#1050). No floor (0:
/// no positive sample to ask) leaves it to LutScale.
inline double raisedToLogFloor(double value, double positiveFloor)
{
    return positiveFloor > 0.0 ? std::max(value, positiveFloor) : value;
}

class LutLogFloor
{
public:
    /// A range was applied on the Log scale: ``typed`` was the field's Min and
    /// ``used`` the Min it was given.
    void applied(double typed, double used)
    {
        if (used != typed) {
            m_typed = typed;
            m_written = used;
        } else if (!(m_typed && typed == m_written)) {
            forget();   // a Min of the user's own; the floor's is kept while it still shows
        }
    }

    /// A range is applied on another scale with ``shown`` as its Min: the Min
    /// the Log scale replaced when the field still holds the floor it wrote.
    std::optional<double> restore(double shown)
    {
        const std::optional<double> back = (m_typed && shown == m_written) ? m_typed : std::nullopt;
        forget();
        return back;
    }

    void forget()
    {
        m_typed.reset();
        m_written.reset();
    }

private:
    std::optional<double> m_typed;
    std::optional<double> m_written;
};

} // namespace visivo

#endif // LutLogFloor_h
