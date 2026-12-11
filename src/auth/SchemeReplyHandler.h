#ifndef SchemeReplyHandler_H
#define SchemeReplyHandler_H

#include <QAbstractOAuthReplyHandler>

/// The reply handler QOAuth2AuthorizationCodeFlow needs for its redirect URI.
/// The redirect is the vlva://callback address, answered inside the login
/// window by VisIVOUrlSchemeHandler and exchanged for tokens by
/// OIDCAuthorizationCodeFlow itself, so nothing reaches this handler and it
/// listens on no port (the HTTP server handler was never asked to listen).
class SchemeReplyHandler : public QAbstractOAuthReplyHandler
{
    Q_OBJECT

public:
    explicit SchemeReplyHandler(QObject *parent = nullptr);

    QString callback() const override;
    /// Unused: the token exchange is not made through Qt's flow.
    void networkReplyFinished(QNetworkReply *reply) override;
};

#endif
