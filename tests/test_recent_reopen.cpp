#include "TestRecentReopen.h"

#include "app/RecentDatasetsManager.h"
#include "app/RecentReopen.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

void TestRecentReopen::entriesThatNameAFile()
{
    for (const char *type : { "cube", "image", "velocity", "catalogue", "vbt", "vbt-volume" })
        QVERIFY2(visivo::recentEntryNamesAFile(QString::fromLatin1(type), QStringLiteral("remote")),
                 type);
    // SKAVA entries are resolved through discovery again; HiPS has no file.
    QVERIFY(!visivo::recentEntryNamesAFile(QStringLiteral("cube"), QStringLiteral("skava")));
    QVERIFY(!visivo::recentEntryNamesAFile(QStringLiteral("hips"), QStringLiteral("remote")));
}

void TestRecentReopen::nodeFilesAreNotLookedForHere()
{
    // A SODA cutout and a node product live on their SKAVA node: "not found"
    // on this window's backend would be a confident wrong answer.
    QVERIFY(!visivo::recentEntryNamesAFile(QStringLiteral("cube"), QStringLiteral("soda")));
    QVERIFY(!visivo::recentEntryNamesAFile(QStringLiteral("image"), QStringLiteral("node")));
    // A cutout recorded before it had its own source is told by its name.
    QVERIFY(!visivo::recentEntryNamesAFile(QStringLiteral("cube"), QStringLiteral("remote"),
                                           QStringLiteral("obs42 [SODA cutout]")));
    QVERIFY(visivo::recentEntryNamesAFile(QStringLiteral("cube"), QStringLiteral("remote"),
                                          QStringLiteral("hcg44.fits")));
}

void TestRecentReopen::aFieldIsLookedForAsItsDataFile()
{
    QCOMPARE(visivo::recentEntryFile(QStringLiteral("/sim/volume.bin::vbt-field=2")),
             QStringLiteral("/sim/volume.bin"));
    QCOMPARE(visivo::recentEntryFile(QStringLiteral("/data/hcg44.fits")),
             QStringLiteral("/data/hcg44.fits"));
}

void TestRecentReopen::aFileBehindAClosedFolderIsNotCalledMissing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString present = dir.filePath(QStringLiteral("cube.fits"));
    QFile f(present);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();
    QCOMPARE(visivo::localFileState(present), visivo::LocalFileState::Present);
    QCOMPARE(visivo::localFileState(dir.filePath(QStringLiteral("gone.fits"))),
             visivo::LocalFileState::Missing);
    // A deleted folder too: the nearest folder that exists could be read.
    QCOMPARE(visivo::localFileState(dir.filePath(QStringLiteral("old/run/gone.fits"))),
             visivo::LocalFileState::Missing);

    // A folder we may not search: what is inside cannot be told apart.
    QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("closed")));
    const QString closed = dir.filePath(QStringLiteral("closed"));
    QFile inner(closed + QStringLiteral("/cube.fits"));
    QVERIFY(inner.open(QIODevice::WriteOnly));
    inner.close();
    QVERIFY(QFile::setPermissions(closed, QFileDevice::Permissions()));
    if (QFileInfo(closed + QStringLiteral("/cube.fits")).exists()) {
        QFile::setPermissions(closed, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                              | QFileDevice::ExeOwner);
        QSKIP("running with privileges that ignore folder permissions");
    }
    QCOMPARE(visivo::localFileState(closed + QStringLiteral("/cube.fits")),
             visivo::LocalFileState::Unreadable);
    QFile::setPermissions(closed, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                          | QFileDevice::ExeOwner);
}

void TestRecentReopen::onlyTheClassifiersNotFoundIsMissing()
{
    QVERIFY(visivo::classifierSaysNotFound(false, QStringLiteral("File not found.")));
    // A backend that is down, or a file it cannot read, is not "missing": the
    // open goes on and says what went wrong.
    QVERIFY(!visivo::classifierSaysNotFound(false, QStringLiteral("Connection refused")));
    QVERIFY(!visivo::classifierSaysNotFound(false, QString()));
    QVERIFY(!visivo::classifierSaysNotFound(true, QStringLiteral("File not found.")));
}

void TestRecentReopen::anUnsupportedOpenIsSaidOnceWithItsReason()
{
    // The reason names the file already: not "Could not open x: x is not ...".
    QCOMPARE(visivo::openFailureText(QStringLiteral("x.fits.gz"),
                                         QStringLiteral("x.fits.gz is not a valid gzip-compressed FITS file.")),
             QStringLiteral("x.fits.gz is not a valid gzip-compressed FITS file."));
    QCOMPARE(visivo::openFailureText(QStringLiteral("t.csv.gz"),
                                         QStringLiteral("Compressed file.\n  Decompress it first.")),
             QStringLiteral("Could not open t.csv.gz: Compressed file. Decompress it first."));
    QCOMPARE(visivo::openFailureText(QStringLiteral("a.bin"), QString()),
             QStringLiteral("Could not open a.bin."));
    // No name to give: it is said as "the file", not dropped.
    QCOMPARE(visivo::openFailureText(QString(), QStringLiteral("Bad header.")),
             QStringLiteral("Could not open the file: Bad header."));
}

void TestRecentReopen::theMessageSaysWhere()
{
    const QString here = visivo::recentMissingText(QStringLiteral("hcg44.fits"),
                                                   QStringLiteral("/data/hcg44.fits"), QString());
    QVERIFY(here.contains(QStringLiteral("Could not open hcg44.fits: there is no file at")));
    QVERIFY(here.contains(QStringLiteral("/data/hcg44.fits")));
    QVERIFY(here.contains(QStringLiteral("the ✕ on its row in Recent Datasets")));
    QVERIFY(!here.contains(QLatin1Char('\n')));
    QVERIFY(!here.contains(QStringLiteral("Unsupported")));
    const QString there = visivo::recentMissingText(QStringLiteral("cube.fits"),
                                                    QStringLiteral("/scratch/cube.fits"),
                                                    QStringLiteral("pleiadi-gpu"));
    QVERIFY(there.contains(QStringLiteral("not found on pleiadi-gpu")));
}

void TestRecentReopen::everyOpenFailureOnTheStripIsOneLineWithItsReason()
{
    // File not found, from the classifier: local and remote backend.
    QCOMPARE(visivo::notFoundOpenText(QStringLiteral("/d/a.fits"), QString()),
             QStringLiteral("Could not open /d/a.fits: not found on the backend, or outside the "
                            "folders it may read."));
    QVERIFY(visivo::notFoundOpenText(QStringLiteral("/d/a.fits"), QStringLiteral("pleiadi"))
                    .contains(QStringLiteral("not found on pleiadi,")));
    // A snapshot still being written, and a hyperslab the file cannot give: the backend's own words.
    QCOMPARE(visivo::openFailureText(QStringLiteral("snap_010"),
                                     QStringLiteral("The snapshot is being written (the run has not\n"
                                                    "closed it); open it again later.")),
             QStringLiteral("Could not open snap_010: The snapshot is being written (the run "
                            "has not closed it); open it again later."));
    QCOMPARE(visivo::openFailureText(QStringLiteral("run.h5"),
                                     QStringLiteral("Hyperslab 0:99 is outside axis 0 (size 64).")),
             QStringLiteral("Could not open run.h5: Hyperslab 0:99 is outside axis 0 (size 64)."));
    // The backend does not answer: what was asked, why, and the way out, in one line.
    const QString down = visivo::backendUnreachableText(QStringLiteral("open a catalogue"),
                                                        QStringLiteral("Connection refused\n(port 8765)"));
    QVERIFY(down.startsWith(QStringLiteral("Could not open a catalogue: the backend is not "
                                           "reachable (Connection refused (port 8765)).")));
    QVERIFY(down.contains(QStringLiteral("Settings")));
    QVERIFY(!down.contains(QLatin1Char('\n')));
    QVERIFY(visivo::backendUnreachableText(QStringLiteral("open x"), QString())
                    .contains(QStringLiteral("(no response)")));
    // A folder we may not search.
    const QString unreadable = visivo::unreadableOpenText(QStringLiteral("cube.fits"),
                                                         QStringLiteral("/root/x/cube.fits"));
    QVERIFY(unreadable.contains(QStringLiteral("permissions")));
    QVERIFY(!unreadable.contains(QLatin1Char('\n')));
}

void TestRecentReopen::removingAnEntryRemovesOnlyThatOne()
{
    // The same path on two backends, and an old entry of unknown backend: the
    // one clicked goes, the others stay.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = QStringLiteral("/data/cube.fits");
    RecentDataset onLab;
    onLab.id = path;
    onLab.type = QStringLiteral("cube");
    onLab.backend = QStringLiteral("lab");
    onLab.backendKnown = true;
    RecentDataset local = onLab;
    local.backend.clear();
    RecentDatasetsManager mgr(dir.path());
    mgr.record(onLab);
    mgr.record(local);
    QCOMPARE(mgr.datasets().size(), 2);
    mgr.removeEntry(local);
    QCOMPARE(mgr.datasets().size(), 1);
    QCOMPARE(mgr.datasets().first().backend, QStringLiteral("lab"));

    RecentDataset unknown;
    unknown.id = path;
    unknown.backendKnown = false;
    mgr.removeEntry(unknown);   // no such entry: nothing else goes
    QCOMPARE(mgr.datasets().size(), 1);
}
