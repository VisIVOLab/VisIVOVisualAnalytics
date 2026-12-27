#ifndef QUIT_WATCHDOG_H
#define QUIT_WATCHDOG_H
// QuitWatchdog.h
// The last bound on the exit (#1096): once the user has confirmed the quit, the
// process ends, whatever stalls.
//
// The quit has bounds of its own where it waits for work on purpose
// (TaskQuitDrain.h, BackendProcessTree::stop, ClusterConnection::stopAndWait).
// After them come waits with none: ~QApplication joins the global thread pool
// and the pools it owns, window destructors join their jobs, static destructors
// join whatever a library started. A job that never ends there left a process
// with no windows that had to be killed.
//
// arm() starts a thread that ends the process when the deadline passes. A normal
// exit gets there first and takes the thread with it. It ends the process
// without destructors, so what must not be lost is done before: the settings are
// synced when the quit is confirmed, and again when the event loop ends, where
// the backend is stopped too and a cluster job has had its cancel. A local
// backend still running when the process is ended stops by itself
// (VISIVO_EXIT_WITH_PID; on Windows its Job object).
//
// The stage says where the exit stalled: it goes to stderr and to a log file,
// for the report.
//
// Widget-free (TestQuitWatchdog). Ending the process is in the .cpp, which keeps
// windows.h out of the files that include this.

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace visivo {

/// What the exit may take once the event loop has ended: the backend's stop
/// (at most about 5 s) and the teardown, which normally takes well under one.
/// Room is left for a file a worker is still writing (an export under way).
inline constexpr int kQuitTeardownBudgetMs = 20'000;

/// Where an exit that stalled is noted: quit-stall.log beside Settings.ini.
std::string quitStallLogPath();

/// Write to disk what the settings hold (Settings.ini and the native store),
/// so that ending the process loses none of it. GUI thread.
void syncSettingsForQuit();

class QuitWatchdog
{
public:
    /// What ends the process, given the stage it stalled in.
    using End = std::function<void(const std::string &stage, const std::string &logPath)>;

    explicit QuitWatchdog(End end = &QuitWatchdog::endProcess) : m_state(std::make_shared<State>())
    {
        m_state->end = std::move(end);
    }
    /// A watchdog that goes away is disarmed. The process's one never does.
    ~QuitWatchdog() { disarm(); }
    QuitWatchdog(const QuitWatchdog &) = delete;
    QuitWatchdog &operator=(const QuitWatchdog &) = delete;

    /// The process's watchdog. Never destroyed: it must still be there while
    /// the static destructors run.
    static QuitWatchdog &instance()
    {
        static QuitWatchdog *watchdog = new QuitWatchdog;
        return *watchdog;
    }

    /// End the process in @p budget from now unless it has ended by then. A
    /// later call only brings the end closer: no step buys itself more time.
    void arm(std::chrono::milliseconds budget)
    {
        const auto deadline = Clock::now() + budget;
        std::lock_guard<std::mutex> lock(m_state->mutex);
        if (m_state->armed && m_state->deadline <= deadline)
            return;
        m_state->deadline = deadline;
        if (!m_state->armed) {
            m_state->armed = true;
            std::thread(&QuitWatchdog::watch, m_state, m_state->generation).detach();
        }
        m_state->changed.notify_all();
    }

    void disarm()
    {
        std::lock_guard<std::mutex> lock(m_state->mutex);
        m_state->armed = false;
        ++m_state->generation;
        m_state->changed.notify_all();
    }

    void setStage(const std::string &stage)
    {
        std::lock_guard<std::mutex> lock(m_state->mutex);
        m_state->stage = stage;
    }

    void setLogPath(const std::string &path)
    {
        std::lock_guard<std::mutex> lock(m_state->mutex);
        m_state->logPath = path;
    }

    /// Say where it stalled, then end the process at once: no destructors, no
    /// atexit handlers, since those are what may be stuck.
    static void endProcess(const std::string &stage, const std::string &logPath);

private:
    using Clock = std::chrono::steady_clock;
    struct State
    {
        std::mutex mutex;
        std::condition_variable changed;
        Clock::time_point deadline;
        bool armed{ false };
        unsigned generation{ 0 };   ///< a disarmed thread ends, even if armed again since
        std::string stage{ "the quit" };
        std::string logPath;
        End end;
    };

    static void watch(std::shared_ptr<State> state, unsigned generation)
    {
        std::unique_lock<std::mutex> lock(state->mutex);
        while (state->generation == generation) {
            if (Clock::now() >= state->deadline) {
                const std::string stage = state->stage;
                const std::string logPath = state->logPath;
                const End end = state->end;
                lock.unlock();
                end(stage, logPath);
                return;
            }
            const auto deadline = state->deadline;
            state->changed.wait_until(lock, deadline);
        }
    }

    std::shared_ptr<State> m_state;
};

/// Names the step of the teardown that starts when this object is destroyed, so
/// main() can say, by where it declares these among its locals, what an exit
/// that stalled was doing.
class QuitStage
{
public:
    explicit QuitStage(const char *next) : m_next(next) {}
    ~QuitStage() { QuitWatchdog::instance().setStage(m_next); }
    QuitStage(const QuitStage &) = delete;
    QuitStage &operator=(const QuitStage &) = delete;

private:
    const char *m_next;
};

}   // namespace visivo

#endif   // QUIT_WATCHDOG_H
