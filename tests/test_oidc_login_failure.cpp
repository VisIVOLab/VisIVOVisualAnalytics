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

void TestOidcLoginFailure::windowLostAndNotConfiguredLines()
{
    const QString service = QStringLiteral("the VLKB");
    const QString lost = OidcLoginFailure::windowLostLine(service, kLogin);
    QVERIFY(lost.contains(service));
    QVERIFY(lost.contains(QStringLiteral("idp.example.org")));
    QVERIFY(lost.contains(QStringLiteral("destroyed")));
    for (const char *secret : { "hush", "STATE123", "CHAL" })
        QVERIFY2(!lost.contains(QLatin1String(secret)), qPrintable(lost));

    const QString off = OidcLoginFailure::notConfiguredLine(service);
    QVERIFY(off.contains(service));
    QVERIFY(off.contains(QStringLiteral("no endpoints or client id")));
}

void TestOidcLoginFailure::windowGeometryCentresOnTheDialog()
{
    const QRect screen(0, 0, 2000, 1200);
    const QRect dialog(900, 500, 400, 300);   // centre (1100, 650)
    const QRect r = OidcLoginFailure::windowGeometry(QSize(1024, 768), screen, dialog);
    QCOMPARE(r.size(), QSize(1024, 768));
    QCOMPARE(r.center(), dialog.center());
    QVERIFY(screen.contains(r));
}

void TestOidcLoginFailure::windowGeometryStaysOnTheScreen()
{
    // A dialog near the right edge of a small screen: centring would push the
    // window out, and the screen is smaller than the wanted size.
    const QRect screen(100, 50, 1000, 700);
    const QRect dialog(850, 600, 200, 100);
    const QRect r = OidcLoginFailure::windowGeometry(QSize(1024, 768), screen, dialog);
    QVERIFY(r.width() <= screen.width());
    QVERIFY(r.height() <= screen.height());
    QVERIFY2(screen.contains(r), qPrintable(QStringLiteral("%1,%2 %3x%4")
                                                    .arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height())));

    const QRect big(0, 0, 3000, 2000);
    const QRect corner(2900, 1900, 100, 100);
    QVERIFY(big.contains(OidcLoginFailure::windowGeometry(QSize(1024, 768), big, corner)));
}

void TestOidcLoginFailure::windowGeometryWithoutAnchorCentresOnScreen()
{
    const QRect screen(0, 0, 1920, 1080);
    const QRect r = OidcLoginFailure::windowGeometry(QSize(1024, 768), screen, QRect());
    QCOMPARE(r.size(), QSize(1024, 768));
    QVERIFY(qAbs(r.center().x() - screen.center().x()) <= 1);
    QVERIFY(qAbs(r.center().y() - screen.center().y()) <= 1);
}
