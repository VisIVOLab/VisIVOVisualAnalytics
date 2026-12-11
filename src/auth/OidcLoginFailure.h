#ifndef OidcLoginFailure_H
#define OidcLoginFailure_H

// OidcLoginFailure.h
// What the sign-in window reports when its web view cannot show the login page,
// kept apart from OIDCAuthorizationCodeFlow so it needs Qt Core only (and can be
// tested without QtWebEngine). Nothing here ever sees a query string, an
// authorization code, the state or a client credential: those are dropped when
// the URL is reduced to its host.

#include <QRect>
#include <QString>
#include <QUrl>

namespace OidcLoginFailure {

/// How long the login page may go without its load even starting before the
/// window is judged dead. A page that starts and then crawls over a slow link is
/// not a failure (the user can wait or close it); a web engine whose helper
/// process never came up never starts the load at all.
constexpr int kLoadStartTimeoutMs = 20000;

/// The part of a URL that is safe to publish: the host, nothing else.
inline QString hostOnly(const QUrl &url)
{
    const QString host = url.host();
    return host.isEmpty() ? QStringLiteral("(no host)") : host;
}

/// QWebEnginePage::RenderProcessTerminationStatus, by value, so this header
/// does not need QtWebEngine: Normal 0, Abnormal 1, Crashed 2, Killed 3.
inline bool isAbnormalTermination(int status)
{
    return status != 0;
}

inline QString terminationName(int status)
{
    switch (status) {
    case 0:
        return QStringLiteral("normal exit");
    case 1:
        return QStringLiteral("abnormal exit");
    case 2:
        return QStringLiteral("crashed");
    case 3:
        return QStringLiteral("killed");
    }
    return QStringLiteral("status %1").arg(status);
}

/// The Diagnostics lines; `service` is how the user names it ("the VLKB").
inline QString loadFailedLine(const QString &service, const QUrl &url)
{
    return QStringLiteral("Sign-in to %1: the login page (%2) could not be loaded.")
            .arg(service, hostOnly(url));
}

inline QString renderTerminatedLine(const QString &service, const QUrl &url, int status)
{
    return QStringLiteral("Sign-in to %1: the login page (%2) stopped, the web engine's render process %3.")
            .arg(service, hostOnly(url), terminationName(status));
}

inline QString neverStartedLine(const QString &service, const QUrl &url)
{
    return QStringLiteral("Sign-in to %1: the login page (%2) did not start loading within %3 s; "
                          "the web engine's helper process may not be running.")
            .arg(service, hostOnly(url))
            .arg(kLoadStartTimeoutMs / 1000);
}

/// A sign-in was asked for on a build that carries no client configuration.
inline QString notConfiguredLine(const QString &service)
{
    return QStringLiteral("Sign-in to %1 was requested, but this build has no endpoints or client "
                          "id configured (VISIVO_VLKB_* at build time): no login window can open.")
            .arg(service);
}

/// The login window was deleted before the attempt had an answer (not by the
/// user closing it, not by a failure it noticed): the sign-in just stopped.
inline QString windowLostLine(const QString &service, const QUrl &url)
{
    return QStringLiteral("Sign-in to %1: the login window (%2) was destroyed before the sign-in "
                          "finished.")
            .arg(service, hostOnly(url));
}

/// Where the login window opens: `want` bounded to the screen's free area,
/// centred on `anchor` (the window it was started from) when there is one, and
/// moved back inside the free area if centring pushed it out. The login window
/// is a top-level window with no parent, so it is placed explicitly.
inline QRect windowGeometry(const QSize &want, const QRect &available, const QRect &anchor)
{
    constexpr int kMargin = 40;
    const QSize room(qMax(1, available.width() - kMargin), qMax(1, available.height() - kMargin));
    const QSize size = want.boundedTo(room);
    QRect r(QPoint(0, 0), size);
    r.moveCenter(anchor.isValid() ? anchor.center() : available.center());
    r.moveLeft(qBound(available.left(), r.left(), available.right() - size.width() + 1));
    r.moveTop(qBound(available.top(), r.top(), available.bottom() - size.height() + 1));
    return r;
}

/// The message the user sees, once, when the login window is closed for failing.
inline QString userMessage(const QString &service)
{
    return QStringLiteral("The sign-in page for %1 could not be opened, so you are not signed in. "
                          "Check your network connection and try again. If it keeps happening, "
                          "open Diagnostics (View menu) to see what the web engine reported.")
            .arg(service);
}

}   // namespace OidcLoginFailure

#endif   // OidcLoginFailure_H
