#pragma once
// TestTypedPath.h
// QTest class for the split of a path typed in the remote file browser (issue #723).

#include <QObject>

class TestTypedPath : public QObject
{
    Q_OBJECT

private slots:
    void aFilePathIsSplitIntoItsFolderAndName();
    void aFolderPathHasNoName();
    void quotesAndBlanksAreDropped();
    void aNameAtTheRootListsTheRoot();
};
