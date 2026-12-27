#include "TestQuitWatchdog.h"

#include "app/QuitWatchdog.h"

#include <QSemaphore>
#include <QTest>

#include <memory>

using namespace std::chrono_literals;

namespace {

/// What a watchdog did instead of ending the process. Shared with its thread.
struct Ended
{
    QSemaphore fired;
    std::string stage;
};

visivo::QuitWatchdog::End record(const std::shared_ptr<Ended> &ended)
{
    return [ended](const std::string &stage, const std::string &) {
        ended->stage = stage;
        ended->fired.release();
    };
}

}   // namespace

void TestQuitWatchdog::endsAtTheDeadlineWithTheStage()
{
    const auto ended = std::make_shared<Ended>();
    visivo::QuitWatchdog watchdog(record(ended));
    watchdog.arm(50ms);
    watchdog.setStage("main window teardown");
    QVERIFY(ended->fired.tryAcquire(1, 5000));
    QCOMPARE(ended->stage, std::string("main window teardown"));
}

void TestQuitWatchdog::aLaterArmOnlyBringsTheEndCloser()
{
    const auto closer = std::make_shared<Ended>();
    visivo::QuitWatchdog brought(record(closer));
    brought.arm(60s);
    brought.arm(50ms);
    QVERIFY(closer->fired.tryAcquire(1, 5000));

    const auto kept = std::make_shared<Ended>();
    visivo::QuitWatchdog held(record(kept));
    held.arm(50ms);
    held.arm(60s);   // no step buys itself more time
    QVERIFY(kept->fired.tryAcquire(1, 5000));
}

void TestQuitWatchdog::aDisarmedWatchdogEndsNothing()
{
    const auto ended = std::make_shared<Ended>();
    visivo::QuitWatchdog watchdog(record(ended));
    watchdog.arm(100ms);
    watchdog.disarm();
    QVERIFY(!ended->fired.tryAcquire(1, 400));
}
