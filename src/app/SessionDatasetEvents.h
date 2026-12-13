#ifndef SESSIONDATASETEVENTS_H
#define SESSIONDATASETEVENTS_H

// SessionDatasetEvents.h
// "A dataset was opened or closed on a backend": the one notice a command that depends on
// what the session holds listens to (issue #885: CO Isotopologues needs two inputs).
//
// BackendClient raises it where a dataset is registered (the open routes) and where one is
// closed, so every path that changes the session's datasets is covered, whichever window or
// worker started it. Header-only, no widgets, thread-safe: a listener is called on the
// thread that raised the notice, so a GUI listener posts to its own thread and re-lists
// there.

#include <QMutex>
#include <QMutexLocker>

#include <functional>
#include <map>
#include <vector>

namespace visivo {

class SessionDatasetEvents
{
public:
    using Listener = std::function<void()>;

    /// Calls @p listener on every notice, until unsubscribe(). Returns the token for it.
    static int subscribe(Listener listener)
    {
        State &s = state();
        QMutexLocker lock(&s.mutex);
        const int id = ++s.lastId;
        s.listeners.emplace(id, std::move(listener));
        return id;
    }

    static void unsubscribe(int id)
    {
        State &s = state();
        QMutexLocker lock(&s.mutex);
        s.listeners.erase(id);
    }

    /// A dataset was opened or closed. Listeners run outside the lock.
    static void notify()
    {
        State &s = state();
        std::vector<Listener> calls;
        {
            QMutexLocker lock(&s.mutex);
            for (const auto &entry : s.listeners)
                calls.push_back(entry.second);
        }
        for (const Listener &call : calls)
            call();
    }

    /// A result that names a new dataset (baseline, stack, product): the session holds one more.
    template <class Id>
    static void notifyIfNew(const Id &newDatasetId)
    {
        if (!newDatasetId.isEmpty())
            notify();
    }

private:
    struct State
    {
        QMutex mutex;
        std::map<int, Listener> listeners;
        int lastId = 0;
    };

    static State &state()
    {
        static State s;
        return s;
    }
};

}   // namespace visivo

#endif   // SESSIONDATASETEVENTS_H
