#include "TestOidcLoginFailure.h"

#include "auth/OidcLoginFailure.h"

#include <QtTest>

namespace {
const QUrl kLogin(QStringLiteral("https://idp.example.org:8443/auth?client_id=abc&client_secret=hush"
                                 "&state=STATE123&code_challenge=CHAL&redirect_uri=http://localhost"));
}

void TestOidcLoginFailure::hostOnlyDropsQueryAndCredentials()
{
    const QString host = OidcLoginFailure::hostOnly(kLogin);
    QCOMPARE(host, QStringLiteral("idp.example.org"));
    QVERIFY(!host.contains(QStringLiteral("hush")));
    QVERIFY(!host.contains(QStringLiteral("STATE123")));

    const QUrl withUserInfo(QStringLiteral("https://user:pw@idp.example.org/auth"));
    QCOMPARE(OidcLoginFailure::hostOnly(withUserInfo), QStringLiteral("idp.example.org"));
}

void TestOidcLoginFailure::hostOnlyOfUrlWithoutHost()
{
    QCOMPARE(OidcLoginFailure::hostOnly(QUrl()), QStringLiteral("(no host)"));
}

void TestOidcLoginFailure::onlyAbnormalTerminationIsFailure()
{
    QVERIFY(!OidcLoginFailure::isAbnormalTermination(0));   // normal exit
    QVERIFY(OidcLoginFailure::isAbnormalTermination(1));    // abnormal exit
    QVERIFY(OidcLoginFailure::isAbnormalTermination(2));    // crashed
    QVERIFY(OidcLoginFailure::isAbnormalTermination(3));    // killed
    QCOMPARE(OidcLoginFailure::terminationName(2), QStringLiteral("crashed"));
    QCOMPARE(OidcLoginFailure::terminationName(9), QStringLiteral("status 9"));
}

void TestOidcLoginFailure::linesCarryHostAndStatusNotQuery()
{
    const QString service = QStringLiteral("the VLKB");
    const QStringList lines = {
        OidcLoginFailure::loadFailedLine(service, kLogin),
        OidcLoginFailure::renderTerminatedLine(service, kLogin, 3),
        OidcLoginFailure::neverStartedLine(service, kLogin),
    };
    for (const QString &line : lines) {
        QVERIFY2(line.contains(QStringLiteral("idp.example.org")), qPrintable(line));
        QVERIFY2(line.contains(service), qPrintable(line));
        for (const char *secret : { "hush", "STATE123", "CHAL", "client_id", "8443" })
            QVERIFY2(!line.contains(QLatin1String(secret)), qPrintable(line));
    }
    QVERIFY(lines.at(1).contains(QStringLiteral("killed")));
    QVERIFY(lines.at(2).contains(QStringLiteral("20 s")));
}

void TestOidcLoginFailure::userMessageNamesServiceAndDiagnostics()
{
    const QString msg = OidcLoginFailure::userMessage(QStringLiteral("the VLKB"));
    QVERIFY(msg.contains(QStringLiteral("the VLKB")));
    QVERIFY(msg.contains(QStringLiteral("Diagnostics")));
}
