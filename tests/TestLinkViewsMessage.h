#pragma once
// TestLinkViewsMessage.h
// QTest class for the status line of Link Views (issue #753; LinkViewsMessage.h).

#include <QObject>

class TestLinkViewsMessage : public QObject
{
    Q_OBJECT

private slots:
    void withNoPeerTheLineSaysNothingFollowsYet();
    void withPeersTheLineCountsThemAndSaysWhoWasBroughtIn();
};
