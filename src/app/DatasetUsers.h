#ifndef DATASETUSERS_H
#define DATASETUSERS_H

// Which windows use a backend dataset (issue #165 follow-up).
//
// A window that opens a dataset on the backend holds it until it closes; the
// last one to close tells the backend (DELETE /v1/datasets/{id}), so that a
// catalogue's table or a VBT's memory map is not kept for a window that is
// gone. A dataset is named by its backend, session and id: ids restart per
// session (samp-client-traps), and two backends can hand out the same one.
//
// Widget-free and thread-safe, so the counting is testable (TestVbtByteOrder).

#include <QHash>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QString>

#include <optional>
#include <utility>

namespace visivo {

class DatasetUsers
{
public:
    static DatasetUsers &instance()
    {
        static DatasetUsers users;
        return users;
    }

    /// A window now uses the dataset.
    void acquire(const QString &backendUrl, const QString &sessionId, const QString &datasetId)
    {
        if (datasetId.isEmpty())
            return;
        QMutexLocker lock(&m_mutex);
        ++m_count[key(backendUrl, sessionId, datasetId)];
    }

    /// A window no longer uses it. True when it was the last: the caller
    /// closes the dataset on the backend.
    bool release(const QString &backendUrl, const QString &sessionId, const QString &datasetId)
    {
        if (datasetId.isEmpty())
            return false;
        QMutexLocker lock(&m_mutex);
        const QString k = key(backendUrl, sessionId, datasetId);
        auto it = m_count.find(k);
        if (it == m_count.end())
            return false;   // never acquired here: not ours to close
        if (--it.value() > 0)
            return false;
        m_count.erase(it);
        return true;
    }

    int users(const QString &backendUrl, const QString &sessionId, const QString &datasetId) const
    {
        QMutexLocker lock(&m_mutex);
        return m_count.value(key(backendUrl, sessionId, datasetId));
    }

    /// How many datasets of this backend session some window, dialog or product
    /// holds. Diagnostics sets it beside the backend's own count of open
    /// datasets: a backend count above it is a dataset nobody will close.
    int heldIn(const QString &backendUrl, const QString &sessionId) const
    {
        const QString prefix = backendUrl + QLatin1Char('\n') + sessionId + QLatin1Char('\n');
        QMutexLocker lock(&m_mutex);
        int n = 0;
        for (auto it = m_count.cbegin(); it != m_count.cend(); ++it)
            if (it.key().startsWith(prefix))
                ++n;
        return n;
    }

private:
    static QString key(const QString &url, const QString &session, const QString &id)
    {
        return url + QLatin1Char('\n') + session + QLatin1Char('\n') + id;
    }

    mutable QMutex m_mutex;
    QHash<QString, int> m_count;
};

/// One dataset that an object which is no window (a dialog) borrows from a
/// window: it counts as a user while it holds it, so closing the window does
/// not delete a dataset the dialog still asks about. The holder closes on the
/// backend what take() and drop() hand back (the last user to let go), as a
/// window does in releaseDataset().
class DatasetLease
{
public:
    struct Ref
    {
        QString backendUrl, sessionId, datasetId;
        bool operator==(const Ref &o) const
        {
            return backendUrl == o.backendUrl && sessionId == o.sessionId
                    && datasetId == o.datasetId;
        }
    };

    /// Holds @p datasetId from now; the one held before is let go. The let-go
    /// dataset when that was its last user (to close), else nothing. Taking
    /// what is already held changes nothing.
    std::optional<Ref> take(const QString &backendUrl, const QString &sessionId,
                            const QString &datasetId)
    {
        if (datasetId.isEmpty())
            return drop();
        const Ref next{ backendUrl, sessionId, datasetId };
        if (m_held && m_ref == next)
            return std::nullopt;
        DatasetUsers::instance().acquire(backendUrl, sessionId, datasetId);
        const std::optional<Ref> last = drop();
        m_ref = next;
        m_held = true;
        return last;
    }

    /// Lets go of what is held: it when this was its last user (to close).
    std::optional<Ref> drop()
    {
        if (!m_held)
            return std::nullopt;
        m_held = false;
        const Ref ref = m_ref;
        m_ref = Ref();
        if (DatasetUsers::instance().release(ref.backendUrl, ref.sessionId, ref.datasetId))
            return ref;
        return std::nullopt;
    }

    bool holds(const QString &datasetId) const { return m_held && m_ref.datasetId == datasetId; }

    /// The dataset held; empty when none.
    QString datasetId() const { return m_held ? m_ref.datasetId : QString(); }

private:
    Ref m_ref;
    bool m_held = false;
};

/// Every dataset one owner (a viewer window) opened or borrowed, so that the
/// window frees what it holds in one place: a dataset that went with a removed
/// layer, field or product (drop), and all the rest when the window goes
/// (dropAll). Each hold is one user in DatasetUsers, so a dataset another
/// window or dialog still holds is left open and closed by the last of them.
/// What drop() and dropAll() hand back is to be closed on the backend
/// (visivo::releaseHeldDatasets, app/DatasetRelease.h).
class DatasetHolds
{
public:
    using Ref = DatasetLease::Ref;

    /// This owner now holds the dataset. Holding it again changes nothing.
    void hold(const QString &backendUrl, const QString &sessionId, const QString &datasetId)
    {
        if (datasetId.isEmpty())
            return;
        const Ref ref{ backendUrl, sessionId, datasetId };
        if (m_held.contains(ref))
            return;
        DatasetUsers::instance().acquire(backendUrl, sessionId, datasetId);
        m_held.append(ref);
    }

    /// Lets go of one dataset: it when this owner was its last user (to
    /// close). A dataset never held here is not this owner's to close.
    std::optional<Ref> drop(const QString &backendUrl, const QString &sessionId,
                            const QString &datasetId)
    {
        const Ref ref{ backendUrl, sessionId, datasetId };
        if (!m_held.removeOne(ref))
            return std::nullopt;
        if (DatasetUsers::instance().release(backendUrl, sessionId, datasetId))
            return ref;
        return std::nullopt;
    }

    /// Lets go of everything: the datasets that were this owner's last use.
    QList<Ref> dropAll()
    {
        QList<Ref> last;
        const QList<Ref> held = std::exchange(m_held, {});
        for (const Ref &ref : held)
            if (DatasetUsers::instance().release(ref.backendUrl, ref.sessionId, ref.datasetId))
                last.append(ref);
        return last;
    }

    bool holds(const QString &datasetId) const
    {
        for (const Ref &ref : m_held)
            if (ref.datasetId == datasetId)
                return true;
        return false;
    }

    int count() const { return int(m_held.size()); }

    /// Everything held, to hand over to another holder (a headset still using
    /// the datasets of a window that closes).
    QList<Ref> refs() const { return m_held; }

private:
    QList<Ref> m_held;
};

} // namespace visivo

#endif // DATASETUSERS_H
