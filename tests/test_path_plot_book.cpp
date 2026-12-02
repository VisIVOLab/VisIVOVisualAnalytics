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
    void deletedPathClosesItsPlotAndKeepsItsRow();
    void removedRowClosesItsPlot();
    void anOlderRowLeavesTheNewerPlotAlone();
    void aNewPlotReplacesTheOldOne();
};

void TestPathPlotBook::deletedPathClosesItsPlotAndKeepsItsRow()
{
    PathPlotBook<QWidget> book;
    QPointer<QWidget> plot = makePlot();
    book.adopt(3, plot);
    book.keptAs(3, keepRow(u"region-3"_s));

    book.closeExcept({ 1, 2 });   // path 3 was deleted from the list
    settle();
    QVERIFY(plot.isNull());
    QVERIFY(!book.hasPlot(3));
    // The row is the record of a measurement, like a region's statistics row.
    QVERIFY(rowExists(u"region-3"_s));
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
