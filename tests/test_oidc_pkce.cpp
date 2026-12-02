#include "TestOidcPkce.h"

#include "auth/OidcPkce.h"

#include <QRegularExpression>
#include <QtTest>

void TestOidcPkce::challengeMatchesRfc7636Example()
{
    // RFC 7636, Appendix B.
    QCOMPARE(OidcPkce::challenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
             QByteArray("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
}

void TestOidcPkce::verifierIsUnreservedAndLongEnough()
{
    // RFC 7636, 4.1: 43 to 128 characters from [A-Z a-z 0-9 - . _ ~].
    const QByteArray verifier = OidcPkce::newVerifier();
    QVERIFY(verifier.size() >= 43 && verifier.size() <= 128);
    static const QRegularExpression unreserved(QStringLiteral("^[A-Za-z0-9._~-]+$"));
    QVERIFY(unreserved.match(QString::fromLatin1(verifier)).hasMatch());
}

void TestOidcPkce::verifiersDiffer()
{
    QVERIFY(OidcPkce::newVerifier() != OidcPkce::newVerifier());
}
