#include "TestSkyHeaderGate.h"

#include "gui/SkyHeaderGate.h"

#include <QtTest>

void TestSkyHeaderGate::aNewWindowWantsTheHeaderOnce()
{
    SkyHeaderGate gate;
    QVERIFY(gate.wantsRequest(0));
    gate.requested();
    // A paint while the request is on its way starts nothing, however often it runs.
    QVERIFY(gate.pending());
    for (qint64 t = 0; t < 100000; t += 7)
        QVERIFY(!gate.wantsRequest(t));
}

void TestSkyHeaderGate::aHeaderThatArrivedIsNotAskedForAgain()
{
    SkyHeaderGate gate;
    gate.requested();
    gate.finished(true, 250);
    QVERIFY(gate.arrived());
    QVERIFY(!gate.pending());
    // Whether or not it held a sky, it is not fetched again, now or much later.
    QVERIFY(!gate.wantsRequest(251));
    QVERIFY(!gate.wantsRequest(10'000'000));
}

void TestSkyHeaderGate::aFailedRequestIsRepeatedOnlyAfterThePause()
{
    SkyHeaderGate gate;
    gate.requested();
    gate.finished(false, 1000);
    QVERIFY(!gate.arrived());
    QVERIFY(!gate.pending());
    QVERIFY(!gate.wantsRequest(1001));
    QVERIFY(!gate.wantsRequest(1000 + SkyHeaderGate::kRetryAfterMs));
    QVERIFY(gate.wantsRequest(1000 + SkyHeaderGate::kRetryAfterMs + 1));
    // The retry, once started, is again the only one.
    gate.requested();
    QVERIFY(!gate.wantsRequest(1000 + 2 * SkyHeaderGate::kRetryAfterMs));
}

void TestSkyHeaderGate::aRetryThatSucceedsEndsTheAsking()
{
    SkyHeaderGate gate;
    gate.requested();
    gate.finished(false, 0);
    gate.requested();
    gate.finished(true, 20000);
    QVERIFY(gate.arrived());
    QVERIFY(!gate.wantsRequest(1'000'000));
}
