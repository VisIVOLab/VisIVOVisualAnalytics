// test_pv_display.cpp
// See TestPvDisplay.h.

#include "TestPvDisplay.h"

#include "PvDisplay.h"

#include <QTest>

#include <cmath>
#include <random>
#include <vector>

namespace pd = visivo::pvdisplay;
namespace vc = visivo::contours;

namespace {

/// Black, red, white.
std::vector<pd::Rgb> threeColours()
{
    return { pd::Rgb{ 0, 0, 0 }, pd::Rgb{ 255, 0, 0 }, pd::Rgb{ 255, 255, 255 } };
}

/// A diagram of noise (sigma 1) with a bright ridge: the emission is a small
/// part of the pixels, as in a cut through a galaxy.
std::vector<double> noisyDiagram(int columns, int rows, double peak)
{
    std::mt19937 gen(7);
    std::normal_distribution<double> noise(0.0, 1.0);
    std::vector<double> cells(std::size_t(columns) * std::size_t(rows));
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) {
            double v = noise(gen);
            if (std::abs(y - rows / 2) < 3 && x > columns / 3 && x < 2 * columns / 3)
                v += peak;
            cells[std::size_t(y) * std::size_t(columns) + std::size_t(x)] = v;
        }
    return cells;
}

vc::Line lineOf(double level, bool closed, bool dashed, const QString &colour,
                std::vector<std::array<double, 2>> pixels)
{
    vc::Line l;
    l.level = level;
    l.closed = closed;
    l.dashed = dashed;
    l.colour = colour;
    l.pixels = std::move(pixels);
    return l;
}

}   // namespace

void TestPvDisplay::gradientRunsFromTheFirstToTheLastColourOfTheTable()
{
    const auto stops = pd::gradientStops(threeColours());
    QVERIFY(stops.size() >= 2);
    QCOMPARE(stops.front().position, 0.0);
    QCOMPARE(stops.back().position, 1.0);
    QCOMPARE(int(stops.front().colour[0]), 0);
    QCOMPARE(int(stops.back().colour[1]), 255);
    for (std::size_t i = 1; i < stops.size(); ++i)
        QVERIFY(stops[i].position > stops[i - 1].position);
}

void TestPvDisplay::gradientOfALinearStretchFollowsTheTable()
{
    // The middle of a three-colour table is its second colour.
    const auto stops = pd::gradientStops(threeColours(), 1.0, 3);
    QCOMPARE(stops.size(), std::size_t(3));
    QCOMPARE(int(stops[1].colour[0]), 255);
    QCOMPARE(int(stops[1].colour[1]), 0);
}

void TestPvDisplay::gradientStretchTakesTheColourAtTheExponent()
{
    // t = 0.5 with exponent 2 is the colour at 0.25 of the table: with five
    // entries, entry 1.
    const std::vector<pd::Rgb> five{ pd::Rgb{ 0, 0, 0 }, pd::Rgb{ 10, 0, 0 }, pd::Rgb{ 20, 0, 0 },
                                     pd::Rgb{ 30, 0, 0 }, pd::Rgb{ 40, 0, 0 } };
    const auto stops = pd::gradientStops(five, 2.0, 3);
    QCOMPARE(int(stops[1].colour[0]), 10);
    QCOMPARE(int(stops.back().colour[0]), 40);   // the ends do not move
    QCOMPARE(int(stops.front().colour[0]), 0);
}

void TestPvDisplay::aTableWithNoColoursGivesNoGradient()
{
    QVERIFY(pd::gradientStops({}).empty());
    QVERIFY(pd::gradientStops(threeColours(), 1.0, 1).empty());
}

void TestPvDisplay::aBadExponentIsLinear()
{
    const auto linear = pd::gradientStops(threeColours(), 1.0, 5);
    for (const double bad : { 0.0, -2.0, std::nan("") }) {
        const auto stops = pd::gradientStops(threeColours(), bad, 5);
        QCOMPARE(stops.size(), linear.size());
        for (std::size_t i = 0; i < stops.size(); ++i)
            QCOMPARE(stops[i].colour, linear[i].colour);
    }
}

void TestPvDisplay::cellsAreSpreadFromFirstToLastCentre()
{
    QCOMPARE(pd::axisValue(0.0, 11, -5.0, 5.0), -5.0);
    QCOMPARE(pd::axisValue(10.0, 11, -5.0, 5.0), 5.0);
    QCOMPARE(pd::axisValue(5.0, 11, -5.0, 5.0), 0.0);
    QCOMPARE(pd::axisValue(2.5, 11, -5.0, 5.0), -2.5);
    QCOMPARE(pd::axisValue(3.0, 1, 7.0, 9.0), 7.0);   // one cell has no spread
}

void TestPvDisplay::noiseOfADiagramIgnoresTheEmission()
{
    const auto cells = noisyDiagram(120, 80, 40.0);
    const double sigma = pd::noiseOf(cells);
    QVERIFY2(std::abs(sigma - 1.0) < 0.1, qPrintable(QString::number(sigma)));
    QCOMPARE(pd::noiseOf({}), 0.0);
    QCOMPARE(pd::noiseOf(std::vector<double>(50, 3.0)), 0.0);   // flat: no noise
}

void TestPvDisplay::sigmaLevelsAreThreeFiveAndTenTimesTheNoise()
{
    const auto cells = noisyDiagram(120, 80, 40.0);
    vc::Settings s = pd::contourSettingsFor(cells, QStringLiteral("Jy/beam"));
    QCOMPARE(int(s.levelMode), int(vc::LevelMode::Sigma));
    s.multiples = QStringLiteral("3, 5, 10");
    s.negative = false;
    QString problem;
    const auto levels = vc::levels(s, &problem);
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    const double sigma = pd::noiseOf(cells);
    QCOMPARE(levels.size(), std::size_t(3));
    QVERIFY(std::abs(levels[0] - 3.0 * sigma) < 1e-9);
    QVERIFY(std::abs(levels[1] - 5.0 * sigma) < 1e-9);
    QVERIFY(std::abs(levels[2] - 10.0 * sigma) < 1e-9);
}

void TestPvDisplay::aRadioDiagramStartsWithTheNegativeSideToo()
{
    const auto cells = noisyDiagram(120, 80, 40.0);
    const vc::Settings radio = pd::contourSettingsFor(cells, QStringLiteral("Jy/beam"));
    QVERIFY(radio.multiples.contains(QLatin1String("-3")));
    const vc::Settings other = pd::contourSettingsFor(cells, QStringLiteral("K km/s"));
    QVERIFY(!other.multiples.contains(QLatin1String("-3")));
    // Either way the noise is the diagram's own.
    QVERIFY(std::abs(radio.sigma - pd::noiseOf(cells)) < 1e-12);
}

void TestPvDisplay::linesOfOneStyleShareAPathWithGaps()
{
    const std::vector<vc::Line> lines{
        lineOf(3.0, false, false, QStringLiteral("#ff0000"), { { 0, 0 }, { 1, 1 } }),
        lineOf(3.0, false, false, QStringLiteral("#ff0000"), { { 2, 2 }, { 3, 3 }, { 4, 4 } }),
    };
    const auto paths = pd::contourPaths(lines, 5, 5, 0.0, 4.0, 0.0, 4.0);
    QCOMPARE(paths.size(), std::size_t(1));
    // 2 + a gap + 3
    QCOMPARE(paths[0].points.size(), std::size_t(6));
    QVERIFY(std::isnan(paths[0].points[2][0]) && std::isnan(paths[0].points[2][1]));
    QCOMPARE(paths[0].points[3][0], 2.0);
}

void TestPvDisplay::closedLinesAreClosedAgain()
{
    const std::vector<vc::Line> lines{
        lineOf(3.0, true, false, QStringLiteral("#00ff00"), { { 1, 1 }, { 3, 1 }, { 3, 3 } }),
    };
    const auto paths = pd::contourPaths(lines, 5, 5, 0.0, 4.0, 0.0, 4.0);
    QCOMPARE(paths.size(), std::size_t(1));
    QCOMPARE(paths[0].points.size(), std::size_t(4));
    QCOMPARE(paths[0].points.back()[0], paths[0].points.front()[0]);
    QCOMPARE(paths[0].points.back()[1], paths[0].points.front()[1]);
}

void TestPvDisplay::dashedAndSolidLinesAreSeparatePaths()
{
    const std::vector<vc::Line> lines{
        lineOf(3.0, false, false, QStringLiteral("#ff0000"), { { 0, 0 }, { 1, 1 } }),
        lineOf(-3.0, false, true, QStringLiteral("#ff0000"), { { 0, 1 }, { 1, 0 } }),
        lineOf(5.0, false, false, QStringLiteral("#0000ff"), { { 2, 2 }, { 3, 3 } }),
        lineOf(1.0, false, false, QStringLiteral("#ff0000"), { { 4, 4 } }),   // one vertex: nothing
    };
    const auto paths = pd::contourPaths(lines, 5, 5, 0.0, 4.0, 0.0, 4.0);
    QCOMPARE(paths.size(), std::size_t(3));
    int dashed = 0;
    for (const auto &p : paths)
        dashed += p.dashed ? 1 : 0;
    QCOMPARE(dashed, 1);
}

void TestPvDisplay::linesAreMovedOntoTheAxes()
{
    // 11 columns over offsets -10..10 arcsec, 5 rows over 100..200 km/s.
    const std::vector<vc::Line> lines{
        lineOf(3.0, false, false, QStringLiteral("#ff0000"), { { 0, 0 }, { 5, 2 }, { 10, 4 } }),
    };
    const auto paths = pd::contourPaths(lines, 11, 5, -10.0, 10.0, 100.0, 200.0);
    QCOMPARE(paths.size(), std::size_t(1));
    QCOMPARE(paths[0].points[0][0], -10.0);
    QCOMPARE(paths[0].points[0][1], 100.0);
    QCOMPARE(paths[0].points[1][0], 0.0);
    QCOMPARE(paths[0].points[1][1], 150.0);
    QCOMPARE(paths[0].points[2][0], 10.0);
    QCOMPARE(paths[0].points[2][1], 200.0);
}
