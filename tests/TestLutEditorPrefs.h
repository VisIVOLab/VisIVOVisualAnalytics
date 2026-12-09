#pragma once
// TestLutEditorPrefs.h
// QTest class for the remembered choice of the colour map editor: panel or
// floating window. Settings logic only; no window.

#include <QObject>

class TestLutEditorPrefs : public QObject
{
    Q_OBJECT

private slots:
    void defaultsKeepTheFloatingWindow();
    void roundTripsThroughSettings();
    void openingThePanelAlsoChoosesIt();
    void closingThePanelKeepsTheChoice();
    void poppingOutGoesBackToTheWindow();
    void aPanelLeftOpenByAnOlderBuildStaysClosed();
    void thePanelFollowsTheActivePane();
    void anEditButtonsRequestHoldsOnItsPaneOnly();
    void aRefilledSlotEndsTheRequest();
};
