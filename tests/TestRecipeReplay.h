#pragma once
// TestRecipeReplay.h
// QTest class for File > Replay Recipe (issue #864): reading a visivo-recipe/1 into a plan,
// which steps can be replayed and why the others cannot, and the call built for each.

#include <QObject>

class TestRecipeReplay : public QObject
{
    Q_OBJECT

private slots:
    void aRecipeRecordedByTheAppIsReadBack();
    void stepsAreClassifiedByWhatTheyNeed();
    void aRouteThatIsNotOursIsRefused();
    void theCallIsBuiltAgainstTheDatasetThatWasOpened();
    void aFileThatIsNotARecipeIsRefusedWithTheReason();
    void theConfirmationListsEveryStepAndWhyOnesAreLeftOut();
};
