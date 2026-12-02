// test_path_plot_book.cpp
// Profile Along Path (issue #494): what a deleted path and a removed Session
// Data row each take with them. A process of its own: it needs QtWidgets,
// which VisIVOTests does not link.

#include "PathPlotBook.h"
#include "app/ProductRegistry.h"

#include <QApplication>
#include <QPointer>
#include <QWidget>
#include <QtTest/QtTest>

using namespace Qt::StringLiterals;

namespace {

/// A stand-in for the profile plot window: closing it deletes it, as the real one.
QWidget *makePlot()
{
    auto *w = new QWidget;
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->show();
    return w;
}

QString keepRow(const QString &id)
{
    AnalysisProduct p;
    p.productId = id;
    p.kind = u"region"_s;
    p.label = u"Polyline 1 profile"_s;
    return ProductRegistry::instance().registerProduct(p);
}

bool rowExists(const QString &id)
{
    return !ProductRegistry::instance().product(id).productId.isEmpty();
}

void settle()
{
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

}   // namespace

class TestPathPlotBook : public QObject
{
    Q_OBJECT
private slots:
    void cleanup()
    {
        for (const AnalysisProduct &p : ProductRegistry::instance().all())
            ProductRegistry::instance().removeProduct(p.productId);
    }
    void deletedPathClosesItsPlotAndHandsBackItsRows();
    void deletedPathHandsBackEveryRowOfItsMeasurements();
    void aRowRemovedFirstStillLetsTheDeletedPathHandBackTheOthers();
    void editedPathIsReadAgainOnlyWhileItsPlotIsOpen();
    void takenRowsLeaveThePlotOpen();
    void aLivePathKeepsItsRowsWhenItsPlotWindowWasClosed();
    void anAnswerAfterItsRowWasRemovedIsDropped();
    void anAnswerAfterDeleteAndUndoIsDropped();
    void anAnswerForAPathNeverPlottedIsDroppedWhenItIsDeleted();
    void anOlderRowRemovedLeavesTheAnswerHeard();
    void removedRowClosesItsPlot();
    void anOlderRowLeavesTheNewerPlotAlone();
    void aNewPlotReplacesTheOldOne();
};

void TestPathPlotBook::deletedPathClosesItsPlotAndHandsBackItsRows()
{
    PathPlotBook<QWidget> book;
    QPointer<QWidget> plot = makePlot();
    book.adopt(3, plot);
    book.keptAs(3, keepRow(u"region-3"_s));
    QPointer<QWidget> other = makePlot();
    book.adopt(4, other);
    book.keptAs(4, keepRow(u"region-4"_s));

    // Path 3 was deleted from the list: its plot closes and its row is handed
    // back for the window to remove; path 4 keeps both.
    const QStringList rows = book.closeExcept({ 1, 2, 4 });
    settle();
    QVERIFY(plot.isNull());
    QVERIFY(!book.hasPlot(3));
    QCOMPARE(rows, QStringList{ u"region-3"_s });
    QVERIFY(!other.isNull());
    QVERIFY(book.hasPlot(4));
    // Nothing is handed back twice.
    QVERIFY(book.closeExcept({ 1, 2, 4 }).isEmpty());
}

void TestPathPlotBook::deletedPathHandsBackEveryRowOfItsMeasurements()
{
    // A cube keeps one row per measurement of a path.
    PathPlotBook<QWidget> book;
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile2"_s));
    book.keptAs(3, u"pathprofile2"_s);   // the same row twice is one row

    QStringList rows = book.closeExcept({});
    settle();
    rows.sort();
    QCOMPARE(rows, (QStringList{ u"pathprofile1"_s, u"pathprofile2"_s }));
}

void TestPathPlotBook::aRowRemovedFirstStillLetsTheDeletedPathHandBackTheOthers()
{
    PathPlotBook<QWidget> book;
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile2"_s));
    // The newest row goes from Session Data: its plot goes, the older row stays tracked.
    book.forgetProduct(u"pathprofile2"_s);
    settle();
    QVERIFY(!book.hasPlot(3));
    QCOMPARE(book.closeExcept({}), QStringList{ u"pathprofile1"_s });
}

void TestPathPlotBook::editedPathIsReadAgainOnlyWhileItsPlotIsOpen()
{
    using visivo::regions::Region;
    Region path;
    path.id = 3;
    path.shape = visivo::regions::Shape::Line;
    path.points = { { 0.0, 0.0 }, { 10.0, 0.0 }, { 10.0, 10.0 } };
    std::vector<Region> list{ path };
    const auto find = [&list](int id) -> const Region * {
        for (const Region &r : list)
            if (r.id == id)
                return &r;
        return nullptr;
    };

    PathPlotBook<QWidget> book;
    QPointer<QWidget> plot = makePlot();
    book.asked(path);
    QVERIFY(book.movedPaths(find).isEmpty());   // no plot yet
    book.adopt(3, plot);
    QVERIFY(book.movedPaths(find).isEmpty());   // nothing edited

    list[0].points[1] = { 12.0, 3.0 };           // a vertex was dragged
    QList<Region> moved = book.movedPaths(find);
    QCOMPARE(moved.size(), 1);
    QVERIFY(moved.first().points[1] == list[0].points[1]);

    book.asked(moved.first());                   // the profile was asked for again
    QVERIFY(book.movedPaths(find).isEmpty());    // so a second change event does not repeat it

    list[0].points.push_back({ 20.0, 20.0 });    // a vertex was added
    QCOMPARE(book.movedPaths(find).size(), 1);
    plot->close();                                // the user closed the plot window
    settle();
    QVERIFY(book.movedPaths(find).isEmpty());
    list.clear();                                 // a path that is gone is not read
    QVERIFY(book.movedPaths(find).isEmpty());
}

void TestPathPlotBook::takenRowsLeaveThePlotOpen()
{
    // An edited path replaces its rows: the older ones go, the new plot stays.
    PathPlotBook<QWidget> book;
    QPointer<QWidget> plot = makePlot();
    book.adopt(3, plot);
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    QPointer<QWidget> newer = makePlot();
    book.adopt(3, newer);
    QCOMPARE(book.takeRows(3), QStringList{ u"pathprofile1"_s });
    book.forgetProduct(u"pathprofile1"_s);   // the window removing that row
    settle();
    QVERIFY(!newer.isNull());
    QVERIFY(book.hasPlot(3));
    book.keptAs(3, keepRow(u"pathprofile2"_s));
    QCOMPARE(book.closeExcept({}), QStringList{ u"pathprofile2"_s });
}

void TestPathPlotBook::aLivePathKeepsItsRowsWhenItsPlotWindowWasClosed()
{
    PathPlotBook<QWidget> book;
    QPointer<QWidget> plot = makePlot();
    book.adopt(3, plot);
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    plot->close();   // the user closed the window; the path is still in the list
    settle();
    QVERIFY(book.closeExcept({ 3 }).isEmpty());
    // Only when the path itself goes do its rows go.
    QCOMPARE(book.closeExcept({}), QStringList{ u"pathprofile1"_s });
}

// The runs are asynchronous: a profile is read after an edit (or a Measure) and the answer
// comes later. These stand for the answer arriving late: it is heard only while its ticket
// is current.
void TestPathPlotBook::anAnswerAfterItsRowWasRemovedIsDropped()
{
    PathPlotBook<QWidget> book;
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    const int run = book.ticket(3);   // a vertex was dragged: the profile is read again
    QVERIFY(book.current(3, run));
    // Before the answer, the user removes the row (and with it the plot).
    book.forgetProduct(u"pathprofile1"_s);
    settle();
    QVERIFY(!book.hasPlot(3));
    QVERIFY(!book.current(3, run));   // so the answer would not bring plot and row back
    QVERIFY(book.movedPaths([](int) -> const visivo::regions::Region * { return nullptr; }).isEmpty());
    QVERIFY(book.current(3, book.ticket(3)));   // a later run is heard again
}

void TestPathPlotBook::anAnswerAfterDeleteAndUndoIsDropped()
{
    PathPlotBook<QWidget> book;
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    const int run = book.ticket(3);
    // The path is deleted ...
    QCOMPARE(book.closeExcept({}), QStringList{ u"pathprofile1"_s });
    // ... and Undo puts it back (it is in the list again) before the answer comes.
    QVERIFY(book.closeExcept({ 3 }).isEmpty());
    QVERIFY(!book.current(3, run));
    QVERIFY(book.current(3, book.ticket(3)));
}

void TestPathPlotBook::anAnswerForAPathNeverPlottedIsDroppedWhenItIsDeleted()
{
    // The first Measure is still running when the path goes: nothing was adopted yet.
    PathPlotBook<QWidget> book;
    const int run = book.ticket(5);
    QVERIFY(book.closeExcept({ 1 }).isEmpty());
    QVERIFY(!book.current(5, run));
}

void TestPathPlotBook::anOlderRowRemovedLeavesTheAnswerHeard()
{
    PathPlotBook<QWidget> book;
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    book.adopt(3, makePlot());
    book.keptAs(3, keepRow(u"pathprofile2"_s));
    const int run = book.ticket(3);
    book.forgetProduct(u"pathprofile1"_s);   // not the row of the plot on screen
    QVERIFY(book.hasPlot(3));
    QVERIFY(book.current(3, run));
}

void TestPathPlotBook::removedRowClosesItsPlot()
{
    PathPlotBook<QWidget> book;
    QPointer<QWidget> plot = makePlot();
    book.adopt(3, plot);
    book.keptAs(3, keepRow(u"region-3"_s));

    // What the viewer does when the row is removed from Session Data.
    book.forgetProduct(u"region-3"_s);
    ProductRegistry::instance().removeProduct(u"region-3"_s);
    settle();
    QVERIFY(plot.isNull());
    QVERIFY(!book.hasPlot(3));
    QVERIFY(!rowExists(u"region-3"_s));
    QVERIFY(ProductRegistry::instance().all().isEmpty());
}

void TestPathPlotBook::anOlderRowLeavesTheNewerPlotAlone()
{
    // The cube keeps one row per measurement of a path, but one plot.
    PathPlotBook<QWidget> book;
    QPointer<QWidget> first = makePlot();
    book.adopt(3, first);
    book.keptAs(3, keepRow(u"pathprofile1"_s));
    QPointer<QWidget> second = makePlot();
    book.adopt(3, second);
    book.keptAs(3, keepRow(u"pathprofile2"_s));
    settle();
    QVERIFY(first.isNull());

    book.forgetProduct(u"pathprofile1"_s);
    QVERIFY(!second.isNull());
    QVERIFY(book.hasPlot(3));
    book.forgetProduct(u"pathprofile2"_s);
    settle();
    QVERIFY(second.isNull());
}

void TestPathPlotBook::aNewPlotReplacesTheOldOne()
{
    PathPlotBook<QWidget> book;
    QPointer<QWidget> a = makePlot();
    QPointer<QWidget> b = makePlot();
    book.adopt(1, a);
    book.adopt(1, b);
    settle();
    QVERIFY(a.isNull());
    QVERIFY(!b.isNull());
    // A plot that was closed by hand is not counted open.
    b->close();
    settle();
    QVERIFY(!book.hasPlot(1));
    book.forgetProduct(u"anything"_s);   // nothing to do, nothing to crash
}

QTEST_MAIN(TestPathPlotBook)
#include "test_path_plot_book.moc"
