#ifndef REQUEST_PROGRESS_WATCH_H
#define REQUEST_PROGRESS_WATCH_H
// RequestProgressWatch.h
// Follows a request the backend answers in one response but works on for minutes
// (the particles of a ray-traced view: rows read, a neighbour search), through
// the task record the backend keeps under the id the request carried
// (X-Visivo-Task-Id, app/BackendTaskFollow.h newRequestTaskId): GET
// /v1/tasks/{id} once a second for its stage and progress, DELETE to stop the
// work there when the user cancels (issue #723). The same task routes every
// long operation already uses: nothing new on the wire but the header.

#include "app/BackendTaskFollow.h"

#include <QElapsedTimer>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class RequestProgressWatch : public QObject
{
    Q_OBJECT

public:
    RequestProgressWatch(const QString &backendUrl, const QString &token,
                         const QString &sessionId, QObject *parent = nullptr);

    /// The id to send with the request (a new one for each start()).
    QString taskId() const { return m_taskId; }
    /// Starts following a new request: makes the id, then asks every second.
    QString start();
    /// The request ended (answered, failed, abandoned): no more questions.
    void stop();
    /// Stops the work on the backend (DELETE) and following it.
    void cancelOnBackend();
    qint64 elapsedMs() const { return m_clock.isValid() ? m_clock.elapsed() : 0; }
    visivo::RequestProgress last() const { return m_last; }

signals:
    /// Once a second while following: the last stage the backend reported (none
    /// before it has answered) and the time.
    void progress(const visivo::RequestProgress &state, qint64 elapsedMs);

private:
    void poll();

    const QString m_backendUrl;
    const QString m_token;
    const QString m_sessionId;
    QNetworkAccessManager *m_nam{ nullptr };
    QTimer *m_timer{ nullptr };
    QString m_taskId;
    QElapsedTimer m_clock;
    visivo::RequestProgress m_last;
    bool m_inFlight{ false };
    quint64 m_generation{ 0 };
};

#endif   // REQUEST_PROGRESS_WATCH_H
