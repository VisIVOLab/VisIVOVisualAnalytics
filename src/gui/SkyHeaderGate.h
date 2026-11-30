#ifndef SkyHeaderGate_h
#define SkyHeaderGate_h

// SkyHeaderGate.h
// When a dataset's header, which the sky of a window is read from, is fetched.
// The fetch goes to the backend and must never run on the paint or readout path
// of a window (a slow remote backend would stall every frame), so it is started
// once, off the GUI thread, and the window draws without the projected sky until
// it arrives. This is the state of that request, apart from the request itself so
// the rule is tested without a network (TestSkyHeaderGate):
//   - one request at a time;
//   - a header that arrived is not asked for again, whether or not it held a sky;
//   - a request that failed is repeated only after a pause.

#include <QtGlobal>

class SkyHeaderGate
{
public:
    /// The pause before a failed request is repeated.
    static constexpr qint64 kRetryAfterMs = 10000;

    /// Whether a request should be started at @p nowMs (any monotonic clock, in
    /// milliseconds).
    bool wantsRequest(qint64 nowMs) const
    {
        switch (m_state) {
        case State::Idle:
            return true;
        case State::Failed:
            return nowMs - m_failedAtMs > kRetryAfterMs;
        case State::Pending:
        case State::Arrived:
            break;
        }
        return false;
    }

    /// A request was started.
    void requested() { m_state = State::Pending; }

    /// The request ended: @p arrived is whether the backend answered with a header.
    void finished(bool arrived, qint64 nowMs)
    {
        m_state = arrived ? State::Arrived : State::Failed;
        m_failedAtMs = nowMs;
    }

    bool pending() const { return m_state == State::Pending; }
    bool arrived() const { return m_state == State::Arrived; }

private:
    enum class State { Idle, Pending, Arrived, Failed };
    State m_state{ State::Idle };
    qint64 m_failedAtMs{ 0 };
};

#endif   // SkyHeaderGate_h
