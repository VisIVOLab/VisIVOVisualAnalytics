#pragma once
// TestPlutoCompanions.h
// QTest class for app/PlutoCompanions.h: the files of a PLUTO output as the
// backend reports them, what is still to choose, and the request that sends the
// choice (#585).

#include <QObject>

class TestPlutoCompanions : public QObject
{
    Q_OBJECT

private slots:
    void parseStatus_readsTheRowsOfAnIncompleteOutput();
    void parseStatus_hasNoRowsForAnythingElse();
    void parseReply_carriesTheRefusalOfAChoice();
    void missingRequired_followsWhatIsShown();
    void howText_saysHowEachFileGotThere();
    void choiceBody_carriesOnlyWhatWasChosen();
    void requestBody_isTheDataFileAndTheChoice();
    void isPlutoPath_knowsReferencesAndViews();
    void needsReopen_isForTheGridAndTheOutOnly();
};
