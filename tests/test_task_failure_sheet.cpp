// test_task_failure_sheet.cpp
// A backend task that failed closes its progress sheet and puts the reason in
// front: the sheet must not come back (a task that failed within the sheet's
// 400 ms delay left its delayed show pending, which fired inside the message
// box's event loop and put "cancelling the task" over the error), and the box
// has a title, a headline and the backend's own words.

#include "ToolProgressSheet.h"

#include <QApplication>
#include <QEventLoop>
#include <QMessageBox>
#include <QPointer>
#include <QProgressDialog>
#include <QTest>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace {

void spin(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

/// Runs @p body from inside an event loop, as a completion handler runs: a
/// deleteLater() made there is not carried out by a loop nested in it (the
/// message box's own), which is how the sheet outlived its close.
template<typename F> void inOuterLoop(F body)
{
    QEventLoop outer;
    QTimer::singleShot(0, &outer, [&]() {
        body();
        outer.quit();
    });
    outer.exec();
}

QList<QProgressDialog *> visibleSheets()
{
    QList<QProgressDialog *> out;
    for (QWidget *w : QApplication::topLevelWidgets())
        if (auto *sheet = qobject_cast<QProgressDialog *>(w); sheet && sheet->isVisible())
            out << sheet;
    return out;
}

}   // namespace

class TestTaskFailureSheet : public QObject
{
    Q_OBJECT
private slots:
    void aTaskThatFailedAtOnceLeavesNoSheetOverTheError()
    {
        inOuterLoop([&]() {
            QWidget owner;
            owner.show();
            auto control = std::make_shared<visivo::BackendTaskControl>();
            QPointer<QProgressDialog> sheet = visivo::showTaskProgressSheet(&owner, u"Smoothing"_s,
                                                                            control);
            // Failed before the sheet was due (400 ms): its delayed show is pending.
            QVERIFY(!sheet->isVisible());
            QPointer<QMessageBox> box = visivo::showTaskFailure(
                    &owner, &sheet, u"Smoothed Slice"_s, u"The slice could not be made."_s,
                    u"Set the periodic box to None."_s);
            QVERIFY(!sheet);
            // The box's own wait, long enough for the pending show to have fired.
            spin(900);
            QVERIFY(visibleSheets().isEmpty());
            QVERIFY(box);
            QVERIFY(box->isVisible());
#ifndef Q_OS_MACOS   // Qt keeps no title on a message box there; the headline carries it
            QCOMPARE(box->windowTitle(), u"Smoothed Slice"_s);
#endif
            QCOMPARE(box->text(), u"The slice could not be made."_s);
            QCOMPARE(box->informativeText(), u"Set the periodic box to None."_s);
            QCOMPARE(box->icon(), QMessageBox::Warning);
            box->close();
            QVERIFY(!box->isVisible());
        });
    }

    void aSheetAlreadyOnScreenIsGoneAndStaysGone()
    {
        inOuterLoop([&]() {
            QWidget owner;
            owner.show();
            auto control = std::make_shared<visivo::BackendTaskControl>();
            QPointer<QProgressDialog> sheet = visivo::showTaskProgressSheet(&owner, u"Smoothing"_s,
                                                                            control);
            spin(700);
            QVERIFY(sheet && sheet->isVisible());
            QPointer<QMessageBox> box = visivo::showTaskFailure(
                    &owner, &sheet, u"Save Maps"_s, u"Save Maps: the render failed."_s,
                    u"Projected particle maps need numba."_s);
            // Past the label refresh (every 250 ms): nothing brings the sheet back.
            spin(900);
            QVERIFY(visibleSheets().isEmpty());
            QVERIFY(box && box->isVisible());
            QVERIFY(box->informativeText().contains(u"need numba"_s));
            box->close();
        });
    }

    void aFailureWithoutASheetStillShowsItsBox()
    {
        QWidget owner;
        owner.show();
        QPointer<QMessageBox> box = visivo::showTaskFailure(&owner, nullptr, u"Save Maps"_s,
                                                            u"Could not write x.png."_s, QString());
        spin(100);
        QVERIFY(box && box->isVisible());
        QVERIFY(box->informativeText().isEmpty());
        box->close();
    }
};

QTEST_MAIN(TestTaskFailureSheet)
#include "test_task_failure_sheet.moc"
