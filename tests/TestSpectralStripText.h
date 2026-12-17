#pragma once
// TestSpectralStripText.h
// QTest class for the channel strip's one spectral-value formatter (#980). Header-only, no GUI.

#include <QObject>

class TestSpectralStripText : public QObject
{
    Q_OBJECT

private slots:
    void aVelocityIsWrittenToAHundredthOfTheChannelWidth();
    void aFrequencyKeepsTheDigitsItsChannelsNeed();
    void theTextIsShortAndTheSameWhateverThePane();
    void noUnitOrFrameLeavesNoStraySpace();
    void aBadStepOrValueIsHandled();
};
