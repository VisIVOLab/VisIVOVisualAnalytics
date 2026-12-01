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

#include <QFuture>
#include <QList>
#include <QString>
#include <QtConcurrent>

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

/// Drop one dataset from @p holds and close it if that was its last user.
inline void releaseHeldDataset(DatasetHolds &holds, const QString &backendUrl,
                               const QString &backendToken, const QString &sessionId,
                               const QString &datasetId)
{
    if (const auto last = holds.drop(backendUrl, sessionId, datasetId))
        closeDatasetInBackground(last->backendUrl, backendToken, last->sessionId, last->datasetId);
}

} // namespace visivo

#endif // DATASETRELEASE_H
