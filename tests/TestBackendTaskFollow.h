#ifndef TestBackendTaskFollow_h
#define TestBackendTaskFollow_h

#include <QObject>

class TestBackendTaskFollow : public QObject
{
    Q_OBJECT

private slots:
    void aRequestTaskIdHasTheRegistrysShape();
    void aRequestsProgressIsReadFromItsTaskRecord();
    void theWaitTextNamesTheStageAndTheTime();
    void aColdRemoteFileSystemGetsALongerTimeoutAndOneRetry();
    void theOpenOfAChosenFileWaitsLongerAndOtherCallersDoNot();
    void aLongTaskIsFollowedToItsEnd();
    void theBackOffStopsAtItsCeiling();
    void aFailedTaskDoesNotFallBackToSync();
    void aCancelledTaskDoesNotFallBackToSync();
    void aLostTaskIsCancelledAndDoesNotFallBackToSync();
    void aShortOutageIsRidden();
    void anAbortSendsOneDeleteAndStopsPolling();
    void anAbortTheBackendRefusesIsReported();
    void anAbortThatCutsAReadShortIsNotAnOutage();
    void anAbortRacingACompletedAnswerWins();
    void taskCreationKeepsTheHttpStatusForTheFallback();
    void aMissingTaskRouteFallsBackToSync();
    void otherCreationFailuresDoNotFallBack();
    void aCancelDuringCreationOnAnOldBackendStartsNothing();
    void aPendingTaskReportsQueued();
    void theProgressTextSaysStateAndTime();
    void aMeasuredProgressIsShownAsAPercentage();
    void aTickerProgressIsNeverShownAsAPercentage();
    void aCachedDecompressionNeedsNoFollowing();
    void theSheetShowsOnTimeCountedFromTheRequest();
    void everyTaskCreateGetsTheShortTimeout();
    void productRequestsCarryTheSpectralChoice();
};

#endif // TestBackendTaskFollow_h
