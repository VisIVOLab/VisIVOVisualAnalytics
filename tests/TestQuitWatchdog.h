#pragma once
// TestQuitWatchdog.h
// QTest class for the bound on the exit (QuitWatchdog.h): it ends the process
// at its deadline, a later arm only brings that closer, and it says the stage.
// Ending a real process is VisIVOQuitExitTest --stalled-pool / --stalled-static.

#include <QObject>

class TestQuitWatchdog : public QObject
{
    Q_OBJECT

private slots:
    void endsAtTheDeadlineWithTheStage();
    void aLaterArmOnlyBringsTheEndCloser();
    void aDisarmedWatchdogEndsNothing();
};
