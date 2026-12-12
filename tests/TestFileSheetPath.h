#pragma once
// TestFileSheetPath.h
// QTest class for FileSheetPath.h: the extension a save panel gives twice and the folder a
// picker opens in (issue #877). Header-only pure logic; no GUI link.

#include <QObject>

class TestFileSheetPath : public QObject
{
    Q_OBJECT

private slots:
    void filterExtensionsAreTheNamedOnes();
    void anExtensionTypedAndAddedAgainLosesOneCopy();
    void aNameWithTheExtensionOnceIsKept();
    void theDefaultSuffixCountsToo();
    void aKindOfFileHasOneKey();
    void aBareNameStartsInTheLastFolderThenTheDataThenDocuments();
    void aNameWithAFolderIsLeftAlone();
    void theShortenedNameCanBeAFileThatExists();
};
