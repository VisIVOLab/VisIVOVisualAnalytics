#include "OIDCAuthorizationCodeFlow.h"

#include "HttpServerReplyHandler.h"
#include "OidcLoginFailure.h"
#include "OidcPkce.h"
#include "SecureStore.h"
#include "VisIVOUrlSchemeHandler.h"
#include "app/DiagnosticsManager.h"

#include <QApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QOAuth2AuthorizationCodeFlow>
#include <QPointer>
#include <QScreen>
#include <QShortcut>
#include <QThreadPool>
#include <QTimer>
#include <QUrlQuery>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineView>

#include <functional>
#include <memory>

using namespace Qt::StringLiterals;

OIDCAuthorizationCodeFlow::OIDCAuthorizationCodeFlow(const QString &authUrl,
                                                     const QString &tokenUrl, const QString &scope,
                                                     const QString &clientId,
                                                     const QString &clientSecret, QObject *parent)
    : QObject(parent)
{
    QSet<QByteArray> scopes;
    for (const auto &s : scope.split(' ')) {
        scopes.insert(s.toUtf8());
    }

    this->nam = new QNetworkAccessManager(this);
    this->auth = new QOAuth2AuthorizationCodeFlow(this->nam, this);
    this->auth->setReplyHandler(new HttpServerReplyHandler(this));
    this->auth->setAuthorizationUrl(QUrl(authUrl));
    this->auth->setTokenUrl(QUrl(tokenUrl));
    this->auth->setRequestedScopeTokens(scopes);
    this->auth->setClientIdentifier(clientId);
    this->auth->setClientIdentifierSharedKey(clientSecret);
    // PKCE (RFC 7636), made here rather than by Qt. Since 6.8 Qt adds a
    // code_challenge to the authorization request by default, but the code is
    // exchanged for tokens below, by our own request, which cannot send Qt's
    // private verifier: the IdP then refuses the exchange ("PKCE code verifier
    // not specified"). So Qt's PKCE is off and the challenge is ours, with a
    // verifier we keep for the exchange.
    this->auth->setPkceMethod(QOAuth2AuthorizationCodeFlow::PkceMethod::None);
    this->auth->setModifyParametersFunction(
            [this](QAbstractOAuth::Stage stage, QMultiMap<QString, QVariant> *parameters) {
                if (stage != QAbstractOAuth::Stage::RequestingAuthorization)
                    return;
                const QByteArray verifier = OidcPkce::newVerifier();
                // One sign-in window at a time, so any verifier still here
                // belongs to an attempt that was closed without an answer.
                this->pkceVerifiers.clear();
                // Keyed by the raw state (the parameter holds it form-encoded),
                // the form the callback's query decodes back to.
                this->pkceVerifiers.insert(this->auth->state(), verifier);
                parameters->remove(u"code_challenge"_s);
                parameters->remove(u"code_challenge_method"_s);
                parameters->insert(u"code_challenge"_s,
                                   QString::fromLatin1(OidcPkce::challenge(verifier)));
                parameters->insert(u"code_challenge_method"_s, u"S256"_s);
            });
    QObject::connect(this->auth, &QOAuth2AuthorizationCodeFlow::authorizeWithBrowser, this,
                     &OIDCAuthorizationCodeFlow::authorizeWithWebView);

    this->urlSchemeHandler = new VisIVOUrlSchemeHandler(this);
    QObject::connect(this->urlSchemeHandler, &VisIVOUrlSchemeHandler::callbackReceived, this,
                     &OIDCAuthorizationCodeFlow::authorizationCallbackReceived);

    this->refreshTimer = new QTimer(this);
    QObject::connect(this->refreshTimer, &QTimer::timeout, this,
                     &OIDCAuthorizationCodeFlow::refreshTokens);

    // Pick up the sign-in of an earlier session, once the event loop runs.
    QTimer::singleShot(0, this, &OIDCAuthorizationCodeFlow::restoreSession);
}

namespace {
const QString kStoreService = u"VisIVO Visual Analytics"_s;

/// One thread for every secure-store call: they run in the order they were
/// made (a write is never overtaken by an earlier removal), and a store that
/// blocks — libsecret waiting for a keyring to be unlocked — never blocks the
/// interface.
QThreadPool *storePool()
{
    // Deliberately never destroyed: a pool owned by the application would be
    // joined at exit, and a store call blocked on a locked keyring would then
    // keep the application from quitting.
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(1);
        // …but give pending calls a bounded chance to finish on quit, so a
        // sign-out just before closing is not lost and the next start does not
        // sign back in. Two seconds covers any store that is not stuck.
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp,
                         [p]() { p->waitForDone(2000); });
        return p;
    }();
    return pool;
}

/// Tell the user, on the GUI thread, that the secure store refused an
/// operation. The secret itself is never part of the message.
void reportStoreFailure(const QString &what)
{
    QMetaObject::invokeMethod(
            qApp,
            [what]() {
                QMessageBox::warning(nullptr, u"Sign-in storage"_s,
                                     u"%1 The system's secure store (Keychain, Credential "
                                     u"Manager or Secret Service) refused the operation."_s
                                             .arg(what));
            },
            Qt::QueuedConnection);
}
}   // namespace

QString OIDCAuthorizationCodeFlow::storeAccount() const
{
    return u"oidc-refresh-token|%1|%2"_s.arg(this->auth->tokenUrl().toString(),
                                             this->auth->clientIdentifier());
}

void OIDCAuthorizationCodeFlow::forgetStoredSession()
{
    if (!visivo::secure::available())
        return;
    const QString account = this->storeAccount();
    const QString what = this->displayName;
    storePool()->start([account, what]() {
        if (!visivo::secure::remove(kStoreService, account))
            reportStoreFailure(u"The stored sign-in to %1 could not be removed, so the next "
                               u"start may sign you in again."_s.arg(what));
    });
}

void OIDCAuthorizationCodeFlow::storeSession()
{
    if (!visivo::secure::available() || this->refreshToken.isEmpty())
        return;
    const QString account = this->storeAccount();
    const QString token = this->refreshToken;
    const QString what = this->displayName;
    storePool()->start([account, token, what]() {
        if (!visivo::secure::write(kStoreService, account, token))
            reportStoreFailure(u"The sign-in to %1 could not be kept for the next start; you "
                               u"will be asked to sign in again then."_s.arg(what));
    });
}

void OIDCAuthorizationCodeFlow::putClientAuthentication(QNetworkRequest &req, QUrlQuery &postData) const
{
    const QString secret = this->auth->clientIdentifierSharedKey();
    postData.addQueryItem(u"client_id"_s, this->auth->clientIdentifier());
    if (secret.isEmpty())
        return;   // a public client: no credentials, the IAM knows it by id
    QByteArray authHeader = u"%1:%2"_s.arg(this->auth->clientIdentifier(), secret).toUtf8().toBase64();
    authHeader.prepend("Basic "_ba);
    req.setRawHeader("Authorization"_ba, authHeader);
    postData.addQueryItem(u"client_secret"_s, secret);
}

void OIDCAuthorizationCodeFlow::restoreSession()
{
    if (!this->isConfigured() || this->hasTokens() || !visivo::secure::available())
        return;
    // Read off the GUI thread; continue only if nothing has happened meanwhile
    // (the user signed in or out while the store was being read).
    const QString account = this->storeAccount();
    const int at = this->session;
    QPointer<OIDCAuthorizationCodeFlow> self(this);
    storePool()->start([self, account, at]() {
        const QString stored = visivo::secure::read(kStoreService, account);
        QMetaObject::invokeMethod(
                qApp,
                [self, stored, at]() {
                    if (!self || stored.isEmpty() || self->session != at || self->hasTokens())
                        return;
                    self->refreshToken = stored;
                    self->restoring = true;
                    self->refreshTokens();
                },
                Qt::QueuedConnection);
    });
}

bool OIDCAuthorizationCodeFlow::hasTokens() const
{
    return !this->accessToken.isEmpty();
}

bool OIDCAuthorizationCodeFlow::isConfigured() const
{
    return this->auth->authorizationUrl().isValid() && !this->auth->authorizationUrl().isEmpty()
           && this->auth->tokenUrl().isValid() && !this->auth->tokenUrl().isEmpty()
           && !this->auth->clientIdentifier().isEmpty();
}

void OIDCAuthorizationCodeFlow::putAuthorizationHeader(QNetworkRequest &req)
{
    if (this->hasTokens()) {
        const QByteArray value = "Bearer "_ba.append(this->accessToken.toUtf8());
        req.setRawHeader("Authorization"_ba, value);
    }
}

void OIDCAuthorizationCodeFlow::grant()
{
    if (!this->isConfigured()) {
        qWarning() << "OIDC sign-in requested but this build has no endpoints/client id configured.";
        // The log is not where a user looks: say it in Diagnostics too.
        DiagnosticsManager::instance()->publish(DiagnosticsLevel::Warning,
                                                DiagnosticsCategory::Remote, u"AuthWrapper/OIDC"_s,
                                                OidcLoginFailure::notConfiguredLine(this->displayName));
        return;
    }
    this->auth->grant();
}

void OIDCAuthorizationCodeFlow::logout()
{
    ++this->session;
    this->restoring = false;
    this->pkceVerifiers.clear();
    this->forgetStoredSession();
    this->refreshTimer->stop();
    this->accessToken.clear();
    this->refreshToken.clear();
    emit this->loggedOut();
}

namespace {
/// Runs a callback when a widget is about to close, before the widget's own
/// close handling. QWebEngineView discards its page when it closes, which
/// queues a loadFinished(false): the sign-in must already know the close was
/// the user's (Esc, the title bar) and not a failed load.
class CloseWatcher : public QObject
{
public:
    CloseWatcher(QWidget *widget, std::function<void()> onClose)
        : QObject(widget), m_onClose(std::move(onClose))
    {
        widget->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Close)
            m_onClose();
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_onClose;
};
}   // namespace

void OIDCAuthorizationCodeFlow::authorizeWithWebView(const QUrl &url)
{
    auto profile = new QWebEngineProfile;
    profile->installUrlSchemeHandler("vlva"_ba, this->urlSchemeHandler);

    // The sign-in is started from the Settings dialog, which is modal and lives
    // on the caller's stack: it can end its exec() at any moment. The login
    // window therefore has no parent and so no tie to the dialog's lifetime (a
    // child of the dialog was destroyed with it, taking the watchdog with it,
    // and nothing was reported). A parentless window that is not modal is
    // blocked by the dialog's modality and stacks behind it; an application-
    // modal one is put on top of the modal stack and is the window that takes
    // input until the user signs in or closes it.
    const QPointer<QWidget> dialog = QApplication::activeModalWidget();
    auto view = new QWebEngineView(profile);
    // Application-modal, not window-modal: on macOS a window-modal window
    // becomes a sheet glued to its parent, too small for a login page.
    view->setWindowModality(Qt::ApplicationModal);
    view->setWindowTitle(u"Sign in to %1"_s.arg(this->displayName));
    view->setAttribute(Qt::WA_DeleteOnClose);
    view->setContextMenuPolicy(Qt::NoContextMenu);
    {
        QScreen *screen = dialog ? dialog->screen() : QGuiApplication::primaryScreen();
        const QRect available = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 800);
        view->setGeometry(OidcLoginFailure::windowGeometry(
                QSize(1024, 768), available, dialog ? dialog->frameGeometry() : QRect()));
    }
    // Esc always closes the window: it is application-modal, so a page that
    // paints nothing must not be able to hold the application hostage.
    new QShortcut(QKeySequence(Qt::Key_Escape), view, view, &QWidget::close);

    // The window must never outlive a failure the user cannot see. If the web
    // engine cannot show the login page (its helper process does not start, the
    // render process dies, the IdP is unreachable) the view stays blank and,
    // being modal, blocks the whole application with no explanation. Every such
    // failure closes the window, which gives input back, and says so once.
    struct LoginState
    {
        bool finished = false;   // the attempt is over (answered or failed)
        bool loaded = false;     // the login page was shown at least once
    };
    auto state = std::make_shared<LoginState>();
    const QString requestState = this->auth->state();
    const QPointer<QWidget> parentForMessage = dialog;
    const QPointer<QWebEngineView> guarded = view;

    // Say once that the attempt ended without an answer: Diagnostics, drop the
    // verifier (the attempt cannot be answered any more) and tell the user.
    auto report = [this, parentForMessage, requestState](const QString &line) {
        DiagnosticsManager::instance()->publish(DiagnosticsLevel::Error, DiagnosticsCategory::Remote,
                                                u"AuthWrapper/OIDC"_s, line);
        this->pkceVerifiers.remove(requestState);
        // Queued, and parented to the flow: a message box runs its own event
        // loop, which must not sit inside the web engine's callback nor in the
        // destructor of the window that is going away. The dialog that started
        // the sign-in may be gone by then, hence the guarded parent.
        QTimer::singleShot(0, this, [this, parentForMessage]() {
            QMessageBox::warning(parentForMessage, u"Sign-in"_s,
                                 OidcLoginFailure::userMessage(this->displayName));
        });
    };
    auto fail = [state, guarded, report](const QString &line) {
        if (state->finished)
            return;
        state->finished = true;
        report(line);
        if (guarded)
            guarded->close();
    };

    // The callback is the success path: from then on a load error of the
    // vlva:// page or the closing window is not a failed sign-in. Connected
    // before the view's close below so it runs first.
    QObject::connect(this->urlSchemeHandler, &VisIVOUrlSchemeHandler::callbackReceived, view,
                     [state]() { state->finished = true; });

    // A load that never starts: a dead web engine. A slow page is not this.
    auto watchdog = new QTimer(view);
    watchdog->setSingleShot(true);
    // Closing the window (Esc, title bar) is the user giving up, not a failure.
    new CloseWatcher(view, [state, watchdog]() {
        state->finished = true;
        watchdog->stop();
    });
    watchdog->setInterval(OidcLoginFailure::kLoadStartTimeoutMs);
    QObject::connect(watchdog, &QTimer::timeout, view, [fail, url, this]() {
        fail(OidcLoginFailure::neverStartedLine(this->displayName, url));
    });

    QWebEnginePage *page = view->page();
    QObject::connect(page, &QWebEnginePage::loadStarted, view, [watchdog, url, this]() {
        if (watchdog->isActive()) {
            watchdog->stop();
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Info, DiagnosticsCategory::Remote, u"AuthWrapper/OIDC"_s,
                    u"Sign-in to %1: login page (%2) loading."_s.arg(
                            this->displayName, OidcLoginFailure::hostOnly(url)));
        }
    });
    QObject::connect(page, &QWebEnginePage::loadFinished, view,
                     [fail, state, page, url, this](bool ok) {
                         if (ok) {
                             state->loaded = true;
                             return;
                         }
                         // Only a login page that never showed is a failure. Once
                         // it has loaded, a later aborted navigation (the IdP's
                         // own redirects, the vlva:// callback) is not.
                         if (state->loaded || state->finished
                             || page->url().scheme() == u"vlva"_s)
                             return;
                         fail(OidcLoginFailure::loadFailedLine(this->displayName, url));
                     });
    QObject::connect(page, &QWebEnginePage::renderProcessTerminated, view,
                     [fail, url, this](QWebEnginePage::RenderProcessTerminationStatus status, int) {
                         if (!OidcLoginFailure::isAbnormalTermination(int(status)))
                             return;
                         fail(OidcLoginFailure::renderTerminatedLine(this->displayName, url,
                                                                     int(status)));
                     });

    watchdog->start();
    view->load(url);
    view->show();
    view->raise();
    view->activateWindow();

    QObject::connect(this->urlSchemeHandler, &VisIVOUrlSchemeHandler::callbackReceived, view,
                     &QWebEngineView::close);
    // The profile goes after the view that uses it.
    QObject::connect(view, &QWebEngineView::destroyed, profile, &QWebEngineProfile::deleteLater);
    // A window deleted before the attempt had an answer (not closed by the
    // user, not a failure it noticed) would otherwise leave no trace. This runs
    // from the destructor: it only reports, and the message box is queued.
    QObject::connect(view, &QObject::destroyed, this, [state, report, url, this]() {
        if (state->finished)
            return;
        state->finished = true;
        report(OidcLoginFailure::windowLostLine(this->displayName, url));
    });
    // The login window is not a child of anything, so the flow going away (the
    // application quitting) has to close it. It is not an error then.
    QObject::connect(this, &QObject::destroyed, view, [state, guarded]() {
        state->finished = true;
        if (guarded)
            guarded->close();
    });
}

void OIDCAuthorizationCodeFlow::authorizationCallbackReceived(const QVariantMap &data)
{
    QNetworkRequest req(this->auth->tokenUrl());
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_s);

    QUrlQuery postData;
    postData.addQueryItem(u"grant_type"_s, u"authorization_code"_s);
    this->putClientAuthentication(req, postData);
    postData.addQueryItem(u"redirect_uri"_s, this->auth->replyHandler()->callback());
    postData.addQueryItem(u"code"_s, data.value(u"code"_s).toString());
    // The verifier of the request this callback answers, used once.
    const QByteArray verifier = this->pkceVerifiers.take(data.value(u"state"_s).toString());
    if (!verifier.isEmpty())
        postData.addQueryItem(u"code_verifier"_s, QString::fromLatin1(verifier));
    const QByteArray postDataEncoded = postData.toString(QUrl::FullyEncoded).toUtf8();

    // A new sign-in supersedes anything still in flight (a startup restore,
    // a refresh of the previous session).
    const int at = ++this->session;
    this->restoring = false;
    auto reply = this->nam->post(req, postDataEncoded);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, at]() {
        reply->deleteLater();
        if (at != this->session)
            return;   // signed out, or signed in again, meanwhile

        if (reply->error()) {
            qCritical() << "Could not get user's tokens:" << reply->errorString();
            QMessageBox::critical(nullptr, u"Error"_s, reply->errorString());
            return;
        }

        this->tokensReceived(reply->readAll(), /*initialSignIn=*/true);
        emit this->granted();
    });
}

void OIDCAuthorizationCodeFlow::tokensReceived(const QByteArray &data, bool initialSignIn)
{
    const QJsonObject response = QJsonDocument::fromJson(data).object();
    this->accessToken = response.value("access_token"_L1).toString();
    // A refresh answer may or may not rotate the refresh token: keep the one we
    // have unless a new one came back, or the next refresh has nothing to use.
    // A new sign-in is a new session, possibly another user's: it never
    // inherits the previous refresh token.
    const QString rotated = response.value("refresh_token"_L1).toString();
    if (initialSignIn || !rotated.isEmpty())
        this->refreshToken = rotated;
    if (initialSignIn && rotated.isEmpty())
        this->forgetStoredSession();
    // Kept in the platform's secure store (never in the settings file), so the
    // next start can sign in again without the login page.
    this->storeSession();

    const int expiration = response.value("expires_in"_L1).toInt();
    if (expiration > 60) {
        this->refreshTimer->start((expiration - 60) * 1000);
    }
    if (!this->accessToken.isEmpty())
        emit this->accessTokenChanged();
}

void OIDCAuthorizationCodeFlow::refreshTokens()
{
    if (this->refreshToken.isEmpty()) {
        qWarning() << "Trying to refresh user's tokens but the user is no longer "
                      "logged in. Stopping the timer...";
        this->refreshTimer->stop();
        return;
    }

    QNetworkRequest req(this->auth->tokenUrl());
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_s);

    QUrlQuery postData;
    postData.addQueryItem(u"grant_type"_s, u"refresh_token"_s);
    this->putClientAuthentication(req, postData);
    postData.addQueryItem(u"refresh_token"_s, this->refreshToken);
    const QByteArray postDataEncoded = postData.toString(QUrl::FullyEncoded).toUtf8();

    // Whether this is the silent startup refresh is decided now, per request,
    // not when the answer comes back.
    const bool silent = this->restoring;
    this->restoring = false;
    const int at = this->session;
    auto reply = this->nam->post(req, postDataEncoded);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, at, silent]() {
        reply->deleteLater();
        if (at != this->session)
            return;   // signed out, or signed in again, meanwhile: not ours to apply

        if (reply->error()) {
            qCritical() << "Could not refresh user's tokens:" << reply->errorString();
            const int status =
                    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const bool refused = status == 400 || status == 401;
            if (silent && !refused) {
                // The SSO could not be reached at startup (no network, a
                // timeout): the stored token may still be good. Start signed
                // out, keep it for the next start, and say nothing.
                this->refreshTimer->stop();
                this->accessToken.clear();
                this->refreshToken.clear();
                return;
            }
            // The token was refused (expired, revoked): forget it everywhere.
            this->logout();
            if (!silent)
                QMessageBox::critical(nullptr, u"Error"_s, reply->errorString());
            return;
        }

        this->tokensReceived(reply->readAll());
        if (silent && this->hasTokens())
            emit this->granted();
    });
}
