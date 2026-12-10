#pragma once
// TestFieldCardModel.h
// QTest class for FieldCardModel: the fields of a simulation view as the rows of the
// layer-card list (#825). QtCore only; the delegate that draws the cards is widget code.

#include <QObject>

class TestFieldCardModel : public QObject
{
    Q_OBJECT

private slots:
    void theWindowsOwnFieldIsTheFirstCardAndCannotBeRemoved();
    void everyCardAnswersTheRolesTheDelegateReads();
    void aCardOfThisModelHasNoBlendTick();
    void ticking_aCardTellsTheWindowOnce();
    void refreshingInPlaceKeepsTheRowsAndTellsTheView();
    void refreshingWithAnotherNumberOfCardsResets();
    void aCardIsFoundByName();
    void theRolesAreTheOnesLayerListModelAnswersToo();
    void onlyTheCardsMarkedMovableCanBeDragged();
    void theFirstCardStaysFirst();
    void movingACardReordersTheRowsAndKeepsItsState();
    void theSelectedFieldStaysTheSameFieldWhenCardsMove();
    void aDropMovesTheCardAndRefusesAboveTheFirst();
};
