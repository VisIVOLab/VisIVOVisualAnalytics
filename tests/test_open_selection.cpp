// test_open_selection.cpp
// Several files picked at once: the images share a window, the rest do not.

#include "TestOpenSelection.h"

#include "OpenSelection.h"

#include <QTest>

using namespace Qt::StringLiterals;

namespace {

bool isImage(const QString &path)
{
    return path.contains(u"img"_s);
}

}   // namespace

void TestOpenSelection::imagesGoTogether_everythingElseKeepsItsOwnWindow()
{
    const auto split = visivo::openselection::splitSelection(
            { u"/d/img1.fits"_s, u"/d/cube.fits"_s, u"/d/img2.fits"_s, u"/d/cat.csv"_s }, isImage);
    QCOMPARE(split.images, (QStringList{ u"/d/img1.fits"_s, u"/d/img2.fits"_s }));
    QCOMPARE(split.others, (QStringList{ u"/d/cube.fits"_s, u"/d/cat.csv"_s }));
}

void TestOpenSelection::theOrderPickedIsKept()
{
    // The first image is the window's own image, so the order decides which.
    const auto split = visivo::openselection::splitSelection(
            { u"/d/img3.fits"_s, u"/d/img1.fits"_s, u"/d/img2.fits"_s }, isImage);
    QCOMPARE(split.images.first(), u"/d/img3.fits"_s);
    QCOMPARE(split.images.size(), 3);
    QVERIFY(split.others.isEmpty());
}

void TestOpenSelection::aPathPickedTwiceCountsOnce()
{
    // A second copy would open a second layer of the same file.
    const auto split = visivo::openselection::splitSelection(
            { u"/d/img1.fits"_s, u"/d/img1.fits"_s, u"/d/cube.fits"_s, u"/d/cube.fits"_s }, isImage);
    QCOMPARE(split.images.size(), 1);
    QCOMPARE(split.others.size(), 1);
}

void TestOpenSelection::emptyPathsAreDropped()
{
    const auto split = visivo::openselection::splitSelection(
            { QString(), u"/d/img1.fits"_s, QString() }, isImage);
    QCOMPARE(split.images, QStringList{ u"/d/img1.fits"_s });
    QVERIFY(split.others.isEmpty());
}

void TestOpenSelection::oneFileOrNone()
{
    QVERIFY(visivo::openselection::splitSelection({}, isImage).images.isEmpty());
    const auto one = visivo::openselection::splitSelection({ u"/d/cube.fits"_s }, isImage);
    QVERIFY(one.images.isEmpty());
    QCOMPARE(one.others.size(), 1);
}
