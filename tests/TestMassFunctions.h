#ifndef TestMassFunctions_h
#define TestMassFunctions_h

// TestMassFunctions.h
// The stellar mass function and the black-hole luminosity function (issue #602):
// app/MassFunctions.h. The task that brings the box's volume and the accretion
// rates is run against a mock backend in TestParticleProfiles.

#include <QObject>

class TestMassFunctions : public QObject
{
    Q_OBJECT

private slots:
    void oneSolarMassPerYearAtTenPercentIsFiveAndAHalfTimesTenToThe45();
    void theLuminosityOfARateScalesWithTheEfficiency();
    void theStellarMassFunctionOfAKnownDistributionIsItsCountsOverVolumeAndWidth();
    void theErrorIsPoissonAndAnEmptyBinHasNone();
    void aValueOnAnEdgeBelongsToTheBinThatStartsThere();
    void theTwoConventionsOfHDifferByHCubed();
    void withoutAVolumeTheBinsAreCountsPerDex();
    void whatCannotBeCountedIsLeftOutAndSaid();
    void theLuminosityFunctionIsBinnedInLogLAndShiftsWithTheEfficiency();
    void baldryDoubleSchechterAtItsKneeIsTheSumOfItsAmplitudes();
    void theAnswerOfTheBackendIsParsedAndCheckedAgainstItself();
    void theZoomInEvidenceIsKept();
    void theCsvCarriesEveryDefinitionAndABinPerLine();
    void theFitsFileHasAPrimaryHeaderAndOneTablePerFunction();
    void aFitsHeaderIsPrintableAsciiWhateverTheText();
    void textIsWrappedAtWordsToTheWidth();
};

#endif
