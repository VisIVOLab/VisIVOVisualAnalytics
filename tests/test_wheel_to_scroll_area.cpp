// test_wheel_to_scroll_area.cpp
// A plot with no interactions still takes the wheel, so a scroll area full of plots did not
// scroll under the pointer (#1027). WheelToScrollArea hands the wheel on. A process of its
// own: it needs QtWidgets and QCustomPlot.

#include "WheelToScrollArea.h"

#include <QScrollArea>
#include <QScrollBar>
#include <QTest>
#include <QVBoxLayout>
#include <QWheelEvent>

class TestWheelToScrollArea : public QObject
{
    Q_OBJECT

private slots:
    void aPlotWithNoInteractionsScrollsTheArea();
    void aPlotThatZoomsKeepsTheWheel();
    void aPlotOutsideAScrollAreaIsLeftAlone();
    void withoutTheHelperThePlotSwallowsTheWheel();

private:
    struct Fixture
    {
        QScrollArea area;
        QCustomPlot *plot{ nullptr };
    };
    static void build(Fixture &f, bool forward, QCP::Interactions interactions);
    static void wheel(QWidget *target, int angle = -120);
};

void TestWheelToScrollArea::build(Fixture &f, bool forward, QCP::Interactions interactions)
{
    f.area.setWidgetResizable(true);
    auto *page = new QWidget;
    auto *col = new QVBoxLayout(page);
    // Taller than the area: there is something to scroll.
    f.plot = new QCustomPlot;
    f.plot->setMinimumHeight(900);
    f.plot->setInteractions(interactions);
    col->addWidget(f.plot);
    f.area.setWidget(page);
    f.area.resize(300, 300);
    if (forward)
        visivo::wheel::forwardWheelToScrollArea(f.plot);
    f.area.show();
    QVERIFY(QTest::qWaitForWindowExposed(&f.area));
}

void TestWheelToScrollArea::wheel(QWidget *target, int angle)
{
    const QPoint local(20, 20);
    QWheelEvent e(QPointF(local), QPointF(target->mapToGlobal(local)), QPoint(), QPoint(0, angle),
                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(target, &e);
}

void TestWheelToScrollArea::aPlotWithNoInteractionsScrollsTheArea()
{
    Fixture f;
    build(f, /*forward=*/true, QCP::Interactions());
    QCOMPARE(f.area.verticalScrollBar()->value(), 0);
    wheel(f.plot);
    QVERIFY(f.area.verticalScrollBar()->value() > 0);
    const int after = f.area.verticalScrollBar()->value();
    wheel(f.plot, 120);   // and back
    QVERIFY(f.area.verticalScrollBar()->value() < after);
}

void TestWheelToScrollArea::aPlotThatZoomsKeepsTheWheel()
{
    Fixture f;
    build(f, /*forward=*/true, QCP::iRangeZoom);
    wheel(f.plot);
    QCOMPARE(f.area.verticalScrollBar()->value(), 0);   // the plot keeps it: the area stays
}

void TestWheelToScrollArea::aPlotOutsideAScrollAreaIsLeftAlone()
{
    QCustomPlot plot;
    visivo::wheel::forwardWheelToScrollArea(&plot);
    plot.resize(200, 200);
    plot.show();
    QVERIFY(QTest::qWaitForWindowExposed(&plot));
    QVERIFY(!visivo::wheel::scrollAreaAbove(&plot));
    wheel(&plot);   // nothing to forward to: no crash, the plot takes it as before
}

void TestWheelToScrollArea::withoutTheHelperThePlotSwallowsTheWheel()
{
    Fixture f;
    build(f, /*forward=*/false, QCP::Interactions());
    wheel(f.plot);
    QCOMPARE(f.area.verticalScrollBar()->value(), 0);   // the bug the helper is for
}

QTEST_MAIN(TestWheelToScrollArea)
#include "test_wheel_to_scroll_area.moc"
