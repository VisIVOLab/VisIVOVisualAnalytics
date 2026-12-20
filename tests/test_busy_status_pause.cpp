// test_busy_status_pause.cpp
// While a window's busy indicator is paused (a progress strip or a modal box has
// the floor), it must not leave its own line in the status bar: "Opening x…" over
// the strip of a decompression that comes before the open said the wrong thing
// (issue #1013). The line is back when the pause ends.

#include "BusyStatus.h"

#include <QApplication>
#include <QMainWindow>
#include <QStatusBar>
#include <QTest>

using namespace Qt::StringLiterals;

class TestBusyStatusPause : public QObject
{
    Q_OBJECT
private slots:
    void aPauseTakesTheBusyLineDownAndTheEndOfItPutsItBack()
    {
        QMainWindow window;
        window.show();
        visivo::BusyStatus busy(&window, visivo::openingTexts(u"cube.fits.gz"_s));
        QCOMPARE(window.statusBar()->currentMessage(), u"Opening cube.fits.gz…"_s);
        {
            visivo::BusyPause pause;
            QVERIFY(window.statusBar()->currentMessage().isEmpty());
        }
        QCOMPARE(window.statusBar()->currentMessage(), u"Opening cube.fits.gz…"_s);
    }

    void aPauseLeavesAMessageThatIsNotTheIndicatorsOwn()
    {
        QMainWindow window;
        window.show();
        visivo::BusyStatus busy(&window, visivo::openingTexts(u"a.fits"_s));
        window.statusBar()->showMessage(u"Something else."_s);
        visivo::BusyPause pause;
        QCOMPARE(window.statusBar()->currentMessage(), u"Something else."_s);
    }
};

QTEST_MAIN(TestBusyStatusPause)
#include "test_busy_status_pause.moc"
