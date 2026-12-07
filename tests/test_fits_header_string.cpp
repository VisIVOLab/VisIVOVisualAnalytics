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
