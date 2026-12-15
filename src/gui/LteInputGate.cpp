#include "LteInputGate.h"

#include "BackendClient.h"
#include "CommandGate.h"
#include "LteCoRequest.h"
#include "SessionDatasetEvents.h"
#include "ToolBackgroundRun.h"

#include <QAction>
#include <QCoreApplication>
#include <QMetaObject>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
// A burst of opens (a session restored, layers added) is one listing.
constexpr int kDebounceMs = 300;
constexpr int kRetryMs = 1500;
}   // namespace

LteInputGate::LteInputGate(QAction *action, QObject *parent) : QObject(parent), m_action(action)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(kDebounceMs);
    connect(&m_debounce, &QTimer::timeout, this, &LteInputGate::listNow);
    // A tool that was on stays clickable (keepOn) so it can be turned off; once it is off, the
    // gate applies again, or it would stay enabled with too few inputs until the next listing.
    if (m_action)
        connect(m_action.data(), &QAction::toggled, this, [this](bool) { apply(m_hasDataset); });
    // Raised on whichever thread opened or closed the dataset: hop to ours. The hop goes
    // through the application object, which outlives every gate, so a gate that is being
    // destroyed is never touched from another thread; the QPointer is read on the GUI thread.
    QPointer<LteInputGate> self(this);
    m_subscription = visivo::SessionDatasetEvents::subscribe([self]() {
        QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self]() {
                    if (self && !self->m_session.isEmpty())
                        self->m_debounce.start();
                },
                Qt::QueuedConnection);
    });
}

LteInputGate::~LteInputGate()
{
    visivo::SessionDatasetEvents::unsubscribe(m_subscription);
}

void LteInputGate::setSession(const QString &backendUrl, const QString &backendToken,
                              const QString &sessionId)
{
    if (backendUrl == m_url && backendToken == m_token && sessionId == m_session)
        return;
    m_url = backendUrl;
    m_token = backendToken;
    m_session = sessionId;
    m_inputs = -1;
    m_retried = false;
    ++m_generation;   // a listing still on its way is of the old session
    if (!m_session.isEmpty())
        m_debounce.start();
}

void LteInputGate::apply(bool hasDataset)
{
    m_hasDataset = hasDataset;
    // Not known yet (or the listing failed) leaves the command on, with its own tooltip: the
    // block counts for itself, and a reason naming the wrong cause is worse than none.
    const CommandGate::Gate gate = !hasDataset ? CommandGate::needsBackendDataset(false)
            : m_inputs < 0                     ? CommandGate::allow()
                                               : CommandGate::lteInputs(m_inputs);
    CommandGate::applyGate(m_action.data(), gate, /*keepOn=*/true);
}

void LteInputGate::listNow()
{
    if (m_session.isEmpty())
        return;
    const quint64 generation = ++m_generation;
    const QString url = m_url, token = m_token, session = m_session;
    QPointer<LteInputGate> self(this);
    visivo::runToolInBackground<BackendSessionDatasetsResult>(
            [url, token, session]() {
                BackendClient c(url, token);
                c.setSessionId(session);
                return c.listSessionDatasets(session);
            },
            [self, generation](BackendSessionDatasetsResult listing) {
                if (!self || generation != self->m_generation)
                    return;
                if (!listing.valid) {
                    // Once more after a moment; if that fails too, what was known may be
                    // stale (a close not seen), so it goes back to "not known".
                    if (!self->m_retried) {
                        self->m_retried = true;
                        QTimer::singleShot(kRetryMs, self.data(), &LteInputGate::listNow);
                    } else {
                        self->m_inputs = -1;
                        self->apply(self->m_hasDataset);
                    }
                    return;
                }
                self->m_retried = false;
                self->m_inputs = visivo::lte::countInputs(listing.datasets);
                self->apply(self->m_hasDataset);
            });
}
