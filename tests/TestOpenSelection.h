#pragma once
// TestOpenSelection.h
// QTest class for OpenSelection.h — what File > Open does with several files
// picked at once (issue #577). Core-only; no widget, no backend.

#include <QObject>

class TestOpenSelection : public QObject
{
    Q_OBJECT

private slots:
    void imagesGoTogether_everythingElseKeepsItsOwnWindow();
    void theOrderPickedIsKept();
    void aPathPickedTwiceCountsOnce();
    void emptyPathsAreDropped();
    void oneFileOrNone();
};
