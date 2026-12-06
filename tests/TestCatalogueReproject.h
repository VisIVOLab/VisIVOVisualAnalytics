#pragma once
// TestCatalogueReproject.h
// QTest class for moving a cube's catalogue overlay from the linear plane to
// the file's projection once its header arrives (CatalogueReproject.h, issue
// #741): placed sources move with their markers, rejected ones leave the view
// with no NaN left for a camera or a pick to use.

#include <QObject>

class TestCatalogueReproject : public QObject
{
    Q_OBJECT

private slots:
    void placedSourcesMoveWithTheirMarkers();
    void aRejectedSourceLeavesTheViewButKeepsItsRow();
    void aRejectedSourceCannotBeCentredOn();
};
