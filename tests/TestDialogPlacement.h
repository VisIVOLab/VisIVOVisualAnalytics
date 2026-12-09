#pragma once
// TestDialogPlacement.h
// QTest class for where the main window's confirmations open (DialogPlacement.h):
// over the window the user is in, inside its screen. Pure geometry.

#include <QObject>

class TestDialogPlacement : public QObject
{
    Q_OBJECT

private slots:
    void aDialogIsCentredOnTheWindowTheUserIsIn();
    void aWindowOnAScreenThatIsGoneCentresOnTheScreen();
    void aDialogNearTheEdgeStaysInsideTheScreen();
    void aDialogLargerThanTheScreenStartsAtItsCorner();
};
