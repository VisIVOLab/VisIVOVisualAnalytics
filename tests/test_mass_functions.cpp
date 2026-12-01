// test_mass_functions.cpp
// See TestMassFunctions.h.

#include "TestMassFunctions.h"

#include "app/MassFunctions.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

#include <cmath>
#include <cstring>

using namespace Qt::StringLiterals;
namespace mf = visivo::massfn;

namespace {

/// @p count copies of @p value.
QVector<double> repeated(double value, int count)
{
    return QVector<double>(count, value);
}

QVector<double> concat(std::initializer_list<QVector<double>> parts)
{
    QVector<double> out;
    for (const QVector<double> &p : parts)
        out += p;
    return out;
}

double bigEndianDouble(const QByteArray &bytes, int at)
{
    quint64 bits = 0;
    for (int i = 0; i < 8; ++i)
        bits = (bits << 8) | static_cast<quint8>(bytes[at + i]);
    double v;
    std::memcpy(&v, &bits, sizeof v);
    return v;
}

}   // namespace

void TestMassFunctions::oneSolarMassPerYearAtTenPercentIsFiveAndAHalfTimesTenToThe45()
{
    // 1 Msun/yr = 6.30e25 g/s; times c^2 = 5.66e46 erg/s; a tenth of it radiated.
    const double l = mf::bolometricLuminosity(1.0, 0.1);
    QVERIFY2(std::abs(l / 5.66e45 - 1.0) < 2.0e-3, qPrintable(QString::number(l, 'g', 6)));
    QVERIFY(std::abs(mf::ergPerSecondPerMsunYr() / 5.66e46 - 1.0) < 2.0e-3);
}

void TestMassFunctions::theLuminosityOfARateScalesWithTheEfficiency()
{
    QCOMPARE(mf::bolometricLuminosity(2.0, 0.2) / mf::bolometricLuminosity(1.0, 0.1), 4.0);
    QCOMPARE(mf::bolometricLuminosity(0.0, 0.1), 0.0);
    const QVector<double> logs = mf::logLuminosities({ 1.0, 0.0, -1.0, mf::kNaN }, 0.1);
    QCOMPARE(logs.size(), 4);
    QVERIFY(std::abs(logs[0] - std::log10(5.66472e45)) < 1e-3);
    // A rate that is zero, negative or unknown has no luminosity.
    QVERIFY(std::isnan(logs[1]) && std::isnan(logs[2]) && std::isnan(logs[3]));
    QVERIFY(std::isnan(mf::logLuminosities({ 1.0 }, 0.0)[0]));
}

void TestMassFunctions::theStellarMassFunctionOfAKnownDistributionIsItsCountsOverVolumeAndWidth()
{
    // 100 galaxies at log M = 9.05, 25 at 9.25, 4 at 9.85 in 1e6 Mpc^3, bins of 0.2 dex.
    const QVector<double> logM = concat({ repeated(9.05, 100), repeated(9.25, 25), repeated(9.85, 4) });
    const mf::Function f = mf::makeFunction(u"SMF"_s, logM, 0.2, 1.0e6, 0.7);
    QCOMPARE(f.used, qint64(129));
    // 9.0 to 10.0: five bins, the ones between the populated ones empty.
    QCOMPARE(f.bins.size(), 5);
    QVERIFY(std::abs(f.bins[0].logLo - 9.0) < 1e-12 && std::abs(f.bins[0].logHi - 9.2) < 1e-12);
    QCOMPARE(f.bins[0].count, qint64(100));
    QCOMPARE(f.bins[1].count, qint64(25));
    QCOMPARE(f.bins[2].count, qint64(0));
    QCOMPARE(f.bins[3].count, qint64(0));
    QCOMPARE(f.bins[4].count, qint64(4));
    QVERIFY(std::abs(f.bins[0].phi - 100.0 / (1.0e6 * 0.2)) < 1e-15);
    QVERIFY(std::abs(f.bins[1].phi - 25.0 / (1.0e6 * 0.2)) < 1e-15);
    QCOMPARE(f.bins[2].phi, 0.0);
    // Integrated over the bins, the function is the number density of the sample.
    double density = 0;
    for (const mf::Bin &b : f.bins)
        density += b.phi * f.width;
    QVERIFY(std::abs(density - 129.0 / 1.0e6) < 1e-15);
}

void TestMassFunctions::theErrorIsPoissonAndAnEmptyBinHasNone()
{
    const QVector<double> logM = concat({ repeated(9.05, 100), repeated(9.85, 4) });
    const mf::Function f = mf::makeFunction(u"SMF"_s, logM, 0.2, 1.0e6, mf::kNaN);
    QVERIFY(std::abs(f.bins[0].phiError - std::sqrt(100.0) / (1.0e6 * 0.2)) < 1e-15);
    QVERIFY(std::abs(f.bins[4].phiError - 2.0 / (1.0e6 * 0.2)) < 1e-15);
    QCOMPARE(f.bins[2].phiError, 0.0);
    // The relative error is 1 / sqrt(N): a tenth for 100 galaxies.
    QVERIFY(std::abs(f.bins[0].phiError / f.bins[0].phi - 0.1) < 1e-12);
}

void TestMassFunctions::aValueOnAnEdgeBelongsToTheBinThatStartsThere()
{
    // 8.2 / 0.2 is 40.99999999999999 in floating point: the bin of 8.2 to 8.4 still has it.
    const mf::Function f = mf::makeFunction(u"SMF"_s, { 8.2, 8.3, 8.4 }, 0.2, 1.0, mf::kNaN);
    QCOMPARE(f.bins.size(), 2);
    QVERIFY(std::abs(f.bins[0].logLo - 8.2) < 1e-12);
    QCOMPARE(f.bins[0].count, qint64(2));
    QCOMPARE(f.bins[1].count, qint64(1));
}

void TestMassFunctions::theTwoConventionsOfHDifferByHCubed()
{
    const double h = 0.7, mpcH3 = 1.0e9, mpc3 = mpcH3 / (h * h * h);
    const QVector<double> logM = repeated(10.1, 50);
    const mf::Function f = mf::makeFunction(u"SMF"_s, logM, 0.2, mpc3, h);
    // Per (Mpc/h)^3 the same 50 galaxies are in a volume h^3 times smaller in number terms:
    // the density is N / (V_h dlog) with V_h = V h^3.
    QVERIFY(std::abs(f.bins[0].phiH - 50.0 / (mpcH3 * 0.2)) / f.bins[0].phiH < 1e-12);
    QVERIFY(std::abs(f.bins[0].phiH * h * h * h - f.bins[0].phi) / f.bins[0].phi < 1e-12);
    QVERIFY(std::abs(f.bins[0].phiHError * h * h * h - f.bins[0].phiError) / f.bins[0].phiError < 1e-12);
}

void TestMassFunctions::withoutAVolumeTheBinsAreCountsPerDex()
{
    const mf::Function f = mf::makeFunction(u"SMF"_s, repeated(9.05, 30), 0.2, mf::kNaN, 0.7);
    QVERIFY(!f.normalised());
    QVERIFY(std::abs(f.bins[0].phi - 30.0 / 0.2) < 1e-12);
    QVERIFY(std::abs(f.bins[0].phiError - std::sqrt(30.0) / 0.2) < 1e-12);
    // Without a volume there is no density in either convention.
    QVERIFY(std::isnan(f.bins[0].phiH));
}

void TestMassFunctions::whatCannotBeCountedIsLeftOutAndSaid()
{
    const QVector<double> logM = { 9.05, 9.06, mf::kNaN, 7.0, 7.1, 9.3 };
    const mf::Function f = mf::makeFunction(u"SMF"_s, logM, 0.2, 100.0, 0.7, 8.0);
    QCOMPARE(f.dropped, qint64(1));        // no value
    QCOMPARE(f.belowMinimum, qint64(2));   // under the limit
    QCOMPARE(f.used, qint64(3));
    QVERIFY(std::abs(f.bins.first().logLo - 9.0) < 1e-12);
    // Masses go through log10: zero and negative ones have no logarithm.
    const QVector<double> logs = mf::logOf({ 1.0e10, 0.0, -3.0, mf::kNaN });
    QVERIFY(std::abs(logs[0] - 10.0) < 1e-12);
    QVERIFY(std::isnan(logs[1]) && std::isnan(logs[2]) && std::isnan(logs[3]));
    // No object at all: a function with no bin, not a crash.
    QVERIFY(mf::makeFunction(u"SMF"_s, {}, 0.2, 100.0, 0.7).bins.isEmpty());
    QVERIFY(mf::makeFunction(u"SMF"_s, { 9.0 }, 0.0, 100.0, 0.7).bins.isEmpty());
}

void TestMassFunctions::theLuminosityFunctionIsBinnedInLogLAndShiftsWithTheEfficiency()
{
    // Ten black holes at 1 Msun/yr and two at 100: L = 5.66e45 and 5.66e47 at eps = 0.1.
    const QVector<double> rates = concat({ repeated(1.0, 10), repeated(100.0, 2) });
    const mf::Function f = mf::makeFunction(u"BHLF"_s, mf::logLuminosities(rates, 0.1), 0.5, 1.0e9, 0.7);
    // log L = 45.75 -> [45.5, 46.0); 47.75 -> [47.5, 48.0).
    QVERIFY(std::abs(f.bins.first().logLo - 45.5) < 1e-12);
    QCOMPARE(f.bins.first().count, qint64(10));
    QCOMPARE(f.bins.last().count, qint64(2));
    QVERIFY(std::abs(f.bins.last().logLo - 47.5) < 1e-12);
    QCOMPARE(f.bins.size(), 5);
    QVERIFY(std::abs(f.bins[0].phi - 10.0 / (1.0e9 * 0.5)) < 1e-18);
    // Twice the efficiency moves every luminosity up by log10(2) (0.301 dex).
    const QVector<double> shifted = mf::logLuminosities(rates, 0.2);
    for (int i = 0; i < rates.size(); ++i)
        QVERIFY(std::abs(shifted[i] - mf::logLuminosities(rates, 0.1)[i] - std::log10(2.0)) < 1e-12);
}

void TestMassFunctions::baldryDoubleSchechterAtItsKneeIsTheSumOfItsAmplitudes()
{
    // At M = M* the exponential is 1/e and every power is 1: ln10 / e (phi1 + phi2).
    const double expected = std::log(10.0) * std::exp(-1.0) * (3.96e-3 + 0.79e-3);
    QVERIFY(std::abs(mf::baldry2012(10.66) / expected - 1.0) < 1e-12);
    QVERIFY(std::abs(mf::baldry2012(10.66) / 4.0236e-3 - 1.0) < 1e-3);
    // It falls off above the knee and rises, slowly, towards low masses.
    QVERIFY(mf::baldry2012(11.5) < mf::baldry2012(11.0));
    QVERIFY(mf::baldry2012(11.0) < mf::baldry2012(10.66));
    QVERIFY(mf::baldry2012(8.0) > 0.0);
}

void TestMassFunctions::theAnswerOfTheBackendIsParsedAndCheckedAgainstItself()
{
    const QJsonObject answer{
        { u"valid"_s, true }, { u"error"_s, QString() },
        { u"volume"_s,
          QJsonObject{ { u"volume_mpc3"_s, 2.7e9 }, { u"volume_mpc_h3"_s, 1.0e9 },
                       { u"hubble_param"_s, 0.72 }, { u"redshift"_s, 0.0 },
                       { u"cosmological"_s, true }, { u"zoom_suspected"_s, false },
                       { u"notes"_s, QJsonArray{} } } },
        { u"black_holes"_s,
          QJsonObject{ { u"n_total"_s, 5 }, { u"n_accreting"_s, 3 },
                       { u"rates_msun_yr"_s, QJsonArray{ 0.5, 1.5, 2.5 } },
                       { u"definition"_s, u"BHMD"_s } } },
        { u"warnings"_s, QJsonArray{ u"w"_s } } };
    const mf::Population p = mf::parsePopulation(answer);
    QVERIFY2(p.valid, qPrintable(p.error));
    QCOMPARE(p.volume.mpc3, 2.7e9);
    QCOMPARE(p.volume.mpcH3, 1.0e9);
    // The two volumes differ by h^3 (2.7e9 * 0.72^3 = 1.0e9).
    QVERIFY(std::abs(p.volume.mpc3 * std::pow(p.volume.h, 3) / p.volume.mpcH3 - 1.0) < 0.01);
    QVERIFY(p.haveBlackHoles);
    QCOMPARE(p.blackHoles, qint64(5));
    QCOMPARE(p.ratesMsunYr, (QVector<double>{ 0.5, 1.5, 2.5 }));
    QCOMPARE(p.warnings, QStringList{ u"w"_s });

    // The volume alone: no black-hole block.
    QJsonObject alone = answer;
    alone.remove(u"black_holes"_s);
    const mf::Population volumeOnly = mf::parsePopulation(alone);
    QVERIFY(volumeOnly.valid && !volumeOnly.haveBlackHoles);

    // A list that is not the count it announces would put the wrong luminosities on the plot.
    QJsonObject wrong = answer;
    QJsonObject holes = wrong.value(u"black_holes"_s).toObject();
    holes.insert(u"n_accreting"_s, 4);
    wrong.insert(u"black_holes"_s, holes);
    const mf::Population bad = mf::parsePopulation(wrong);
    QVERIFY(!bad.valid && bad.error.contains(u"3 accretion rates"_s));
    // No volume is no normalisation.
    QJsonObject none = answer;
    none.insert(u"volume"_s, QJsonObject{});
    QVERIFY(!mf::parsePopulation(none).valid);

    const QJsonObject body = mf::populationBody(u"d1"_s, u"b1"_s);
    QCOMPARE(body.value(u"dataset_id"_s).toString(), u"d1"_s);
    QCOMPARE(body.value(u"bh_dataset_id"_s).toString(), u"b1"_s);
    QVERIFY(!mf::populationBody(u"d1"_s, QString()).contains(u"bh_dataset_id"_s));
}

void TestMassFunctions::theZoomInEvidenceIsKept()
{
    const QJsonObject answer{
        { u"valid"_s, true }, { u"error"_s, QString() },
        { u"volume"_s,
          QJsonObject{ { u"volume_mpc3"_s, 2.7e9 }, { u"zoom_suspected"_s, true },
                       { u"low_resolution_particles"_s,
                         QJsonObject{ { u"2"_s, 543870 }, { u"3"_s, 1606625 } } },
                       { u"notes"_s, QJsonArray{ u"a zoom-in"_s } } } } };
    const mf::Population p = mf::parsePopulation(answer);
    QVERIFY(p.valid && p.volume.zoomSuspected);
    QCOMPARE(p.volume.lowResolution, u"type 2: 543870, type 3: 1606625"_s);
    QCOMPARE(p.volume.notes, QStringList{ u"a zoom-in"_s });
}

void TestMassFunctions::theCsvCarriesEveryDefinitionAndABinPerLine()
{
    const mf::Function smf = mf::makeFunction(u"SMF"_s, repeated(9.05, 4), 0.2, 1.0e3, 0.7);
    const mf::Function lf = mf::makeFunction(u"BHLF"_s, repeated(45.7, 2), 0.5, 1.0e3, 0.7);
    const QString csv = mf::toCsv({ smf, lf }, { u"volume: the box"_s, u"efficiency: 0.1"_s });
    const QStringList lines = csv.split(u'\n', Qt::SkipEmptyParts);
    QCOMPARE(lines[0], u"# volume: the box"_s);
    QCOMPARE(lines[1], u"# efficiency: 0.1"_s);
    QVERIFY(lines[2].startsWith(u"function,log10_x_low"_s));
    QCOMPARE(lines.size(), 5);   // two comments, the header, a bin of each function
    const QStringList first = lines[3].split(u',');
    QCOMPARE(first[0], u"SMF"_s);
    QCOMPARE(first[4], u"4"_s);
    QVERIFY(std::abs(first[5].toDouble() - 4.0 / (1.0e3 * 0.2)) < 1e-9);
    QCOMPARE(lines[4].split(u',')[0], u"BHLF"_s);
}

void TestMassFunctions::theFitsFileHasAPrimaryHeaderAndOneTablePerFunction()
{
    const mf::Function smf = mf::makeFunction(u"SMF"_s, concat({ repeated(9.05, 4), repeated(9.45, 1) }),
                                              0.2, 1.0e3, 0.7);
    const mf::Function lf = mf::makeFunction(u"BHLF"_s, repeated(45.7, 2), 0.5, 1.0e3, 0.7);
    const QByteArray fits = mf::toFits({ smf, lf }, { u"volume: the comoving box, 1000 Mpc^3"_s });
    QCOMPARE(fits.size() % 2880, 0);
    QVERIFY(fits.startsWith("SIMPLE  =                    T"));
    QCOMPARE(fits.count("XTENSION= 'BINTABLE'"), 2);
    QVERIFY(fits.contains("EXTNAME = 'SMF"));
    QVERIFY(fits.contains("EXTNAME = 'BHLF"));
    QVERIFY(fits.contains("COMMENT volume: the comoving box, 1000 Mpc^3"));
    const int primaryEnd = 2880;
    QCOMPARE(fits.mid(primaryEnd, 20), QByteArray("XTENSION= 'BINTABLE'"));
    // The first row of the first table: the bin [9.0, 9.2) with 4 counts, as big-endian doubles.
    const int header = fits.indexOf("END     ", primaryEnd);
    QVERIFY(header > 0);
    QCOMPARE((header - primaryEnd) % 80, 0);   // cards of 80 characters
    const int dataAt = primaryEnd + ((header - primaryEnd) / 2880 + 1) * 2880;
    QVERIFY(std::abs(bigEndianDouble(fits, dataAt) - 9.0) < 1e-12);
    QVERIFY(std::abs(bigEndianDouble(fits, dataAt + 8) - 9.2) < 1e-12);
    QCOMPARE(bigEndianDouble(fits, dataAt + 24), 4.0);
    QVERIFY(std::abs(bigEndianDouble(fits, dataAt + 32) - 4.0 / (1.0e3 * 0.2)) < 1e-12);
}

void TestMassFunctions::textIsWrappedAtWordsToTheWidth()
{
    const QStringList lines = mf::wrapText(u"one two three four five six"_s, 11);
    QCOMPARE(lines, (QStringList{ u"one two"_s, u"three four"_s, u"five six"_s }));
    QCOMPARE(mf::wrapText(u"extraordinarily"_s, 5), QStringList{ u"extraordinarily"_s });
    QVERIFY(mf::wrapText(QString(), 10).isEmpty());
}

void TestMassFunctions::aFitsHeaderIsPrintableAsciiWhateverTheText()
{
    const QByteArray card = mf::detail::card(QStringLiteral(u"COMMENT catalogue Mérida\tgroup \u4e2d"));
    QCOMPARE(card.size(), 80);
    for (const char c : card)
        QVERIFY(c >= 0x20 && c < 0x7f);
    QVERIFY(card.startsWith("COMMENT catalogue Merida?group ?"));
}
