// test_tool_run_strip.cpp
// The inline run strip of every long-running tool (issue #1011): its state
// machine (idle, running, done / failed / cancelled), the 400 ms show delay,
// what Cancel does for a backend task and for a synchronous request, and the
// status bar's fallback view.

#include "StatusMessageRoom.h"
#include "ToolRunStrip.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QHelpEvent>
#include <QLabel>
#include <QMainWindow>
#include <QStatusBar>
#include <QProgressBar>
#include <QPushButton>
#include <QTest>
#include <QToolTip>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace {

/// A tool block in miniature: a Compute button, and the strip that stands in for it.
struct Host
{
    QWidget window;
    QPushButton *compute{ nullptr };
    ToolRunStrip *strip{ nullptr };
    ToolRun run;

    Host()
    {
        auto *layout = new QVBoxLayout(&window);
        compute = new QPushButton(u"Compute"_s, &window);
        strip = new ToolRunStrip(&window);
        strip->replaceWhileShown(compute);
        layout->addWidget(compute);
        layout->addWidget(strip);
        strip->attach(&run);
        window.show();
    }
    QPushButton *cancelButton() const
    {
        for (QPushButton *b : strip->findChildren<QPushButton *>())
            return b;
        return nullptr;
    }
    QProgressBar *bar() const { return strip->findChild<QProgressBar *>(); }
};

}   // namespace

class TestToolRunStrip : public QObject
{
    Q_OBJECT
private slots:
    void aFastRunShowsNothing()
    {
        Host h;
        const quint64 id = h.run.begin(u"Estimating the noise"_s);
        QVERIFY(h.run.running());
        QVERIFY(!h.run.shown());
        QTest::qWait(100);
        QVERIFY(!h.strip->isVisible());
        QVERIFY(h.compute->isVisible());
        QVERIFY(h.run.finish(id, ToolRun::End::Done));
        QTest::qWait(500);   // past the delay: a finished run must not show late
        QVERIFY(!h.strip->isVisible());
        QVERIFY(h.compute->isVisible());
        QCOMPARE(h.run.state(), ToolRun::State::Done);
    }

    void aSlowRunTakesTheButtonsPlaceAndGivesItBack()
    {
        Host h;
        const quint64 id = h.run.begin(u"Computing the line-width map"_s);
        QTRY_VERIFY_WITH_TIMEOUT(h.strip->isVisible(), 1500);
        QVERIFY(!h.compute->isVisible());
        QVERIFY(h.strip->labelText().contains(u"Computing the line-width map"_s));
        QCOMPARE(h.bar()->maximum(), 0);   // indeterminate
        QVERIFY(h.cancelButton() && h.cancelButton()->isVisible());
        QVERIFY(h.run.finish(id, ToolRun::End::Done));
        QVERIFY(!h.strip->isVisible());
        QVERIFY(h.compute->isVisible());
    }

    void theDelayCountsFromTheRequest()
    {
        Host h;
        ToolRun::Options options;
        options.requestedAt.start();
        QTest::qWait(350);   // the user asked 350 ms before the work began
        h.run.begin(u"Opening"_s, options);
        QVERIFY(!h.run.shown() || h.run.elapsedMs() >= 400);
        QTRY_VERIFY_WITH_TIMEOUT(h.strip->isVisible(), 300);   // 50 ms later, not 400
        QVERIFY(h.run.elapsedMs() >= 350);
    }

    void aMeasuredRunHasADeterminateBar()
    {
        Host h;
        ToolRun::Options options;
        options.delayMs = 0;
        const quint64 id = h.run.begin(u"Decompressing"_s, options);
        QVERIFY(h.strip->isVisible());
        h.run.setPercent(40);
        QCOMPARE(h.bar()->maximum(), 100);
        QCOMPARE(h.bar()->value(), 40);
        QVERIFY(h.strip->labelText().contains(u"40"_s));
        h.run.setPercent(-1);
        QCOMPARE(h.bar()->maximum(), 0);
        h.run.finish(id, ToolRun::End::Done);
    }

    void cancellingASynchronousRunStopsWaitingAndSaysSo()
    {
        Host h;
        int freed = 0;
        ToolRun::Options options;
        options.delayMs = 0;
        options.onCancel = [&freed]() { ++freed; };
        const quint64 id = h.run.begin(u"Estimating the noise"_s, options);
        QVERIFY(h.cancelButton()->isVisible());
        QTest::mouseClick(h.cancelButton(), Qt::LeftButton);
        QCOMPARE(h.run.state(), ToolRun::State::Cancelled);
        QCOMPARE(freed, 1);
        QVERIFY(h.strip->labelText().contains(u"Stopped: the result was discarded."_s));
        QVERIFY(h.compute->isVisible());   // the tool can run again
        QVERIFY(!h.cancelButton()->isVisible());
        // The answer that arrives later is not the strip's any more.
        QVERIFY(!h.run.finish(id, ToolRun::End::Done));
        QCOMPARE(h.run.state(), ToolRun::State::Cancelled);
    }

    void cancellingATaskAsksTheWorkerAndWaitsForIt()
    {
        Host h;
        auto control = std::make_shared<visivo::BackendTaskControl>();
        ToolRun::Options options;
        options.delayMs = 0;
        options.control = control;
        const quint64 id = h.run.begin(u"Computing the moment map"_s, options);
        QTest::mouseClick(h.cancelButton(), Qt::LeftButton);
        QVERIFY(control->aborted());
        QCOMPARE(control->currentPhase(), visivo::TaskPhase::Cancelling);
        QCOMPARE(h.run.state(), ToolRun::State::Running);   // the backend still has to answer
        QVERIFY(h.run.cancelling());
        QVERIFY(!h.cancelButton()->isEnabled());            // not pressed twice
        QVERIFY(h.strip->labelText().contains(u"cancelling"_s));
        QVERIFY(h.run.finish(id, ToolRun::End::Cancelled));
        QCOMPARE(h.run.state(), ToolRun::State::Cancelled);
        QVERIFY(h.strip->labelText().contains(u"Cancelled"_s));
    }

    void aFailedRunLeavesItsReasonUntilTheNextRun()
    {
        Host h;
        ToolRun::Options options;
        options.delayMs = 0;
        quint64 id = h.run.begin(u"Stacking"_s, options);
        QVERIFY(h.run.finish(id, ToolRun::End::Failed, u"The cubes differ in size."_s));
        QVERIFY(h.strip->isVisible());
        QCOMPARE(h.strip->labelText(), u"The cubes differ in size."_s);
        QVERIFY(h.compute->isVisible());   // correct the parameters and run again
        id = h.run.begin(u"Stacking"_s, options);
        QVERIFY(!h.strip->labelText().contains(u"differ"_s));
        h.run.finish(id, ToolRun::End::Done);
        QVERIFY(!h.strip->isVisible());
    }

    void aNewerRunSupersedesAnOlderOne()
    {
        Host h;
        const quint64 first = h.run.begin(u"A"_s);
        const quint64 second = h.run.begin(u"B"_s);
        QVERIFY(first != second);
        QVERIFY(!h.run.finish(first, ToolRun::End::Done));
        QVERIFY(h.run.running());
        QVERIFY(h.run.finish(second, ToolRun::End::Done));
    }

    void abandoningARunEndsItAndAbortsItsTask()
    {
        Host h;
        auto control = std::make_shared<visivo::BackendTaskControl>();
        ToolRunOptions options;
        options.control = control;
        options.delayMs = 0;
        const quint64 id = h.run.begin(u"A"_s, options);
        QVERIFY(h.run.running());
        h.run.abandon();
        QVERIFY(!h.run.running());
        QVERIFY(control->aborted());
        QVERIFY(!h.run.finish(id, ToolRun::End::Done));   // its late answer finds nothing to end
        QVERIFY(!h.strip->isVisible());
    }

    void theStatusBarViewYieldsToTheBlockAndTakesOverWhenItIsGone()
    {
        auto host = std::make_unique<Host>();
        QWidget statusBar;   // stands in for the window's status bar
        statusBar.show();
        auto *fallback = new ToolRunStrip(&statusBar);
        fallback->attach(&host->run, ToolRunStrip::Role::Fallback);
        ToolRun::Options options;
        options.delayMs = 0;
        const quint64 id = host->run.begin(u"Computing"_s, options);
        QVERIFY(host->strip->isVisible());
        QVERIFY(!fallback->isVisible());   // the block shows it: one place only
        host->window.hide();               // the tool was switched off mid-run
        host->run.setPercent(10);          // a tick redraws the views
        QVERIFY(fallback->isVisible());
        QVERIFY(fallback->labelText().contains(u"Computing"_s));
        host->run.finish(id, ToolRun::End::Done);
        QVERIFY(!fallback->isVisible());
    }

    void aStatusBarStripDropsTheNoteOfAStoppedRunAfterAWhile()
    {
        Host h;
        auto *bar = new ToolRunStrip(&h.window);
        bar->setCompact(true);
        bar->setNoteLifetimeMs(60);
        bar->attach(&h.run);
        ToolRun::Options options;
        options.delayMs = 0;
        const quint64 id = h.run.begin(u"Computing"_s, options);
        h.run.finish(id, ToolRun::End::Cancelled, u"Stopped."_s);
        QVERIFY(bar->isVisible());
        QVERIFY(bar->labelText().contains(u"Stopped."_s));
        QTRY_VERIFY_WITH_TIMEOUT(!bar->isVisible(), 2000);
        // The block's own strip keeps the note until the next run.
        QVERIFY(h.strip->isVisible());
    }

    void aStatusBarStripKeepsAFailureUntilTheNextRunOrDismiss()
    {
        Host h;
        auto *bar = new ToolRunStrip(&h.window);
        bar->setCompact(true);
        bar->setNoteLifetimeMs(60);   // a stop would be gone by now
        bar->attach(&h.run);
        ToolRun::Options options;
        options.delayMs = 0;
        h.run.finish(h.run.begin(u"Computing"_s, options), ToolRun::End::Failed, u"It failed."_s);
        QTest::qWait(400);
        QVERIFY(bar->isVisible());
        QVERIFY(bar->labelText().contains(u"It failed."_s));
        QPushButton *dismiss = nullptr;
        for (QPushButton *b : bar->findChildren<QPushButton *>())
            dismiss = b;
        QVERIFY(dismiss && dismiss->isVisible());
        QCOMPARE(dismiss->text(), u"Dismiss"_s);
        dismiss->click();
        QVERIFY(!bar->isVisible());
        QCOMPARE(h.run.state(), ToolRun::State::Idle);
        // The next run takes the place of a failure that was not dismissed.
        h.run.finish(h.run.begin(u"Computing"_s, options), ToolRun::End::Failed, u"Again."_s);
        QVERIFY(bar->isVisible());
        h.run.begin(u"Computing"_s, options);
        QVERIFY(bar->labelText().startsWith(u"Computing"_s));
    }

    void aFailedRunInTheStatusBarKeepsItsFullReasonInTheTooltipOfTheVisibleText()
    {
        QMainWindow window;
        window.resize(900, 300);
        ToolRun run;
        ToolRunStrip *strip = ToolRunStrip::inStatusBar(&window, &run);
        window.show();
        const QString reason =
                u"Could not open m81_cube.fits.gz: The backend could not open this dataset. "
                u"The file is truncated at byte 1048576 of 4194304; download it again. Supported "
                u"formats: FITS (image, cube), HDF5, Gadget, VOTable and simulation data."_s;
        ToolRun::Options options;
        options.delayMs = 0;
        run.finish(run.begin(u"Opening m81_cube.fits.gz"_s, options), ToolRun::End::Failed, reason);
        QVERIFY(strip->isVisible());
        // The text on screen is cut to a third of the window...
        QVERIFY(strip->labelText().size() < reason.size());
        QVERIFY(strip->labelText().endsWith(u"…"_s));
        // ...and the whole reason is the tooltip, of the label that shows it and of the strip.
        // Broken into lines (Qt does not wrap a plain tooltip), with nothing lost.
        QString tip = strip->labelToolTip();
        QVERIFY(tip.contains(u'\n'));
        QCOMPARE(tip.remove(u'\n'), reason);
        QCOMPARE(strip->toolTip().remove(u'\n'), reason);
        QLabel *label = strip->findChild<QLabel *>();
        QVERIFY(label && label->isVisible());
        QCOMPARE(label->toolTip(), strip->labelToolTip());
        // A stop keeps its sentence the same way; a new run clears the old tip.
        run.finish(run.begin(u"Opening b"_s, options), ToolRun::End::Cancelled,
                   u"Opening b cancelled."_s);
        QCOMPARE(strip->labelToolTip(), u"Opening b cancelled."_s);
        run.reset();
        QVERIFY(strip->labelToolTip().isEmpty());
    }

    void dismissingAFailureWorksWhateverTheStatusBarSaidMeanwhile()
    {
        // The window as the application builds it, with status messages coming and going and a
        // second strip beside the first (the window has one per kind of work).
        QMainWindow window;
        window.resize(900, 300);
        window.statusBar()->addPermanentWidget(new QLabel(u"Local backend    "_s, &window));
        visivo::StatusMessageRoom::attach(window.statusBar());
        ToolRun other;
        ToolRunStrip::inStatusBar(&window, &other);
        ToolRun run;
        ToolRunStrip *strip = ToolRunStrip::inStatusBar(&window, &run);
        window.show();
        ToolRun::Options options;
        options.delayMs = 0;
        run.finish(run.begin(u"Opening v.fits"_s, options), ToolRun::End::Failed,
                   u"Could not open v.fits: not a velocity field."_s);
        QVERIFY(strip->isVisible());
        // A message comes and goes while the failure is up (folding and restoring the bar).
        window.statusBar()->showMessage(u"Opening something else…"_s, 0);
        QTest::qWait(30);
        window.statusBar()->clearMessage();
        QTest::qWait(30);
        QVERIFY(strip->isVisible());
        QPushButton *dismiss = nullptr;
        for (QPushButton *b : strip->findChildren<QPushButton *>())
            dismiss = b;
        QVERIFY(dismiss && dismiss->isVisible());
        // Pressed and released over the button itself (QTest sends to the widget it is given,
        // so a window-level click would not reach it).
        QTest::mouseClick(dismiss, Qt::LeftButton);
        QCOMPARE(run.state(), ToolRun::State::Idle);
        QVERIFY(!strip->isVisible());
        // And it stays gone when a later message folds and restores the bar.
        window.statusBar()->showMessage(u"Velocity field opened"_s, 0);
        QTest::qWait(30);
        window.statusBar()->clearMessage();
        QTest::qWait(30);
        QVERIFY(!strip->isVisible());
    }

    void aStripFoldedAwayForAMessageDoesNotComeBackEmptyOrStale()
    {
        // A narrow bar: a long message folds the strip away, and what the run says meanwhile
        // (dismissed from elsewhere, or a newer failure) is what is on screen afterwards.
        QMainWindow window;
        window.resize(420, 200);
        window.statusBar()->addPermanentWidget(new QLabel(u"Local backend    "_s, &window));
        visivo::StatusMessageRoom::attach(window.statusBar());
        ToolRun run;
        ToolRunStrip *strip = ToolRunStrip::inStatusBar(&window, &run);
        window.show();
        ToolRun::Options options;
        options.delayMs = 0;
        run.finish(run.begin(u"Opening v.fits"_s, options), ToolRun::End::Failed,
                   u"Could not open v.fits: not a velocity field."_s);
        QVERIFY(strip->isVisible());
        window.statusBar()->showMessage(
                u"Could not open something else at all, with a long reason to read"_s, 0);
        QTest::qWait(30);
        QVERIFY(!strip->isVisible());   // folded away for the message
        run.reset();                     // the failure is put away meanwhile
        window.statusBar()->clearMessage();
        QTest::qWait(30);
        QVERIFY(!strip->isVisible());   // nothing to say: it stays away
        // And a failure that arrives while it is folded shows when the message goes.
        window.statusBar()->showMessage(
                u"Could not open something else at all, with a long reason to read"_s, 0);
        QTest::qWait(30);
        run.finish(run.begin(u"Opening w.fits"_s, options), ToolRun::End::Failed, u"Second."_s);
        window.statusBar()->clearMessage();
        QTest::qWait(30);
        QVERIFY(strip->isVisible());
        QVERIFY(strip->labelText().contains(u"Second."_s));
    }

    void aStripShownByAnotherHidesAgainWhenItsRunHasNothingToSay()
    {
        // The same predicate as refresh(): a fallback view while the block's own is on screen,
        // and a stop whose remark has gone, are shown by someone else and hide again.
        QMainWindow window;
        window.resize(900, 300);
        window.show();
        ToolRun::Options options;
        options.delayMs = 0;

        ToolRun blockRun;
        auto *block = new ToolRunStrip(&window);   // the tool's own block: a primary view
        block->attach(&blockRun);
        window.setCentralWidget(block);
        ToolRunStrip *fallback = ToolRunStrip::inStatusBar(&window, &blockRun,
                                                           ToolRunStrip::Role::Fallback);
        blockRun.finish(blockRun.begin(u"Computing"_s, options), ToolRun::End::Failed, u"No."_s);
        QVERIFY(block->isVisible());
        QVERIFY(!fallback->isVisible());   // yields to the block
        fallback->show();
        QTest::qWait(30);
        QVERIFY(!fallback->isVisible());

        ToolRun stopRun;
        ToolRunStrip *bar = ToolRunStrip::inStatusBar(&window, &stopRun);
        bar->setNoteLifetimeMs(40);
        stopRun.finish(stopRun.begin(u"Opening"_s, options), ToolRun::End::Cancelled, u"Stopped."_s);
        QVERIFY(bar->isVisible());
        QTest::qWait(300);                  // the remark has expired
        QVERIFY(!bar->isVisible());
        bar->show();
        QTest::qWait(30);
        QVERIFY(!bar->isVisible());
    }

    void hoveringTheRedTextOfAFailedRunShowsTheWholeReason()
    {
        // The window as the application builds it: a badge, the message room, a strip.
        QMainWindow window;
        window.resize(1280, 400);
        window.statusBar()->addPermanentWidget(new QLabel(u"Local backend    "_s, &window));
        visivo::StatusMessageRoom::attach(window.statusBar());
        ToolRun run;
        ToolRunStrip::inStatusBar(&window, &run);
        window.show();
        const QString reason =
                u"Could not open trunc.fits: The backend could not open this dataset. The file is "
                u"truncated at byte 100 of 5000; download it again."_s;
        ToolRun::Options options;
        options.delayMs = 0;
        window.statusBar()->showMessage(u"Could not open trunc.fits."_s, 12000);
        run.finish(run.begin(u"Opening trunc.fits"_s, options), ToolRun::End::Failed, reason);
        QTest::qWait(50);
        // What is under the pointer over the text is the label, and the hover reaches a tip.
        QLabel *label = window.statusBar()->findChild<ToolRunStrip *>()->findChild<QLabel *>();
        QVERIFY(label && label->isVisible());
        const QPoint inside = label->mapTo(&window, label->rect().center());
        QCOMPARE(window.childAt(inside), label);
        QHelpEvent help(QEvent::ToolTip, inside, window.mapToGlobal(inside));
        QApplication::sendEvent(label, &help);
        QVERIFY(QToolTip::isVisible());
        QString shown = QToolTip::text();
        QCOMPARE(shown.remove(u'\n'), reason);
        QToolTip::hideText();
        // The reason of a failure stays until the next run: a later message does not take
        // the strip away, nor does time.
        window.statusBar()->showMessage(u"Opening other.fits…"_s, 0);
        QTest::qWait(300);
        QVERIFY(label->isVisible());
    }

    void theDismissButtonDoesNotMakeTheStatusBarTaller()
    {
        QMainWindow window;
        window.resize(1280, 300);
        ToolRun run;
        ToolRunStrip *strip = ToolRunStrip::inStatusBar(&window, &run);
        window.show();
        QLabel *label = strip->findChild<QLabel *>();
        QPushButton *button = strip->findChild<QPushButton *>();
        ToolRun::Options options;
        options.delayMs = 0;
        // Running (Cancel and the bar) and failed (Dismiss): one line of the text beside it.
        run.begin(u"Opening a.fits"_s, options);
        QVERIFY(button->isVisible());
        QCOMPARE(button->text(), u"Cancel"_s);
        QVERIFY2(strip->sizeHint().height() <= label->sizeHint().height() + 6,
                 qPrintable(QString::number(strip->sizeHint().height()) + u" vs "_s
                            + QString::number(label->sizeHint().height())));
        run.finish(run.currentId(), ToolRun::End::Failed, u"It failed."_s);
        QVERIFY(button->isVisible());
        QCOMPARE(button->text(), u"Dismiss"_s);
        QVERIFY2(strip->sizeHint().height() <= label->sizeHint().height() + 6,
                 qPrintable(QString::number(strip->sizeHint().height()) + u" vs "_s
                            + QString::number(label->sizeHint().height())));
        QVERIFY(!button->toolTip().isEmpty());
        // A reset (a new open) takes an old failure off the strip.
        run.reset();
        QVERIFY(!strip->isVisible());
    }

    void aTaskRunAsOneRequestOffersNoCancel()
    {
        Host h;
        auto control = std::make_shared<visivo::BackendTaskControl>();
        ToolRun::Options options;
        options.control = control;
        options.delayMs = 0;
        h.run.begin(u"Computing"_s, options);
        QVERIFY(h.cancelButton()->isVisible());
        control->setPhase(visivo::TaskPhase::Synchronous);
        h.run.setPercent(5);   // a redraw
        QVERIFY(!h.cancelButton()->isVisible());
        QVERIFY(!h.run.cancellable());
        QTest::qWait(10);
        h.run.requestCancel();
        QVERIFY(!control->aborted());
        QVERIFY(h.strip->labelText().contains(u"cannot be cancelled"_s));
    }

    void aRunNobodyCollectsAbortsItsTask()
    {
        auto control = std::make_shared<visivo::BackendTaskControl>();
        {
            ToolRun run;
            ToolRun::Options options;
            options.control = control;
            run.begin(u"Computing"_s, options);
        }   // the window closed
        QVERIFY(control->aborted());
    }
};

QTEST_MAIN(TestToolRunStrip)
#include "test_tool_run_strip.moc"
