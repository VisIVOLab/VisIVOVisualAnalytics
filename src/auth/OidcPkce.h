#ifndef OidcPkce_H
#define OidcPkce_H

// OidcPkce.h
// Proof Key for Code Exchange (RFC 7636) for the desktop's OIDC sign-in.
// Kept apart from OIDCAuthorizationCodeFlow so it depends on Qt Core only.

#include <QByteArray>

namespace OidcPkce {
/// A fresh code verifier: 32 random bytes, base64url without padding (43 characters).
QByteArray newVerifier();
/// The S256 code challenge of a verifier: base64url(SHA-256(verifier)), no padding.
QByteArray challenge(const QByteArray &verifier);
}

#endif   // OidcPkce_H
