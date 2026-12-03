#pragma once
// TestAlmaArchive.h
// QTest class for AlmaArchive.h — the ALMA Science Archive window's requests,
// answers and words (issue #497). Core-only; reads the backend's request
// models from the repository so a renamed field fails here, not in a search.

#include <QObject>

class TestAlmaArchive : public QObject
{
    Q_OBJECT

private slots:
    void aTargetBoxHoldsANameOrAPosition();
    void aSexagesimalPositionIsReadWithItsSignAndRightAscensionInHours();
    void theSearchBodyCarriesOnlyWhatWasAsked();
    void theBodiesUseTheBackendModelsFieldNames();
    void anObservationAnswerIsRead();
    void aProductListIsReadWithSizesAndTheCutoutService();
    void aCutoutBecomesAWavelengthIntervalInMetres();
    void aFetchBodyAsksForACutoutOnlyWhenOneIsGiven();
    void aFetchAnswerIsRead();
    void aSizeIsAskedAboutBeforeAnythingIsFetched();
    void aFetchedPathBelongsToTheBackendThatFetchedIt();
    void theWordsSayWhatIsNotKnown();
    void theArchiveRoutesHaveTimeoutsAboveTheBackendsOwn();
    void theFetchTaskIsKnownToTheTaskFollower();
};
