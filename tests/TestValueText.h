#pragma once
// TestValueText.h
// QTest class for the text of the editable value fields (issue #1037): the
// significant digits, scientific notation, the number a field stands for and
// the unit named beside it. Header-only logic; no window.

#include <QObject>

class TestValueText : public QObject
{
    Q_OBJECT

private slots:
    void fourSignificantDigits();
    void scientificBelowAThousandthAndFromAHundredThousand();
    void theEndsOfANarrowRangeStayApart();
    void theFieldKeepsTheFullNumberUntilTheUserTypes();
    void whatIsTypedReadsBack();
    void theUnitIsTheSurfacesAndEmptyWithoutBunit();
    void theSliceBarIsTitledByWhatTheSliceShows();
};
