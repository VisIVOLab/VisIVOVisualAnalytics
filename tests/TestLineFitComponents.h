#pragma once
// TestLineFitComponents.h
// QTest class for the many-component line fit's client side (issue #492): the
// request, its answer, the saved table and the recorded replay. Core-only.

#include <QObject>

class TestLineFitComponents : public QObject
{
    Q_OBJECT

private slots:
    void requestKeysAreTheBackendsModel();
    void specProblemRefusesWhatTheBackendRefuses();
    void freeParametersCountsWhatIsFitted();
    void anAnswerIsParsedWithItsErrorsAndFlags();
    void aFailureAnswerKeepsItsMessage();
    void csvHasTheProvenanceTheRowsAndNanForNoError();
    void valueAndErrorKeepTheDigitsTheErrorLeaves();
    void aRecordedFitReplaysThroughTheRecipe();
};
