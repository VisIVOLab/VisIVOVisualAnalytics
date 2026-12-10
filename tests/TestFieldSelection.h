#pragma once
// TestFieldSelection.h
// QTest class for FieldSelection: which field the cube window's FIELDS section
// shows the settings of (#684). Header-only pure logic.

#include <QObject>

class TestFieldSelection : public QObject
{
    Q_OBJECT

private slots:
    void aWantedFieldTheViewHasIsDetailed();
    void aFieldThatIsGoneFallsBackToThePreviousOne();
    void withNoChoiceTheLastAddedFieldIsDetailed();
    void aViewWithOnlyItsOwnFieldDetailsThat();
    void anEmptyViewHasNothingToDetail();
    void aRowResolvesToItsAddedField();
    void theOverviewLineStaysShort();
    void layerControls_showOnlyWithAnAddedField();
    void anEndTheEditorDidNotTouchStaysAsItWas();
    void aOneEndedRangeIsHonouredEndByEnd();
    void aFlatRangeOpensAroundItsValue();
    void theLogFloorOnlyReplacesAnAutoMin();
    void aFlatRangeIsOpened();
    void aCrossedRangeMovesTheAutoEnd();
    void aLogFloorAboveATypedMaxMovesTheFloor();
    void theBarSaysWhereItsAutoEndsComeFrom();
    void aBlankSentinelIsNotTheVolumesLogFloor();
};
