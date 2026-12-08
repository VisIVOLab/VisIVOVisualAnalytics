// test_link_views_message.cpp
// See TestLinkViewsMessage.h.

#include "TestLinkViewsMessage.h"

#include "LinkViewsMessage.h"

#include <QTest>

namespace lv = visivo::linkviews;

void TestLinkViewsMessage::withNoPeerTheLineSaysNothingFollowsYet()
{
    const QString s = lv::statusText(0, 0);
    QVERIFY(s.startsWith(QStringLiteral("Linked views: on")));
    QVERIFY(s.contains(QStringLiteral("nothing follows")));
}

void TestLinkViewsMessage::withPeersTheLineCountsThemAndSaysWhoWasBroughtIn()
{
    // Already linked peers: counted, no one brought in.
    const QString already = lv::statusText(2, 0);
    QVERIFY(already.contains(QStringLiteral("2 linked viewer(s)")));
    QVERIFY(!already.contains(QStringLiteral("brought in")));
    // Pressing Linked in one of two cube windows brings the other in.
    const QString one = lv::statusText(1, 1);
    QVERIFY(one.contains(QStringLiteral("1 linked viewer(s)")));
    QVERIFY(one.contains(QStringLiteral("1 cube window(s) brought in")));
    QVERIFY(one.contains(QStringLiteral("leave the group")));
}
