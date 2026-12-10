#pragma once
// TestPaneVariables.h
// QTest class for the variables of a simulation output as pane choices (#798): which variables
// the panes show, what is read and what is let go, the look each variable keeps, and the layout
// tokens (PaneVariables.h).

#include <QObject>

class TestPaneVariables : public QObject
{
    Q_OBJECT

private slots:
    void choices_aPlainCubeOffersNone();
    void choices_theRunsVariablesBesideTheWindowsOwn();
    void shown_eachVariableOnceInSlotOrder();
    void shown_hiddenPanesShowNothing();
    void shown_aPoppedOutPaneStillShows();
    void shown_dockingBackChangesNothing();
    void reconcile_aVariableShownIsReadOnce();
    void reconcile_aVariableNoPaneShowsIsLetGo();
    void reconcile_theCombinedViewKeepsItsVariables();
    void reconcile_fourToOneFreesWhatTheHiddenPanesShowed();
    void reconcile_twoPanesOnOneVariableKeepItUntilBothLeave();
    void looks_followTheVariableByName();
    void looks_forgetWhenTheVariableIsRemoved();
    void looks_aTypedRangeKeepsItsPhysicalValueWhenTheUnitsChange();
    void looks_aRangeThatCannotBeConvertedIsDropped();
    void tokens_savedByNameNotByRow();
    void tokens_anotherOutputHasOtherRows();
    void tokens_aPaneStillWaitingForTheListKeepsItsVariable();
    void tokens_aSlotWithNoProductNamesNoVariable();
    void reconcile_aVariableRemovedWhileOpeningIsReadAgain();
    void tokens_aSavedPlutoLayoutFindsItsVariablesInTheNextOutput();
    void tokens_aSaveBeforeTheRowsExistKeepsTheNames();
};
