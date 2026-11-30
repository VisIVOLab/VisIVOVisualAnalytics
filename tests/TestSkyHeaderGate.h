#pragma once
// TestSkyHeaderGate.h
// QTest class for when a window fetches the header its sky is read from
// (SkyHeaderGate.h): once, off the paint path, repeated only after a pause.

#include <QObject>

class TestSkyHeaderGate : public QObject
{
    Q_OBJECT

private slots:
    void aNewWindowWantsTheHeaderOnce();
    void aHeaderThatArrivedIsNotAskedForAgain();
    void aFailedRequestIsRepeatedOnlyAfterThePause();
    void aRetryThatSucceedsEndsTheAsking();
};
