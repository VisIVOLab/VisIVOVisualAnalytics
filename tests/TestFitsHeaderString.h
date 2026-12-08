#pragma once
// TestFitsHeaderString.h
// QTest class for the cards -> header-string conversion libwcs parses.
// Header-only pure logic; no libwcs, no GUI link.

#include <QObject>

class TestFitsHeaderString : public QObject
{
    Q_OBJECT

private slots:
    void everyCardIsPaddedToEightyColumns();
    void aLongValueKeepsItsContinuationCards();
    void theBufferAlwaysEndsWithAPaddedEnd();
    void noCardsStillYieldsAParseableHeader();
    void anAipsGlsIsReadAsTheSflWcslibReads();
    void aHeaderWithoutGlsOrRotatedIsPassedThrough();
    void aFitsDExponentIsReadAsAnExponent();
    void aGlsWithoutItsLatitudeScaleIsPassedThrough();
    void aCelestialAxisInArcsecondsIsRewrittenInDegrees();
    void arcminutesAndRadiansAreConverted();
    void aCdMatrixRowIsScaledByItsOwnAxis();
    void degreesAndOtherAxesAreLeftAlone();
    void aSplitHeaderEndsAtEnd();
    void aMissingCdeltIsOneOfTheUnitNotOneDegree();
    void theLegacyCdSpellingIsScaledLikeTheModernOne();
    void aLegacyCdIsRenamedToTheSpellingLibwcsReads();
};
