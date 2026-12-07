#pragma once
// TestSelectionStatistics.h
// QTest class for what the Selection Diagnostics Histogram tab says of a
// selection's column: sum, median and percentiles (issue #414). No widgets.

#include <QObject>

class TestSelectionStatistics : public QObject
{
    Q_OBJECT

private slots:
    void theLineGivesTheSumAndTheMedian();
    void anOlderBackendsAnswerHasNoSumAndNoPercentiles();
    void theCsvCarriesTheSumAndEveryPercentile();
};
