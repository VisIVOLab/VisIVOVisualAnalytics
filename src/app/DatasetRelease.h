#ifndef DATASETRELEASE_H
#define DATASETRELEASE_H

// Freeing a backend dataset (issue #683): the one place that closes one.
//
// What counts as "still used" is DatasetUsers.h (every window, dialog and
// product that holds a dataset is one user; the last to let go closes it).
// These functions are the other half: they send the close, in the background,
// so a removal or a window close never waits on the backend, and they take the
// client-side state keyed by the dataset id with it. Every remove path and
// every window close ends here, whether it holds one dataset or many.

#include "BackendClient.h"
#include "DatasetUsers.h"
#include "TaskQuitDrain.h"

#include <QCoreApplication>
#include <QFuture>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QtConcurrent>

#include <memory>
#include <vector>

namespace visivo {

/// DELETE the dataset on the backend, fire and forget, once @p after (a worker
/// still reading it) has finished. Never once the application quits. Call it
/// only for a dataset nothing holds: through releaseHeldDatasets, or for one a
/// worker opened and never handed to anyone.
inline void closeDatasetInBackground(const QString &backendUrl, const QString &backendToken,
                                     const QString &sessionId, const QString &datasetId,
                                     QFuture<void> after = {})
{
    if (datasetId.isEmpty() || TaskQuitDrain::instance().quitting())
        return;
    // The display scale of a field is kept per id; the id is gone now.
    BackendClient::setDisplayValueScale(datasetId, 1.0);
    (void)QtConcurrent::run([backendUrl, backendToken, sessionId, datasetId, after]() mutable {
        after.waitForFinished();
        BackendClient client(backendUrl, backendToken);
        client.setSessionId(sessionId);
        QString error;
        client.closeDataset(datasetId, error);
    });
}

/// Closes what DatasetHolds::drop() or dropAll() handed back.
inline void releaseHeldDatasets(const QString &backendToken, const QList<DatasetLease::Ref> &last)
{
    for (const DatasetLease::Ref &ref : last)
        closeDatasetInBackground(ref.backendUrl, backendToken, ref.sessionId, ref.datasetId);
}

/// A worker's hold on the datasets it reads, for as long as it runs. Taken on
/// the GUI thread before the worker is dispatched and captured by its lambda
/// (it is a shared_ptr, so the copies QtConcurrent makes share one hold); it
/// lets go when the last copy of the lambda is destroyed, after the worker has
/// returned. A window closed, or a product removed, while the worker runs then
/// does not close the dataset under it: the worker's release is the last one
/// and closes it. Ids nobody holds are ignored (not ours to close).
class DatasetWorkerLease
{
public:
    static std::shared_ptr<DatasetWorkerLease> take(const QString &backendUrl,
                                                    const QString &backendToken,
                                                    const QString &sessionId,
                                                    const QStringList &datasetIds)
    {
        auto lease = std::shared_ptr<DatasetWorkerLease>(new DatasetWorkerLease);
        lease->m_token = backendToken;
        for (const QString &id : datasetIds) {
            // Only what someone holds: a lease on an unheld id would close it
            // on release, taking a dataset nobody agreed to give up.
            if (id.isEmpty() || DatasetUsers::instance().users(backendUrl, sessionId, id) <= 0)
                continue;
            DatasetUsers::instance().acquire(backendUrl, sessionId, id);
            lease->m_refs.append({ backendUrl, sessionId, id });
        }
        return lease;
    }

    ~DatasetWorkerLease()
    {
        QList<DatasetLease::Ref> last;
        for (const DatasetLease::Ref &ref : m_refs)
            if (DatasetUsers::instance().release(ref.backendUrl, ref.sessionId, ref.datasetId))
                last.append(ref);
        releaseHeldDatasets(m_token, last);
    }

private:
    DatasetWorkerLease() = default;
    QList<DatasetLease::Ref> m_refs;
    QString m_token;
};

/// Drop one dataset from @p holds and close it if that was its last user.
inline void releaseHeldDataset(DatasetHolds &holds, const QString &backendUrl,
                               const QString &backendToken, const QString &sessionId,
                               const QString &datasetId)
{
    if (const auto last = holds.drop(backendUrl, sessionId, datasetId))
        closeDatasetInBackground(last->backendUrl, backendToken, last->sessionId, last->datasetId);
}

/// How long a closed window's datasets stay open after it is gone: workers it
/// started (a slice, a preview, an export) may still be reading them, and a
/// request on a closed dataset would only come back as an error nobody reads.
/// Workers that hold a DatasetWorkerLease keep theirs for as long as they run;
/// this covers the short ones that have none.
constexpr int kWindowCloseGraceMs = 15000;

/// A window lets go of everything it holds. The datasets stay open for
/// kWindowCloseGraceMs more, through a lease of the application's, so that the
/// last release (this one's or a worker's, whichever comes later) is the one
/// that closes them.
inline void releaseWindowDatasets(DatasetHolds &holds, const QString &backendToken)
{
    std::vector<std::shared_ptr<DatasetWorkerLease>> graceLeases;
    if (qApp) {
        for (const DatasetLease::Ref &ref : holds.refs())
            graceLeases.push_back(DatasetWorkerLease::take(ref.backendUrl, backendToken,
                                                           ref.sessionId, { ref.datasetId }));
    }
    releaseHeldDatasets(backendToken, holds.dropAll());
    if (graceLeases.empty())
        return;
    QTimer::singleShot(kWindowCloseGraceMs, qApp,
                       [graceLeases = std::move(graceLeases)]() mutable { graceLeases.clear(); });
}

} // namespace visivo

#endif // DATASETRELEASE_H
