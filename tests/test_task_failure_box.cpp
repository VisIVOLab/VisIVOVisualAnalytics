// test_task_failure_box.cpp
// A backend task that failed puts the reason in front in a warning box with a
// title, a headline and the backend's own words. Progress is not a box any
// more (ToolRunStrip), so this is all that is left of it.

#include "TaskFailureBox.h"

#include <QApplication>
#include <QEventLoop>
#include <QMessageBox>
#include <QPointer>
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

}   // namespace

class TestTaskFailureBox : public QObject
{
    Q_OBJECT
private slots:
    void theBoxHasATitleAHeadlineAndTheBackendsWords()
    {
        QWidget owner;
        owner.show();
        QPointer<QMessageBox> box = visivo::showTaskFailure(
                &owner, u"Smoothed Slice"_s, u"The slice could not be made."_s,
                u"Set the periodic box to None."_s);
        spin(100);
        QVERIFY(box);
        QVERIFY(box->isVisible());
#ifndef Q_OS_MACOS   // Qt keeps no title on a message box there; the headline carries it
        QCOMPARE(box->windowTitle(), u"Smoothed Slice"_s);
#endif
        QCOMPARE(box->text(), u"The slice could not be made."_s);
        QCOMPARE(box->informativeText(), u"Set the periodic box to None."_s);
        QCOMPARE(box->icon(), QMessageBox::Warning);
        box->close();
    }

    void aFailureWithoutDetailStillShowsItsBox()
    {
        QWidget owner;
        owner.show();
        QPointer<QMessageBox> box = visivo::showTaskFailure(&owner, u"Save Maps"_s,
                                                            u"Could not write x.png."_s, QString());
        spin(100);
        QVERIFY(box && box->isVisible());
        QVERIFY(box->informativeText().isEmpty());
        box->close();
    }
};

QTEST_MAIN(TestTaskFailureBox)
#include "test_task_failure_box.moc"
