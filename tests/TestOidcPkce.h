#ifndef TestOidcPkce_h
#define TestOidcPkce_h

#include <QObject>

/// PKCE (RFC 7636) for the desktop's OIDC sign-in: the challenge must be the
/// one the identity provider recomputes from the verifier we send.
class TestOidcPkce : public QObject
{
    Q_OBJECT
private slots:
    void challengeMatchesRfc7636Example();
    void verifierIsUnreservedAndLongEnough();
    void verifiersDiffer();
};

#endif
