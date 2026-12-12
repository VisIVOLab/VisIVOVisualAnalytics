// test_result_plot_row.cpp
// The row of result plots under the image of an image window (#862): ResultPlotRow. Plots are
// tabs; a tab is popped out into a window and docked back; closing one deletes the plot (what
// it held is freed); one plot per key. A process of its own: it needs QtWidgets, which
// VisIVOTests does not link.

#include "ResultPlotRow.h"

#include <QCoreApplication>
#include <QEvent>
#include <QLabel>
#include <QPointer>
#include <QSignalSpy>
#include <QSplitter>
#include <QTabWidget>
#include <QTest>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace {

/// A plot that says when it was destroyed and what it held (a big buffer, as a curve would).
class FakePlot : public QWidget
{
public:
    explicit FakePlot(QWidget *parent = nullptr) : QWidget(parent, Qt::Window)
    {
        m_held.resize(1 << 16);
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(u"own title"_s);
    }

private:
    QByteArray m_held;
};

/// A plot that needs more than the common floor (a profile with its controls and two plots).
class TallPlot : public FakePlot
{
public:
    QSize minimumSizeHint() const override { return QSize(100, 400); }
};

/// Let queued deletions and the row's queued clean-up run.
void drain()
{
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QTest::qWait(5);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

}   // namespace

class TestResultPlotRow : public QObject
{
    Q_OBJECT

    QSplitter *m_split{ nullptr };
    QWidget *m_host{ nullptr };
    ResultPlotRow *m_row{ nullptr };

private slots:
    void init()
    {
        m_host = new QWidget();
        auto *l = new QVBoxLayout(m_host);
        l->setContentsMargins(0, 0, 0, 0);
        m_split = new QSplitter(Qt::Vertical, m_host);
        l->addWidget(m_split);
        m_split->addWidget(new QLabel(u"image"_s));
        m_host->resize(900, 700);
        m_row = new ResultPlotRow(m_split, m_host);
        m_host->show();
        QTest::qWait(5);
    }
    void cleanup()
    {
        delete m_host;
        m_host = nullptr;
    }

    void emptyRowIsHidden()
    {
        QVERIFY(m_row->frame()->isHidden());
        QCOMPARE(m_row->count(), 0);
    }

    void addedPlotIsATabAndOpensTheRow()
    {
        auto *plot = new FakePlot();
        m_row->addPlot(plot, u"Histogram"_s);
        QVERIFY(!m_row->frame()->isHidden());
        QCOMPARE(m_row->count(), 1);
        QVERIFY(m_row->contains(plot));
        QVERIFY(!plot->isWindow());   // a page, no longer a window of its own
        QVERIFY(plot->property(ResultPlotRow::kHostedProperty).toBool());
        auto *tabs = m_row->frame()->findChild<QTabWidget *>();
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(tabs->tabText(0), u"Histogram"_s);
    }

    void sameTitleGetsANumber()
    {
        m_row->addPlot(new FakePlot(), u"Profile"_s);
        m_row->addPlot(new FakePlot(), u"Profile"_s);
        auto *tabs = m_row->frame()->findChild<QTabWidget *>();
        QCOMPARE(tabs->tabText(0), u"Profile"_s);
        QCOMPARE(tabs->tabText(1), u"Profile (2)"_s);
    }

    void aKeyHoldsOnePlotTheOldOneIsFreed()
    {
        QPointer<FakePlot> first = new FakePlot();
        m_row->addPlot(first, u"Path"_s, u"path:1"_s);
        auto *second = new FakePlot();
        m_row->addPlot(second, u"Path"_s, u"path:1"_s);
        drain();
        QVERIFY(first.isNull());   // its memory is released
        QCOMPARE(m_row->count(), 1);
        QCOMPARE(m_row->plotForKey(u"path:1"_s), second);
        // A title is not what the old one had either: it was freed, not renumbered.
        QCOMPARE(m_row->frame()->findChild<QTabWidget *>()->tabText(0), u"Path"_s);
    }

    void closingATabFreesThePlotAndLastOneHidesTheRow()
    {
        QPointer<FakePlot> a = new FakePlot();
        QPointer<FakePlot> b = new FakePlot();
        m_row->addPlot(a, u"A"_s);
        m_row->addPlot(b, u"B"_s);
        m_row->closePlot(a);
        drain();
        QVERIFY(a.isNull());
        QCOMPARE(m_row->count(), 1);
        QVERIFY(!m_row->frame()->isHidden());
        m_row->closePlot(b);
        drain();
        QVERIFY(b.isNull());
        QCOMPARE(m_row->count(), 0);
        QVERIFY(m_row->frame()->isHidden());
    }

    void aPlotClosingItselfLeavesTheRow()
    {
        // A tool closes its plot with close() (probe off, path deleted): the tab goes too.
        QPointer<FakePlot> plot = new FakePlot();
        m_row->addPlot(plot, u"Probe"_s);
        plot->close();
        drain();
        QVERIFY(plot.isNull());
        QCOMPARE(m_row->count(), 0);
        QVERIFY(m_row->frame()->isHidden());
    }

    void detachMakesAWindowAndDockBringsItBack()
    {
        auto *plot = new FakePlot();
        m_row->addPlot(plot, u"Hist"_s);
        auto *tabs = m_row->frame()->findChild<QTabWidget *>();
        m_row->detach(plot);
        QVERIFY(m_row->isFloating(plot));
        QCOMPARE(tabs->count(), 0);
        QVERIFY(plot->window() != m_host);
        QVERIFY(plot->window()->isWindow());
        QCOMPARE(plot->window()->windowTitle(), u"Hist"_s);
        QCOMPARE(m_row->count(), 1);   // still the row's plot
        m_row->dock(plot);
        QVERIFY(!m_row->isFloating(plot));
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(tabs->widget(0), plot);
        QVERIFY(!m_row->frame()->isHidden());
    }

    void closingAFloatingWindowFreesThePlot()
    {
        QPointer<FakePlot> plot = new FakePlot();
        m_row->addPlot(plot, u"Hist"_s);
        m_row->detach(plot);
        QWidget *win = plot->window();
        QVERIFY(win->close());
        drain();
        QVERIFY(plot.isNull());
        QCOMPARE(m_row->count(), 0);
    }

    void closingAFloatingPlotWithCloseFreesTheWindowToo()
    {
        QPointer<FakePlot> plot = new FakePlot();
        m_row->addPlot(plot, u"Hist"_s);
        m_row->detach(plot);
        QPointer<QWidget> win = plot->window();
        m_row->closePlot(plot);
        drain();
        QVERIFY(plot.isNull());
        QVERIFY(win.isNull());
    }

    void closeAllFreesEverything()
    {
        QPointer<FakePlot> a = new FakePlot();
        QPointer<FakePlot> b = new FakePlot();
        m_row->addPlot(a, u"A"_s);
        m_row->addPlot(b, u"B"_s);
        m_row->detach(b);
        m_row->closeAll();
        drain();
        QVERIFY(a.isNull());
        QVERIFY(b.isNull());
        QVERIFY(m_row->frame()->isHidden());
    }

    void closeKeyClosesThatPlotOnly()
    {
        QPointer<FakePlot> a = new FakePlot();
        QPointer<FakePlot> b = new FakePlot();
        m_row->addPlot(a, u"A"_s, u"spectrum:1"_s);
        m_row->addPlot(b, u"B"_s, u"spectrum:2"_s);
        m_row->closeKey(u"spectrum:1"_s);
        drain();
        QVERIFY(a.isNull());
        QVERIFY(!b.isNull());
        QCOMPARE(m_row->count(), 1);
    }

    void theRowNeverGetsShorterThanTheTabOnShowNeeds()
    {
        auto *plain = new FakePlot();
        auto *tall = new TallPlot();
        m_row->addPlot(plain, u"plain"_s);
        QCOMPARE(m_row->frame()->minimumHeight(), 200);   // the common floor
        m_row->addPlot(tall, u"tall"_s);                 // becomes the tab on show
        QVERIFY(m_row->frame()->minimumHeight() >= 400);
        // The splitter honours it: the row is at least what the tab needs.
        QTest::qWait(20);
        QVERIFY(m_split->sizes().at(1) >= 400);
        m_row->closePlot(tall);
        drain();
        QCOMPARE(m_row->frame()->minimumHeight(), 200);
    }

    void countChangedIsEmitted()
    {
        QSignalSpy spy(m_row, &ResultPlotRow::countChanged);
        auto *plot = new FakePlot();
        m_row->addPlot(plot, u"A"_s);
        m_row->closePlot(plot);
        QCOMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toInt(), 0);
    }
};

QTEST_MAIN(TestResultPlotRow)
#include "test_result_plot_row.moc"
