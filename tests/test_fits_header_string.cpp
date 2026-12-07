// test_fits_header_string.cpp
// A remote dataset's WCS is parsed out of the cards the backend sends, and
// libwcs reads them as one flat buffer of fixed-width cards. Every rule here
// fails silently when broken - a short card shifts every keyword after it, a
// missing END makes the parser run off the end - so they are pinned.

#include "TestFitsHeaderString.h"

#include "FitsHeaderString.h"

#include <QTest>

#include <cmath>
#include <cstdlib>

namespace {
// astropy hands over card images; a trailing-space-trimmed one is what arrives.
const std::vector<std::string> kCards = {
    "SIMPLE  =                    T / conforms to FITS standard",
    "BITPIX  =                  -32",
    "NAXIS   =                    2",
    "CTYPE1  = 'RA---TAN'",
    "CRVAL1  =                 10.5",
};
}   // namespace

void TestFitsHeaderString::everyCardIsPaddedToEightyColumns()
{
    const std::string header = visivo::buildFitsHeaderString(kCards);
    // cards + END, each exactly 80 columns
    QCOMPARE(header.size(), (kCards.size() + 1) * visivo::kFitsCardLength);
    for (std::size_t i = 0; i < kCards.size(); ++i) {
        const std::string card = header.substr(i * visivo::kFitsCardLength,
                                               visivo::kFitsCardLength);
        QCOMPARE(card.size(), visivo::kFitsCardLength);
        QVERIFY2(card.rfind(kCards[i], 0) == 0,
                 qPrintable(QString::fromStdString("card " + std::to_string(i) + " = '" + card
                                                   + "'")));
        QCOMPARE(card.back(), ' ');
    }
    // The keyword of card N really starts at column 80·N - which is the whole
    // point of the padding.
    QCOMPARE(header.substr(3 * visivo::kFitsCardLength, 6), std::string("CTYPE1"));
}

void TestFitsHeaderString::aLongValueKeepsItsContinuationCards()
{
    // astropy returns the WHOLE physical sequence for a long string value - the
    // card and its CONTINUE images - as one entry. Truncating it to 80 columns
    // threw the continuations away and left a value ending in '&' that points at
    // nothing; the chunks must all survive, still 80 columns each.
    auto card80 = [](std::string text) {
        text.resize(visivo::kFitsCardLength, ' ');
        return text;
    };
    const std::string first = card80("LONGKEY = 'first half of the value, continued&'");
    const std::string cont = card80("CONTINUE  'the second half'");
    const std::string header = visivo::buildFitsHeaderString({ first + cont, "NAXIS   =  2" });
    QCOMPARE(header.size(), 4 * visivo::kFitsCardLength);
    QCOMPARE(header.substr(0, 7), std::string("LONGKEY"));
    QCOMPARE(header.substr(visivo::kFitsCardLength, 8), std::string("CONTINUE"));
    // …and the card after it still starts on its own 80-column boundary.
    QCOMPARE(header.substr(2 * visivo::kFitsCardLength, 5), std::string("NAXIS"));

    // A ragged over-long entry is padded chunk by chunk, never left short.
    std::string ragged = "COMMENT ";
    ragged.append(100, 'x');
    const std::string h2 = visivo::buildFitsHeaderString({ ragged });
    QCOMPARE(h2.size(), 3 * visivo::kFitsCardLength);   // 2 chunks + END
}

void TestFitsHeaderString::theBufferAlwaysEndsWithAPaddedEnd()
{
    const std::string header = visivo::buildFitsHeaderString(kCards);
    const std::string last = header.substr(header.size() - visivo::kFitsCardLength);
    QCOMPARE(last.substr(0, 3), std::string("END"));
    QCOMPARE(last.size(), visivo::kFitsCardLength);
    QCOMPARE(last.find_first_not_of(' ', 3), std::string::npos);
}

void TestFitsHeaderString::noCardsStillYieldsAParseableHeader()
{
    // Not a crash and not an empty buffer: libwcs is handed something it can
    // terminate on, and reports "no WCS" rather than reading past the end.
    const std::string header = visivo::buildFitsHeaderString({});
    QCOMPARE(header.size(), visivo::kFitsCardLength);
    QCOMPARE(header.substr(0, 3), std::string("END"));
}

void TestFitsHeaderString::anAipsGlsIsReadAsTheSflWcslibReads()
{
    // GLS at +45 (issue #741): the reference moves along DEC to the equator,
    // 45 / 0.0016667 = 26999.46 pixels below, and both axes say SFL.
    const std::vector<std::string> cards = {
        "NAXIS   =                    3",
        "CTYPE1  = 'RA---GLS'           / comment",
        "CTYPE2  = 'DEC--GLS'",
        "CTYPE3  = 'VRAD    '",
        "CRVAL1  =                210.0",
        "CRVAL2  =                 45.0 / reference latitude",
        "CRPIX1  =                121.0",
        "CRPIX2  =                121.0",
        "CDELT1  =           -0.0016667",
        "CDELT2  =            0.0016667",
    };
    const auto out = visivo::aipsGlsAsSfl(cards);
    QCOMPARE(out.size(), cards.size());
    QCOMPARE(out[1].substr(0, 20), std::string("CTYPE1  = 'RA---SFL'"));
    QCOMPARE(out[2].substr(0, 20), std::string("CTYPE2  = 'DEC--SFL'"));
    QCOMPARE(out[3], cards[3]);
    QCOMPARE(out[4], cards[4]);
    QCOMPARE(std::strtod(out[5].substr(10).c_str(), nullptr), 0.0);
    QCOMPARE(out[5].size(), visivo::kFitsCardLength);
    QVERIFY(std::abs(std::strtod(out[7].substr(10).c_str(), nullptr) - (121.0 - 45.0 / 0.0016667))
            < 1e-9);
    QCOMPARE(out[6], cards[6]);
}

void TestFitsHeaderString::aHeaderWithoutGlsOrRotatedIsPassedThrough()
{
    QCOMPARE(visivo::aipsGlsAsSfl(kCards), kCards);
    // A rotated GLS has no SFL equivalent: it stays as written.
    const std::vector<std::string> rotated = {
        "CTYPE1  = 'RA---GLS'", "CTYPE2  = 'DEC--GLS'", "CRVAL2  =                 45.0",
        "CDELT2  =            0.0016667", "CROTA2  =                 10.0",
    };
    QCOMPARE(visivo::aipsGlsAsSfl(rotated), rotated);
    const std::vector<std::string> cd = {
        "CTYPE1  = 'RA---GLS'", "CTYPE2  = 'DEC--GLS'", "CRVAL2  =                 45.0",
        "CD1_1   =           -0.0016667", "CD2_2   =            0.0016667",
    };
    QCOMPARE(visivo::aipsGlsAsSfl(cd), cd);
    const std::vector<std::string> legacyPc = {
        "CTYPE1  = 'RA---GLS'", "CTYPE2  = 'DEC--GLS'", "CRVAL2  =                 45.0",
        "CDELT2  =            0.0016667", "PC001002=                 -0.5",
    };
    QCOMPARE(visivo::aipsGlsAsSfl(legacyPc), legacyPc);
}

void TestFitsHeaderString::aGlsWithoutItsLatitudeScaleIsPassedThrough()
{
    // No CDELT2: libwcs takes the latitude scale from CDELT1, so the shift the
    // rewrite would compute with a default of 1 put the reference at 0.075 deg
    // instead of 45. No CRPIX2: the same with libwcs's own default.
    const std::vector<std::string> noCdelt = {
        "CTYPE1  = 'RA---GLS'", "CTYPE2  = 'DEC--GLS'", "CRVAL1  =                210.0",
        "CRVAL2  =                 45.0", "CRPIX1  =                121.0",
        "CRPIX2  =                121.0", "CDELT1  =           -0.0016667",
    };
    QCOMPARE(visivo::aipsGlsAsSfl(noCdelt), noCdelt);
    const std::vector<std::string> noCrpix = {
        "CTYPE1  = 'RA---GLS'", "CTYPE2  = 'DEC--GLS'", "CRVAL2  =                 45.0",
        "CDELT1  =           -0.0016667", "CDELT2  =            0.0016667",
    };
    QCOMPARE(visivo::aipsGlsAsSfl(noCrpix), noCrpix);
}

void TestFitsHeaderString::aFitsDExponentIsReadAsAnExponent()
{
    // 1.6667D-3 is FITS for 1.6667E-3, not 1.6667: the shift is 45 / 0.0016667.
    const std::vector<std::string> cards = {
        "CTYPE1  = 'RA---GLS'", "CTYPE2  = 'DEC--GLS'", "CRVAL2  =               4.5D+1",
        "CRPIX2  =                121.0", "CDELT2  =            1.6667D-3",
    };
    const auto out = visivo::aipsGlsAsSfl(cards);
    QVERIFY(std::abs(std::strtod(out[3].substr(10).c_str(), nullptr) - (121.0 - 45.0 / 0.0016667))
            < 1e-9);
    // A value that is not a number at all: left as written.
    const std::vector<std::string> bad = {
        "CTYPE1  = 'RA---GLS'", "CTYPE2  = 'DEC--GLS'", "CRVAL2  = 'forty-five'",
        "CDELT2  =            0.0016667",
    };
    QCOMPARE(visivo::aipsGlsAsSfl(bad), bad);
}

namespace {
std::string numCard(const char *key, const char *value)
{
    std::string c = std::string(key);
    c.resize(8, ' ');
    c += "= ";
    c += value;
    c.resize(visivo::kFitsCardLength, ' ');
    return c;
}

double valueOf(const std::vector<std::string> &cards, const char *key)
{
    for (const std::string &c : cards) {
        std::string k, text;
        double v = 0.0;
        if (visivo::detail::cardKeyValue(c, k, text) && k == key && visivo::detail::fitsReal(text, v))
            return v;
    }
    return -999.0;
}

std::string unitOf(const std::vector<std::string> &cards, const char *key)
{
    for (const std::string &c : cards) {
        std::string k, text;
        if (visivo::detail::cardKeyValue(c, k, text) && k == key)
            return text;
    }
    return "?";
}

std::vector<std::string> skyCards(const char *unit)
{
    return { numCard("NAXIS", "2"),          numCard("CTYPE1", "'RA---TAN'"),
             numCard("CTYPE2", "'DEC--TAN'"), numCard("CRVAL1", "540000.0 / reference"),
             numCard("CRVAL2", "7200.0"),    numCard("CDELT1", "-1.0"),
             numCard("CDELT2", "1.0"),       numCard("CUNIT1", unit),
             numCard("CUNIT2", unit),        numCard("CTYPE3", "'FREQ'"),
             numCard("CDELT3", "1.0E6"),     numCard("CUNIT3", "'Hz'") };
}
}   // namespace

void TestFitsHeaderString::aCelestialAxisInArcsecondsIsRewrittenInDegrees()
{
    // The case of issue #710: CDELT = 1 in ARCSEC is a 1 arcsecond pixel.
    auto cards = skyCards("'ARCSEC  '");
    QVERIFY(visivo::celestialAxesToDegrees(cards));
    QVERIFY(std::abs(valueOf(cards, "CDELT1") + 1.0 / 3600.0) < 1e-15);
    QVERIFY(std::abs(valueOf(cards, "CDELT2") - 1.0 / 3600.0) < 1e-15);
    QVERIFY(std::abs(valueOf(cards, "CRVAL1") - 150.0) < 1e-9);
    QVERIFY(std::abs(valueOf(cards, "CRVAL2") - 2.0) < 1e-9);
    QCOMPARE(unitOf(cards, "CUNIT1"), std::string("deg"));
    QCOMPARE(unitOf(cards, "CUNIT2"), std::string("deg"));
    // Every rewritten card is still one 80-column image.
    for (const std::string &c : cards)
        QCOMPARE(c.size(), visivo::kFitsCardLength);
    // The spectral axis is not an angle: untouched.
    QCOMPARE(valueOf(cards, "CDELT3"), 1.0e6);
    QCOMPARE(unitOf(cards, "CUNIT3"), std::string("Hz"));
}

void TestFitsHeaderString::arcminutesAndRadiansAreConverted()
{
    auto arcmin = skyCards("'arcmin'");
    QVERIFY(visivo::celestialAxesToDegrees(arcmin));
    QVERIFY(std::abs(valueOf(arcmin, "CDELT2") - 1.0 / 60.0) < 1e-15);
    auto rad = skyCards("'RAD'");
    QVERIFY(visivo::celestialAxesToDegrees(rad));
    QVERIFY(std::abs(valueOf(rad, "CDELT2") - 180.0 / 3.14159265358979323846) < 1e-12);
    auto word = skyCards("'ARCSECONDS'");
    QVERIFY(visivo::celestialAxesToDegrees(word));
    QVERIFY(std::abs(valueOf(word, "CDELT2") - 1.0 / 3600.0) < 1e-15);
}

void TestFitsHeaderString::aCdMatrixRowIsScaledByItsOwnAxis()
{
    // Axis 1 in arcseconds, axis 2 in degrees (odd, but each axis has its unit):
    // the row of the CD matrix belongs to the world axis, its first index.
    std::vector<std::string> cards = {
        numCard("CTYPE1", "'RA---TAN'"), numCard("CTYPE2", "'DEC--TAN'"),
        numCard("CUNIT1", "'ARCSEC'"),   numCard("CUNIT2", "'deg'"),
        numCard("CD1_1", "-3600.0"),     numCard("CD1_2", "720.0"),
        numCard("CD2_1", "0.5"),         numCard("CD2_2", "1.0"),
        numCard("PC1_1", "0.8")
    };
    QVERIFY(visivo::celestialAxesToDegrees(cards));
    QVERIFY(std::abs(valueOf(cards, "CD1_1") + 1.0) < 1e-12);
    QVERIFY(std::abs(valueOf(cards, "CD1_2") - 0.2) < 1e-12);
    QCOMPARE(valueOf(cards, "CD2_1"), 0.5);
    QCOMPARE(valueOf(cards, "CD2_2"), 1.0);
    QCOMPARE(valueOf(cards, "PC1_1"), 0.8);
}

void TestFitsHeaderString::degreesAndOtherAxesAreLeftAlone()
{
    for (const char *unit : { "'deg'", "'DEGREE'", "''" }) {
        auto cards = skyCards(unit);
        const auto before = cards;
        QVERIFY2(!visivo::celestialAxesToDegrees(cards), unit);
        QCOMPARE(cards, before);
    }
    // A linear axis in 'arcsec' is not celestial: no sky to convert.
    std::vector<std::string> linear = { numCard("CTYPE1", "'X'"), numCard("CUNIT1", "'arcsec'"),
                                        numCard("CDELT1", "2.0") };
    QVERIFY(!visivo::celestialAxesToDegrees(linear));
    QCOMPARE(valueOf(linear, "CDELT1"), 2.0);
}

void TestFitsHeaderString::aSplitHeaderEndsAtEnd()
{
    const std::string header = visivo::buildFitsHeaderString(kCards);
    const auto cards = visivo::splitFitsHeaderString(header);
    QCOMPARE(cards.size(), kCards.size());
    std::string key, value;
    QVERIFY(visivo::detail::cardKeyValue(cards[3], key, value));
    QCOMPARE(key, std::string("CTYPE1"));
    QCOMPARE(value, std::string("RA---TAN"));
    // A buffer's NUL padding after END is not read as cards.
    QCOMPARE(visivo::splitFitsHeaderString(header + std::string(2880, '\0')).size(), kCards.size());
}

void TestFitsHeaderString::aMissingCdeltIsOneOfTheUnitNotOneDegree()
{
    std::vector<std::string> cards = { numCard("CTYPE1", "'RA---TAN'"), numCard("CTYPE2", "'DEC--TAN'"),
                                       numCard("CUNIT1", "'ARCSEC'"),   numCard("CUNIT2", "'ARCSEC'"),
                                       numCard("CRVAL1", "540000.0"),   numCard("CRVAL2", "7200.0") };
    QVERIFY(visivo::celestialAxesToDegrees(cards));
    QVERIFY(std::abs(valueOf(cards, "CDELT1") - 1.0 / 3600.0) < 1e-15);
    QVERIFY(std::abs(valueOf(cards, "CDELT2") - 1.0 / 3600.0) < 1e-15);
    // A CD matrix is the scale: no CDELT is invented next to it.
    std::vector<std::string> cd = { numCard("CTYPE1", "'RA---TAN'"), numCard("CUNIT1", "'ARCSEC'"),
                                    numCard("CD1_1", "-1.0") };
    QVERIFY(visivo::celestialAxesToDegrees(cd));
    QCOMPARE(valueOf(cd, "CDELT1"), -999.0);
}

void TestFitsHeaderString::theLegacyCdSpellingIsScaledLikeTheModernOne()
{
    // CD001001 is a CD matrix libwcs reads: it carries the scale, so it is
    // converted with its axis, and no CDELT is invented next to it.
    std::vector<std::string> cards = { numCard("CTYPE1", "'RA---TAN'"), numCard("CTYPE2", "'DEC--TAN'"),
                                       numCard("CUNIT1", "'ARCSEC'"),   numCard("CUNIT2", "'ARCSEC'"),
                                       numCard("CD001001", "-1.0"),     numCard("CD002002", "1.0"),
                                       numCard("PC001001", "0.8") };
    QVERIFY(visivo::celestialAxesToDegrees(cards));
    QVERIFY(std::abs(valueOf(cards, "CD001001") + 1.0 / 3600.0) < 1e-15);
    QVERIFY(std::abs(valueOf(cards, "CD002002") - 1.0 / 3600.0) < 1e-15);
    QCOMPARE(valueOf(cards, "PC001001"), 0.8);
    QCOMPARE(valueOf(cards, "CDELT1"), -999.0);
}

void TestFitsHeaderString::aLegacyCdIsRenamedToTheSpellingLibwcsReads()
{
    std::vector<std::string> cards = { numCard("CD001001", "-1.0"), numCard("CD001002", "0.5"),
                                       numCard("CD002002", "1.0"),  numCard("CD2_1", "9.0"),
                                       numCard("CD002001", "7.0") };
    QVERIFY(visivo::renameLegacyCd(cards));
    QCOMPARE(valueOf(cards, "CD1_1"), -1.0);
    QCOMPARE(valueOf(cards, "CD1_2"), 0.5);
    QCOMPARE(valueOf(cards, "CD2_2"), 1.0);
    // The modern card that was there is not overwritten; the legacy one stays.
    QCOMPARE(valueOf(cards, "CD2_1"), 9.0);
    QCOMPARE(valueOf(cards, "CD002001"), 7.0);
    std::vector<std::string> plain = { numCard("CD1_1", "1.0"), numCard("PC001001", "1.0") };
    QVERIFY(!visivo::renameLegacyCd(plain));
}
