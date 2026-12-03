#ifndef PANE_DEBUG_H
#define PANE_DEBUG_H

// The opt-in timing log of the particle panes (#625), and the one switch the
// graphics-memory log of #607 will use too: VISIVO_PANE_DEBUG=1 in the
// environment. Off, every call below is one cached boolean test.
//
// Every line says who (a pane, or the window), what and how long, plus the time
// since the first line of the process, so a click reads as one timeline:
//
//   [pane-debug] +  1234.5 ms  pane 2  scene build               412.3 ms
//
// Widget-free so the tests can read the line format and the switch.

#include <QByteArray>
#include <QElapsedTimer>
#include <QString>

#include <cstdio>
#include <utility>

namespace visivo::panedebug {

/// The switch, read once: any value but empty, "0" and "false" turns the log on.
inline bool parseSwitch(const QByteArray &value)
{
    const QByteArray v = value.trimmed().toLower();
    return !v.isEmpty() && v != "0" && v != "false" && v != "off";
}

inline bool enabled()
{
    static const bool on = parseSwitch(qgetenv("VISIVO_PANE_DEBUG"));
    return on;
}

/// One line. `ms < 0` is a point in time (a mark), not a duration.
inline QString formatLine(double sinceStartMs, const QString &who, const QString &what, double ms)
{
    QString line = QStringLiteral("[pane-debug] +%1 ms  %2  %3")
                           .arg(sinceStartMs, 9, 'f', 1)
                           .arg(who, -8)
                           .arg(what, -34);
    if (ms >= 0.0)
        line += QStringLiteral(" %1 ms").arg(ms, 8, 'f', 1);
    return line;
}

inline double sinceStartMs()
{
    static QElapsedTimer clock = [] {
        QElapsedTimer t;
        t.start();
        return t;
    }();
    return static_cast<double>(clock.nsecsElapsed()) / 1.0e6;
}

/// A point in time ("click", "first frame"): printed with the clock only.
inline void mark(const QString &who, const QString &what)
{
    if (!enabled())
        return;
    std::fprintf(stderr, "%s\n",
                 formatLine(sinceStartMs(), who, what, -1.0).toLocal8Bit().constData());
}

/// A phase of known length (a time taken elsewhere, such as VTK's own render time).
inline void duration(const QString &who, const QString &what, double ms)
{
    if (!enabled())
        return;
    std::fprintf(stderr, "%s\n",
                 formatLine(sinceStartMs(), who, what, ms).toLocal8Bit().constData());
}

/// The time between its construction and its end of scope, as one line. Costs nothing
/// when the log is off.
class Phase
{
public:
    Phase(QString who, QString what) : m_who(std::move(who)), m_what(std::move(what))
    {
        if (enabled())
            m_timer.start();
    }
    Phase(const Phase &) = delete;
    Phase &operator=(const Phase &) = delete;
    ~Phase() { finish(); }

    /// Ends the phase now (the line is printed once).
    void finish()
    {
        if (m_done || !enabled())
            return;
        m_done = true;
        duration(m_who, m_what, static_cast<double>(m_timer.nsecsElapsed()) / 1.0e6);
    }

private:
    QString m_who;
    QString m_what;
    QElapsedTimer m_timer;
    bool m_done{ false };
};

/// Consecutive stretches of one job: each lap() prints the time since the last one (or
/// since construction), so a long function reads as a list of costs.
class Laps
{
public:
    explicit Laps(QString who) : m_who(std::move(who))
    {
        if (enabled())
            m_timer.start();
    }
    void lap(const QString &what)
    {
        if (!enabled())
            return;
        duration(m_who, what, static_cast<double>(m_timer.nsecsElapsed()) / 1.0e6);
        m_timer.restart();
    }

private:
    QString m_who;
    QElapsedTimer m_timer;
};

} // namespace visivo::panedebug

#endif // PANE_DEBUG_H
