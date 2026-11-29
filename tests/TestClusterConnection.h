#pragma once
// TestClusterConnection.h
// QTest class for the asynchronous start, clean-up and cancel of a cluster
// connection (issue #614): a fake ssh stands in for the frontend and the job
// records are synthetic, so no real HPC job is ever touched. Each test keeps a
// 20 ms timer running and checks that it never stalls while ssh is busy.

#include <QObject>

class TestClusterConnection : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void recordsAreCancelledWithoutBlocking();
    void cancelAfterSubmissionDoesNotBlock();
    void duplicateStopIsIgnored();
    void failedCancelKeepsTheRecord();
    void hangingCancelIsCutOffAndKeepsTheRecord();
    void cancelDuringCleanUpIsPromptAndKeepsRecords();
    void stopBeforeStartIsFinalAndStartIsIgnored();
};
