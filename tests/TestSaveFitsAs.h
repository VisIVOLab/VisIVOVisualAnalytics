#pragma once
// TestSaveFitsAs.h
// QTest class for SaveFitsAs.h: the note and the file name of File > Save FITS As
// (issue #860). Header-only pure logic; no GUI link.

#include <QObject>

class TestSaveFitsAs : public QObject
{
    Q_OBJECT

private slots:
    void aBaseImageInAnotherUnitIsAnnounced();
    void aFileWrittenAsItIsNeedsNoNote();
    void aLayerIsAnnouncedInTheUnitItIsShownIn();
    void theSuggestedNameEndsInFits();
    void theChosenPathGetsTheSuffix();
};
