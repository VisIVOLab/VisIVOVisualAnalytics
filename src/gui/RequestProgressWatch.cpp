#include "RequestProgressWatch.h"

#include "app/BackendClient.h"

#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

using namespace Qt::Literals::StringLiterals;

RequestProgressWatch::RequestProgressWatch(const QString &backendUrl, const QString &token,
                                           const QString &sessionId, QObject *parent)
    : QObject(parent)
    , m_backendUrl(backendUrl)
    , m_token(token)
    , m_sessionId(sessionId)
    , m_nam(new QNetworkAccessManager(this))
    , m_timer(new QTimer(this))
{
    m_timer->setInterval(1000);
    // The clock moves every second, whether or not the backend has answered: a
    // request queued behind another has no task record yet (404), and a slow
    // answer must not freeze the time shown.
    QObject::connect(m_timer, &QTimer::timeout, this, [this]() {
        poll();
        emit progress(m_last, m_clock.elapsed());
    });
}

QString RequestProgressWatch::start()
{
    stop();
    ++m_generation;
    m_taskId = visivo::newRequestTaskId();
    m_last = {};
    m_clock.start();
    m_timer->start();
    return m_taskId;
}

void RequestProgressWatch::stop()
{
    ++m_generation;   // an answer still on its way is not for the next request
    m_timer->stop();
    m_inFlight = false;
}

void RequestProgressWatch::poll()
{
    if (m_inFlight || m_taskId.isEmpty())
        return;
    QUrl url(m_backendUrl);
    url.setPath(u"/v1/tasks/%1"_s.arg(m_taskId));
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, m_backendUrl, m_token, m_sessionId);
    // A poll that never answers must not stop the next ones.
    req.setTransferTimeout(8000);
    m_inFlight = true;
    const quint64 generation = m_generation;
    QNetworkReply *reply = m_nam->get(req);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, generation]() {
        reply->deleteLater();
        if (generation != m_generation)
            return;
        m_inFlight = false;
        // 404: the backend has not made the task yet (the request is still
        // reaching it); asked again. The next tick shows what was read.
        if (reply->error() != QNetworkReply::NoError)
            return;
        m_last = visivo::parseRequestProgress(QJsonDocument::fromJson(reply->readAll()).object());
    });
}

void RequestProgressWatch::cancelOnBackend()
{
    const QString id = m_taskId;
    stop();
    if (id.isEmpty())
        return;
    QUrl url(m_backendUrl);
    url.setPath(u"/v1/tasks/%1"_s.arg(id));
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, m_backendUrl, m_token, m_sessionId);
    // Fire and forget: the work stops at its next step; nobody reads the answer.
    QNetworkReply *reply = m_nam->deleteResource(req);
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}
