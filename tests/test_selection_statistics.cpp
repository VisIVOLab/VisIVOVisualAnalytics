// test_selection_statistics.cpp
// See TestSelectionStatistics.h.

#include "TestSelectionStatistics.h"

#include "app/SelectionStatistics.h"

#include <QTest>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
using namespace visivo::selection;

namespace {

BackendCatalogueDiagnosticsResponse answer()
{
    BackendCatalogueDiagnosticsResponse r;
    r.valid = true;
    r.field = u"mass"_s;
    r.fieldUnit = u"1e10 Msun/h"_s;
    r.weighting = u"unweighted"_s;
    r.selection = { u"core: inside sphere"_s, u"type = 1"_s };
    r.selectedRows = 1200;
    r.finiteRows = 1190;
    r.minimum = 0.5;
    r.maximum = 8.0;
    r.mean = 2.0;
    r.stddev = 1.0;
    r.sum = 2380.0;
    r.percentiles = { { 16.0, 1.25 }, { 50.0, 1.75 }, { 99.0, 6.5 } };
    return r;
}

} // namespace

void TestSelectionStatistics::theLineGivesTheSumAndTheMedian()
{
    const QString text = statisticsText(answer());
    QVERIFY2(text.contains(u"sum 2380"_s), qPrintable(text));
    QVERIFY2(text.contains(u"median 1.75"_s), qPrintable(text));
    QVERIFY2(text.contains(u"p16 1.25"_s), qPrintable(text));
    QVERIFY2(text.contains(u"p99 6.5"_s), qPrintable(text));
    // The median is not also listed as p50, and the rows and selection are still said.
    QVERIFY(!text.contains(u"p50"_s));
    QVERIFY(text.contains(u"1,200 selected rows"_s) || text.contains(u"1 200"_s)
            || text.contains(u"1200 selected rows"_s));
    QVERIFY(text.contains(u"core: inside sphere AND type = 1"_s));
    QVERIFY(text.contains(u"not weighted"_s));
}

void TestSelectionStatistics::anOlderBackendsAnswerHasNoSumAndNoPercentiles()
{
    BackendCatalogueDiagnosticsResponse r = answer();
    r.sum = std::numeric_limits<double>::quiet_NaN();
    r.percentiles.clear();
    const QString text = statisticsText(r);
    QVERIFY(!text.contains(u"sum"_s));
    QVERIFY(!text.contains(u"median"_s));
    QVERIFY(text.contains(u"mean 2"_s));
    QVERIFY(csvStatisticsComments(r).isEmpty());
}

void TestSelectionStatistics::theCsvCarriesTheSumAndEveryPercentile()
{
    const QString csv = csvStatisticsComments(answer());
    QVERIFY(csv.contains(u"# sum,2380\n"_s));
    QVERIFY(csv.contains(u"# percentile_16,1.25\n"_s));
    QVERIFY(csv.contains(u"# percentile_50,1.75\n"_s));
    QVERIFY(csv.contains(u"# percentile_99,6.5\n"_s));
    // The default list the tab asks for has the median and is increasing.
    const QVector<double> asked = defaultPercentiles();
    QVERIFY(asked.contains(50.0));
    for (int i = 1; i < asked.size(); ++i)
        QVERIFY(asked[i] > asked[i - 1]);
    QVERIFY(asked.first() > 0.0 && asked.last() < 100.0);
}
