// test_result_plot_row.cpp
// The row of result plots under the image of an image window (#862): ResultPlotRow. Plots are
// tabs; a tab is popped out into a window and docked back; closing one deletes the plot (what
// it held is freed); one plot per key. A process of its own: it needs QtWidgets, which
// VisIVOTests does not link.

#include "ResultPlotArrangeable.h"
#include "ResultPlotRow.h"
#include "ToolResultDialog.h"
#include "ToolResultRecord.h"

#include <QAction>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QEvent>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include <QSignalSpy>
#include <QSplitter>
#include <QTabBar>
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

/// A tab with two plots, as the profile of an image is: it says whether it is stacked.
class TwoPlots : public FakePlot, public ResultPlotArrangeable
{
public:
    bool hasSeveralPlots() const override { return several; }
    void setPlotsStacked(bool s) override { stacked = s; }
    bool several{ true };
    bool stacked{ false };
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
    QTemporaryDir m_settingsDir;

private slots:
    void initTestCase()
    {
        // The row remembers its arrangement in QSettings: not in the user's.
        QCoreApplication::setOrganizationName(u"VisIVOResultPlotRowTest"_s);
        QCoreApplication::setApplicationName(u"resultplotrow"_s);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    }
    void init()
    {
        QSettings().remove(u"resultRow"_s);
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

    void theMenuListsWhatCanBeOpenedGreyedWithItsReason()
    {
        using visivo::resultrow::PlotOffer;
        int opened = 0;
        m_row->setOfferProvider([&opened]() {
            PlotOffer hist;
            hist.title = u"Pixel histogram"_s;
            hist.openKey = u"histogram"_s;
            hist.open = [&opened]() { ++opened; };
            PlotOffer power;
            power.title = u"Angular power spectrum"_s;
            power.openKey = u"power-spectrum:"_s;
            power.reason = u"needs the image on a backend"_s;
            return QList<PlotOffer>{ hist, power };
        });
        m_row->addPlot(new FakePlot(), u"Row / column profile"_s, u"probe-profile"_s);
        QToolButton *plots = nullptr;
        for (auto *b : m_row->frame()->findChildren<QToolButton *>())
            if (b->text() == u"Results ▾"_s)
                plots = b;
        QVERIFY(plots && plots->menu());
        emit plots->menu()->aboutToShow();
        QAction *hist = nullptr, *power = nullptr;
        for (QAction *a : plots->menu()->actions()) {
            if (a->text() == u"Pixel histogram"_s)
                hist = a;
            if (a->text().startsWith(u"Angular power spectrum"_s))
                power = a;
        }
        QVERIFY(hist && hist->isEnabled());
        QVERIFY(power && !power->isEnabled());
        QVERIFY(power->text().contains(u"needs the image on a backend"_s));
        hist->trigger();
        QCOMPARE(opened, 1);
        // A plot that is open is in the list above, not offered again.
        m_row->addPlot(new FakePlot(), u"Pixel histogram"_s, u"histogram"_s);
        emit plots->menu()->aboutToShow();
        for (QAction *a : plots->menu()->actions())
            QVERIFY(a->text() != u"Pixel histogram"_s || a->isEnabled());
        int histogramEntries = 0;
        for (QAction *a : plots->menu()->actions())
            histogramEntries += a->text() == u"Pixel histogram"_s ? 1 : 0;
        QCOMPARE(histogramEntries, 1);   // the open tab's, not an offer as well
    }

    void severalPlotsFollowTheSwitchAndItIsRemembered()
    {
        auto *two = new TwoPlots();
        m_row->addPlot(two, u"Profile"_s);
        // A wide, short row with no choice: side by side.
        QVERIFY(!two->stacked);
        QCOMPARE(m_row->arrangement(), visivo::resultrow::Arrangement::Auto);
        m_row->setArrangement(visivo::resultrow::Arrangement::Stacked);
        QVERIFY(two->stacked);
        QCOMPARE(QSettings().value(u"resultRow/arrangement"_s).toString(), u"stacked"_s);
        // A tab popped out keeps the choice, and so does a new tab.
        m_row->detach(two);
        QVERIFY(two->stacked);
        auto *another = new TwoPlots();
        m_row->addPlot(another, u"Profile 2"_s);
        QVERIFY(another->stacked);
        m_row->setArrangement(visivo::resultrow::Arrangement::SideBySide);
        QVERIFY(!two->stacked && !another->stacked);
    }

    void aFirstProfileInAWideShortRowIsSideBySide()
    {
        // Added before the row was ever shown, the tab had the default size of an unshown
        // widget (640 x 480, taller than a row), which must not decide.
        auto *two = new TwoPlots();
        m_row->addPlot(two, u"Profile"_s);
        QVERIFY(!two->stacked);
        QTest::qWait(20);   // the row has its real size now
        QVERIFY(m_row->frame()->width() > m_row->frame()->height() * 2);
        QVERIFY(!two->stacked);
    }

    void aTallWindowWithNoChoiceStacksItsPlots()
    {
        auto *two = new TwoPlots();
        m_row->addPlot(two, u"Profile"_s);
        m_row->detach(two);
        auto *win = two->window();
        QVERIFY(win != m_host);
        win->resize(500, 700);
        QTest::qWait(5);
        QVERIFY(two->stacked);
        win->resize(900, 360);
        QTest::qWait(5);
        QVERIFY(!two->stacked);
    }

    void aResultWindowIsAPageWithoutItsCloseButton()
    {
        // The statistics of a region (#883): the dialog the other tools show, as a tab.
        auto *dialog = new ToolResultDialog(m_host);
        dialog->applyRecord(visivo::encodeResultRecord(
                u"Region Analysis"_s, QString(), { { u"Statistics"_s, { { u"Sum"_s, u"1"_s } } } }));
        m_row->addPlot(dialog, u"box stats"_s, u"region-stats:1"_s);
        QVERIFY(!dialog->isWindow());
        const auto *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(buttons && !buttons->isVisible());
        // Enter or Esc must not hide the page: the tab's own close ends it.
        dialog->accept();
        dialog->reject();
        QVERIFY(dialog->isVisible());
        QCOMPARE(m_row->count(), 1);
        m_row->closeKey(u"region-stats:1"_s);
        QCOMPARE(m_row->count(), 0);
    }

    void aRegionsStatsTabIsReplacedAndTheReaderKeepsTheirTab()
    {
        // The cube's "<region> stats" tab: one per region product, measured again when the
        // channel changes. The new tab replaces the old one (the old one is freed), and what the
        // user was reading stays on top.
        const QString key = u"result:cube:region-1"_s;
        const auto record = [](const QString &sum) {
            return ToolResultDialog::makeRecord(
                    u"Region Analysis"_s, u"Box 1  ·  channel 3"_s,
                    { { u"Statistics"_s, { { u"Sum"_s, sum } } } });
        };
        auto *first = new ToolResultDialog(m_host);
        first->applyRecord(record(u"1 Jy"_s));
        QPointer<ToolResultDialog> firstGuard(first);
        m_row->addPlot(first, u"Box 1 stats"_s, key);
        auto *other = new FakePlot();
        m_row->addPlot(other, u"Pixel histogram"_s, u"histogram"_s);
        QCOMPARE(m_row->currentPlot(), other);   // the reader is on the histogram

        // What analyzeRegion's refresh does.
        QWidget *reading = m_row->currentPlot();
        QWidget *replaced = m_row->plotForKey(key);
        auto *second = new ToolResultDialog(m_host);
        second->applyRecord(record(u"2 Jy"_s));
        m_row->addPlot(second, u"Box 1 stats"_s, key);
        if (reading && reading != replaced)
            m_row->raisePlot(reading);
        drain();
        QVERIFY(firstGuard.isNull());   // the old numbers are freed, not stacked
        QCOMPARE(m_row->count(), 2);
        QCOMPARE(m_row->plotForKey(key), second);
        QCOMPARE(m_row->currentPlot(), other);
        // Renaming the region retitles the tab (refreshRegionStatsTabs).
        m_row->setPlotTitle(second, u"Circle 7 stats"_s);
        auto *tabs = m_row->frame()->findChild<QTabWidget *>();
        QCOMPARE(tabs->tabText(tabs->indexOf(second)), u"Circle 7 stats"_s);
        // Removing the region closes the tab.
        m_row->closeKey(key);
        drain();
        QVERIFY(m_row->plotForKey(key) == nullptr);
    }

    void aReplacedTabKeepsItsPlaceAmongTheTabs()
    {
        // A refresh replaces the "<region> stats" tab; the tabs must not swap order (#983).
        const QString key = u"result:cube:region-1"_s;
        auto *stats = new FakePlot();
        m_row->addPlot(stats, u"Box 1 stats"_s, key);
        auto *histogram = new FakePlot();
        m_row->addPlot(histogram, u"Pixel histogram"_s, u"histogram"_s);
        auto *tabs = m_row->frame()->findChild<QTabWidget *>();
        QCOMPARE(tabs->indexOf(stats), 0);
        QCOMPARE(tabs->indexOf(histogram), 1);

        auto *again = new FakePlot();
        m_row->addPlot(again, u"Box 1 stats"_s, key);
        drain();
        QCOMPARE(m_row->count(), 2);
        QCOMPARE(tabs->indexOf(again), 0);
        QCOMPARE(tabs->indexOf(histogram), 1);

        // And a tab the user moved to the end stays at the end.
        tabs->tabBar()->moveTab(0, 1);
        QCOMPARE(tabs->indexOf(again), 1);
        auto *third = new FakePlot();
        m_row->addPlot(third, u"Box 1 stats"_s, key);
        drain();
        QCOMPARE(tabs->indexOf(third), 1);
        QCOMPARE(tabs->indexOf(histogram), 0);
    }

    void showingAHiddenTabSaysSoToTheWindow()
    {
        // What makes a stats tab measured on an earlier channel refresh: it is shown (#983).
        auto *first = new FakePlot();
        m_row->addPlot(first, u"Box 1 stats"_s, u"result:a"_s);
        auto *second = new FakePlot();
        m_row->addPlot(second, u"Pixel histogram"_s, u"histogram"_s);
        QSignalSpy shown(m_row, &ResultPlotRow::currentPlotChanged);
        m_row->raisePlot(first);
        QCOMPARE(shown.count(), 1);
        QCOMPARE(shown.takeFirst().at(0).value<QWidget *>(), first);
        m_row->raisePlot(first);   // already on show: nothing to refresh
        QCOMPARE(shown.count(), 0);
    }

    void aBoxsNumbersFitTheRowWithoutABlankTail()
    {
        // The statistics of a Box (#948): the content is as tall as the boxes and the wrapped
        // notes, and the row opens as tall as the page asks, so there is nothing to scroll.
        auto *dialog = new ToolResultDialog(m_host);
        QList<QPair<QString, QString>> stats, flux;
        for (const char *k : { "Valid pixels", "Blanked", "Min", "Max", "Sum", "Mean", "Median",
                               "Std dev", "RMS", "MAD" })
            stats.append({ QString::fromLatin1(k), u"3527.12 MJy/sr"_s });
        for (int i = 0; i < 8; ++i)
            flux.append({ u"Flux %1"_s.arg(i), u"1.2345e+08 Jy"_s });
        flux.append({ u"Flux note"_s,
                      u"Second paragraph of the flux note, long enough to wrap in a narrow row so "
                      u"that the wrapped height is what the scroll area sees, not the one-word-a-line "
                      u"floor."_s });
        flux.append({ u"Flux note"_s,
                      u"The flux integrates the pixels over the beam area, from the header's "
                      u"BMAJ, BMIN and the pixel scale; a region on a mosaic edge undercounts."_s });
        dialog->setSubtitle(u"Box 1  \u00b7  Hi-GAL Mosaic 160 um (base)  \u00b7  computed on the "
                            u"full-resolution data of the file"_s);
        dialog->addSection(u"Statistics"_s, stats);
        dialog->addSection(u"Flux"_s, flux);
        m_row->addPlot(dialog, u"box stats"_s, u"region-stats:9"_s);
        auto *scroll = dialog->findChild<QScrollArea *>();
        QVERIFY(scroll);
        const auto settle = [&](int width) {
            m_host->resize(width, 900);
            for (int i = 0; i < 5; ++i) {
                QTest::qWait(30);
                drain();
            }
        };
        // Through a narrow window first (the plan then is tall): it must not leave its height.
        for (const int width : { 320, 1400, 700, 1000 }) {
            settle(width);
            const QString at = u"at %1 px: dialog %2, asks %3, content %4, view %5"_s
                                       .arg(width).arg(dialog->height())
                                       .arg(dialog->minimumSizeHint().height())
                                       .arg(scroll->widget()->height()).arg(scroll->viewport()->height());
            QVERIFY2(dialog->height() >= dialog->minimumSizeHint().height(), qPrintable(at));
            QVERIFY2(scroll->verticalScrollBar()->maximum() == 0, qPrintable(at));
            // Not a screen of blank either: the page is at most the content and its chrome.
            QVERIFY2(scroll->widget()->minimumSizeHint().height() < dialog->height(), qPrintable(at));
        }
        m_row->closeKey(u"region-stats:9"_s);
    }

    void aPageOfNumbersOnlyHasAHeight()
    {
        // The noise report: short keys and values, no paragraph, so the page's layout has no
        // height-for-width. It must still ask for its lines, not collapse to nothing.
        auto *dialog = new ToolResultDialog(m_host);
        dialog->addSection(u"Noise"_s, { { u"Mean"_s, u"0.0146"_s },
                                         { u"Sigma"_s, u"0.0021"_s },
                                         { u"MAD"_s, u"0.0019"_s } });
        m_row->addPlot(dialog, u"noise"_s, u"noise:1"_s);
        m_host->resize(900, 900);
        for (int i = 0; i < 5; ++i) {
            QTest::qWait(30);
            drain();
        }
        auto *scroll = dialog->findChild<QScrollArea *>();
        QVERIFY(scroll);
        // Three lines of numbers and the header: the collapsed page asked for 23 px, this one 67.
        QVERIFY2(scroll->widget()->height() > 40, qPrintable(QString::number(scroll->widget()->height())));
        QVERIFY2(dialog->minimumSizeHint().height() > 50, qPrintable(QString::number(dialog->minimumSizeHint().height())));
        m_row->closeKey(u"noise:1"_s);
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
