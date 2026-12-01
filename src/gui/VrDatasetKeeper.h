#ifndef VRDATASETKEEPER_H
#define VRDATASETKEEPER_H

// A headset keeps reading the datasets of the desktop window it was given
// (refinement, analysis), and the desktop cannot tell when it stops except by
// the session's headset hub. When a window closes while a headset is
// connected, this keeps the window's datasets open (an application-owned
// DatasetWorkerLease) until the hub reports no headset, then lets go: the
// backend closes them. Without a hub to ask, nothing is kept.

#include "app/DatasetRelease.h"
#include "app/HeadsetHubLink.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>

#include <memory>

namespace visivo {

/// True when a headset may still use the window's datasets, so they must be
/// kept for now.
inline bool headsetMayUseDatasets(const HeadsetHubLink *hub, bool showing, bool pairing)
{
    // An unconfirmed presence (not read yet, or the last probe failed) is not
    // an absence: the same rule the keeper lets go by.
    return showing || pairing
            || (hub && !hub->hubAbsent() && (!hub->presenceConfirmed() || !hub->headsets().isEmpty()));
}

/// @p hub*: the identity the headset's session is read by; @p baseUrl,
/// @p sessionId and @p closeToken: the one the datasets are held and closed by.
inline void keepDatasetsWhileHeadsetConnected(const QString &hubUrl, const QString &hubToken,
                                              const QString &hubSession, const QString &baseUrl,
                                              const QString &closeToken, const QString &sessionId,
                                              const QStringList &datasetIds)
{
    HeadsetHubLink *link = HeadsetHubLink::forSession(hubUrl, hubToken, hubSession);
    if (!link || !qApp)
        return;
    auto lease = std::make_shared<std::shared_ptr<DatasetWorkerLease>>(
            DatasetWorkerLease::take(baseUrl, closeToken, sessionId, datasetIds));
    auto *anchor = new QObject(qApp);   // the link's user, so it keeps polling
    link->addUser(anchor);
    // Let go only when the hub said, in a read that worked, that no headset is
    // connected (or that it has no hub at all). A failed probe, a tunnel's
    // 404 or a first read not yet made is not an absence: the datasets stay.
    const auto check = [lease, anchor, link = QPointer<HeadsetHubLink>(link)]() {
        if (link && !link->hubAbsent()
            && (!link->presenceConfirmed() || !link->headsets().isEmpty()))
            return;
        lease->reset();   // the last holder: the backend closes the datasets
        anchor->deleteLater();
    };
    QObject::connect(link, &HeadsetHubLink::presenceRead, anchor, check);
    QObject::connect(link, &HeadsetHubLink::stopped, anchor, check);
    // A hub already known absent says nothing more: look at the state now.
    QTimer::singleShot(0, anchor, check);
}

} // namespace visivo

#endif // VRDATASETKEEPER_H
