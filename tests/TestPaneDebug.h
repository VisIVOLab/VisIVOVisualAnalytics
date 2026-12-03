#pragma once
// TestPaneDebug.h
// QTest class for the VISIVO_PANE_DEBUG timing log (app/PaneDebug.h): which values turn it
// on, and the shape of a line.

#include <QObject>

class TestPaneDebug : public QObject
{
    Q_OBJECT

private slots:
    void switch_isOffWhenUnsetOrFalse();
    void switch_isOnForAnyOtherValue();
    void line_namesWhoWhatAndHowLong();
    void line_aMarkHasNoDuration();
    void phase_endedTwiceIsHarmless();
};
