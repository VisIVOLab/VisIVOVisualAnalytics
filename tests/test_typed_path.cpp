#include "TestTypedPath.h"

#include "app/TypedPath.h"

#include <QtTest>

using namespace Qt::StringLiterals;

void TestTypedPath::aFilePathIsSplitIntoItsFolderAndName()
{
    const auto t = visivo::splitTypedPath(u"/data/run/snap_010.0"_s);
    QCOMPARE(t.directory, u"/data/run"_s);
    QCOMPARE(t.name, u"snap_010.0"_s);
    const auto w = visivo::splitTypedPath(u"C:\\runs\\snap_010.0.hdf5"_s);
    QCOMPARE(w.directory, u"C:\\runs"_s);
    QCOMPARE(w.name, u"snap_010.0.hdf5"_s);
}

void TestTypedPath::aFolderPathHasNoName()
{
    const auto t = visivo::splitTypedPath(u"/data/run/"_s);
    QCOMPARE(t.directory, u"/data/run"_s);
    QVERIFY(t.name.isEmpty());
    // Without any separator there is no folder to list: the caller says so.
    const auto bare = visivo::splitTypedPath(u"snap_010.0"_s);
    QVERIFY(bare.directory.isEmpty());
    QCOMPARE(bare.name, u"snap_010.0"_s);
}

void TestTypedPath::quotesAndBlanksAreDropped()
{
    QCOMPARE(visivo::splitTypedPath(u"  \"/data/run/snap_010.0\" "_s).name, u"snap_010.0"_s);
    QCOMPARE(visivo::cleanedTypedPath(u" '/data/run' "_s), u"/data/run"_s);
}

void TestTypedPath::aNameAtTheRootListsTheRoot()
{
    const auto t = visivo::splitTypedPath(u"/snap_000"_s);
    QCOMPARE(t.directory, u"/"_s);
    QCOMPARE(t.name, u"snap_000"_s);
}
