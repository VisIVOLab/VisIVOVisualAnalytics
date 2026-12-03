// test_provenance_follow.cpp
// The Inspector's Provenance block follows the session (issue #584 fix round): it
// describes one product, and clears the moment that product is removed from the
// session. No window; a process of its own because the registry links QtWidgets.

#include "ProductRegistry.h"
#include "ProvenanceFollow.h"

#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

QString addProduct(const QString &label)
{
    AnalysisProduct p;
    p.kind = u"externalmap"_s;
    p.label = label;
    return ProductRegistry::instance().registerProduct(p);
}

}   // namespace

class TestProvenanceFollow : public QObject
{
    Q_OBJECT

private slots:
    void removingTheShownProductClears()
    {
        ProvenanceFollow follow;
        QSignalSpy gone(&follow, &ProvenanceFollow::gone);
        const QString id = addProduct(u"addmap"_s);
        follow.setShown(id);

        ProductRegistry::instance().removeProduct(id);

        QCOMPARE(gone.count(), 1);
        QVERIFY(follow.shown().isEmpty());
    }

    void removingAnotherProductKeepsTheBlock()
    {
        ProvenanceFollow follow;
        QSignalSpy gone(&follow, &ProvenanceFollow::gone);
        const QString shown = addProduct(u"kept"_s);
        const QString other = addProduct(u"other"_s);
        follow.setShown(shown);

        ProductRegistry::instance().removeProduct(other);

        QCOMPARE(gone.count(), 0);
        QCOMPARE(follow.shown(), shown);
        ProductRegistry::instance().removeProduct(shown);
    }

    void settingsShownByTitleHaveNothingToFollow()
    {
        ProvenanceFollow follow;
        QSignalSpy gone(&follow, &ProvenanceFollow::gone);
        const QString id = addProduct(u"somewhere else"_s);
        follow.setShown(QString());   // a tool's own settings: no product

        ProductRegistry::instance().removeProduct(id);

        QCOMPARE(gone.count(), 0);
    }

    void aClearedBlockStaysClearedForTheNextProduct()
    {
        ProvenanceFollow follow;
        QSignalSpy gone(&follow, &ProvenanceFollow::gone);
        const QString first = addProduct(u"first"_s);
        follow.setShown(first);
        ProductRegistry::instance().removeProduct(first);
        QCOMPARE(gone.count(), 1);

        // The selection moves to a product that stays: a second removal of the first
        // (it is not in the registry any more) does not clear the new one.
        const QString second = addProduct(u"second"_s);
        follow.setShown(second);
        ProductRegistry::instance().removeProduct(first);
        QCOMPARE(gone.count(), 1);
        QCOMPARE(follow.shown(), second);
        ProductRegistry::instance().removeProduct(second);
        QCOMPARE(gone.count(), 2);
    }
};

QTEST_MAIN(TestProvenanceFollow)
#include "test_provenance_follow.moc"
