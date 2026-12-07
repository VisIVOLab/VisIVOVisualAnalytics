#include "LinkedDatasetSky.h"

#include "AstroUtils.h"
#include "app/BackendClient.h"

#include <QCursor>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QTimer>
#include <QtConcurrent>

#include <string>
#include <vector>

LinkedDatasetSky::LinkedDatasetSky()
{
    m_clock.start();
}

LinkedDatasetSky::~LinkedDatasetSky() = default;

void LinkedDatasetSky::adopt(const BackendFileHeaderResult &header)
{
    if (header.valid) {
        std::vector<std::string> cards;
        cards.reserve(static_cast<std::size_t>(header.cards.size()));
        for (const QString &c : header.cards)
            cards.push_back(c.toStdString());
        auto astro = std::make_unique<AstroUtils>(cards);
        // A header with no celestial solution does not grow one.
        if (astro->hasSky())
            m_astro = std::move(astro);
    }
    // Read once, found or not.
    m_gate.finished(header.valid, m_clock.elapsed());
}

AstroUtils *LinkedDatasetSky::get(const QString &backendUrl, const QString &token,
                                  const QString &sessionId, const QString &filepath)
{
    // A header that could not be fetched is asked for again only after a while: the
    // cursor reaches here on every mouse move, and each ask waits on the network.
    // A request already on its way (request()) is not waited for: asked again here,
    // this caller needs the answer now.
    if (!m_gate.arrived() && (m_gate.pending() || m_gate.wantsRequest(m_clock.elapsed()))) {
        QGuiApplication::setOverrideCursor(Qt::WaitCursor);
        BackendClient client(backendUrl, token);
        if (!sessionId.isEmpty())
            client.setSessionId(sessionId);
        const auto header = client.fileHeader(filepath);
        QGuiApplication::restoreOverrideCursor();
        adopt(header);
    }
    return m_astro.get();
}

void LinkedDatasetSky::request(const QString &backendUrl, const QString &token,
                               const QString &sessionId, const QString &filepath, QObject *owner,
                               std::function<void()> onReady)
{
    if (!owner || !m_gate.wantsRequest(m_clock.elapsed()))
        return;
    m_gate.requested();
    // The network wait is on a worker; the watcher belongs to the window, so a
    // window closed meanwhile takes it, and this member, away before the answer.
    auto *watcher = new QFutureWatcher<BackendFileHeaderResult>(owner);
    QObject::connect(watcher, &QFutureWatcherBase::finished, owner,
                     [this, watcher, owner, onReady = std::move(onReady)]() {
                         const BackendFileHeaderResult header = watcher->result();
                         watcher->deleteLater();
                         // A synchronous get() may have been first: it keeps its answer,
                         // and the owner still hears that a sky is there.
                         if (m_gate.arrived()) {
                             if (m_astro && onReady)
                                 onReady();
                             return;
                         }
                         adopt(header);
                         if (m_astro) {
                             if (onReady)
                                 onReady();
                         } else if (onReady) {
                             // Failed: come back once the gate lets a new request
                             // through, even if nothing redraws the window meanwhile
                             // (the owner's redraw asks again). Dropped with the owner.
                             QTimer::singleShot(SkyHeaderGate::kRetryAfterMs + 100, owner,
                                                onReady);
                         }
                     });
    watcher->setFuture(QtConcurrent::run([backendUrl, token, sessionId, filepath]() {
        BackendClient client(backendUrl, token);
        if (!sessionId.isEmpty())
            client.setSessionId(sessionId);
        return client.fileHeader(filepath);
    }));
}
