#pragma once
// TestDockRowLayout.h
// QTest class for the measures both docks share (issue #684): the label column
// of a key/value row, the row heights, the collapsible header text, and the chip
// in front of a Session Data row. Header-only logic; no widgets.

#include <QObject>

class TestDockRowLayout : public QObject
{
    Q_OBJECT

private slots:
    void theLabelColumnIsTheSameWidthInEveryRow();
    void aNarrowRowTakesTheRoomFromTheLabelNotTheValue();
    void aValueTooWideForItsColumnGoesUnderTheLabel();
    void columnsNeverExceedTheRow();
    void anEditableRowIsTallerThanAnInfoRow();
    void aValueFieldShrinksAndGrowsBackWithItsColumn();
    void theHeaderGlyphFollowsTheState();
    void aFieldRowReadsFieldNotFiel();
    void otherKindsKeepTheirChip();
};
