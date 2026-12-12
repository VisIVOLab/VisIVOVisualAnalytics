// test_file_sheet_path.cpp
// See TestFileSheetPath.h.

#include "TestFileSheetPath.h"

#include "FileSheetPath.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace visivo::filesheet;

namespace {
const QString kFits = QStringLiteral("FITS (*.fits *.fit *.fts);;All files (*)");
}

void TestFileSheetPath::filterExtensionsAreTheNamedOnes()
{
    QCOMPARE(filterExtensions(kFits), (QStringList{ "fits", "fit", "fts" }));
    QCOMPARE(filterExtensions(QStringLiteral("JSON (*.JSON)")), QStringList{ "json" });
    QVERIFY(filterExtensions(QStringLiteral("All files (*)")).isEmpty());
    QVERIFY(filterExtensions(QString()).isEmpty());
}

void TestFileSheetPath::anExtensionTypedAndAddedAgainLosesOneCopy()
{
    QCOMPARE(withoutDoubledExtension(QStringLiteral("/d/ov.fits.fits"), kFits),
             QStringLiteral("/d/ov.fits"));
    QCOMPARE(withoutDoubledExtension(QStringLiteral("/d/rec1.json.json"),
                                     QStringLiteral("JSON (*.json)")),
             QStringLiteral("/d/rec1.json"));
    // Case does not matter, and the copy that stays is the user's.
    QCOMPARE(withoutDoubledExtension(QStringLiteral("/d/OV.FITS.fits"), kFits),
             QStringLiteral("/d/OV.FITS"));
}

void TestFileSheetPath::aNameWithTheExtensionOnceIsKept()
{
    QCOMPARE(withoutDoubledExtension(QStringLiteral("/d/ov.fits"), kFits),
             QStringLiteral("/d/ov.fits"));
    QCOMPARE(withoutDoubledExtension(QStringLiteral("/d/ov"), kFits), QStringLiteral("/d/ov"));
    // Two different extensions are not a copy of each other.
    QCOMPARE(withoutDoubledExtension(QStringLiteral("/d/ov.fit.fits"), kFits),
             QStringLiteral("/d/ov.fit.fits"));
    // A folder that happens to end in the extension is not the file name.
    QCOMPARE(withoutDoubledExtension(QStringLiteral("/d.fits/ov.fits"), kFits),
             QStringLiteral("/d.fits/ov.fits"));
}

void TestFileSheetPath::theDefaultSuffixCountsToo()
{
    const QString all = QStringLiteral("All files (*)");
    QCOMPARE(withoutDoubledExtension(QStringLiteral("a.csv.csv"), all, QStringLiteral("csv")),
             QStringLiteral("a.csv"));
    QCOMPARE(withoutDoubledExtension(QStringLiteral("a.csv.csv"), all, QStringLiteral(".csv")),
             QStringLiteral("a.csv"));
    QCOMPARE(withoutDoubledExtension(QStringLiteral("a.csv.csv"), all), QStringLiteral("a.csv.csv"));
}

void TestFileSheetPath::aKindOfFileHasOneKey()
{
    QCOMPARE(folderKey(kFits), QStringLiteral("fits"));
    QCOMPARE(folderKey(QStringLiteral("VisIVO recipes (*.json);;All files (*)")),
             QStringLiteral("json"));
    QCOMPARE(folderKey(QString()), QStringLiteral("any"));
}

void TestFileSheetPath::aBareNameStartsInTheLastFolderThenTheDataThenDocuments()
{
    QTemporaryDir last, data, docs;
    QVERIFY(last.isValid() && data.isValid() && docs.isValid());
    const QString name = QStringLiteral("g_a.fits");
    QCOMPARE(startingPath(name, last.path(), data.path(), docs.path()),
             QDir(last.path()).filePath(name));
    // A folder that is gone is skipped.
    QCOMPARE(startingPath(name, QStringLiteral("/no/such/folder"), data.path(), docs.path()),
             QDir(data.path()).filePath(name));
    QCOMPARE(startingPath(name, QString(), QString(), docs.path()), QDir(docs.path()).filePath(name));
    // No file name: the folder itself.
    QCOMPARE(startingPath(QString(), last.path(), data.path(), docs.path()), last.path());
}

void TestFileSheetPath::aNameWithAFolderIsLeftAlone()
{
    QTemporaryDir last;
    QVERIFY(last.isValid());
    QCOMPARE(startingPath(QStringLiteral("/chosen/by/caller/x.fits"), last.path(), QString(),
                          QString()),
             QStringLiteral("/chosen/by/caller/x.fits"));
    QCOMPARE(startingPath(QStringLiteral("sub/x.fits"), last.path(), QString(), QString()),
             QStringLiteral("sub/x.fits"));
}

void TestFileSheetPath::theShortenedNameCanBeAFileThatExists()
{
    // What the picker asks "Replace it?" about: the panel confirmed ov.fits.fits (absent), but
    // the name that will be written is ov.fits, which is there.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString existing = QDir(dir.path()).filePath(QStringLiteral("ov.fits"));
    QFile f(existing);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.close();
    const QString chosen = existing + QStringLiteral(".fits");
    const QString fixed = withoutDoubledExtension(chosen, kFits);
    QCOMPARE(fixed, existing);
    QVERIFY(fixed != chosen);
    QVERIFY(QFileInfo::exists(fixed));
    QVERIFY(!QFileInfo::exists(chosen));
}
