#pragma once
// TestLayerSourceChoice.h
// QTest class for LayerSourceChoice.h: what Smooth / Regrid and the Publication Figure
// say about the layer they act on (issue #892). Header-only pure logic; no GUI link.

#include <QObject>

class TestLayerSourceChoice : public QObject
{
    Q_OBJECT

private slots:
    void theResultIsNamedAfterWhatWasDone();
    void anExtensionIsNotPartOfTheName();
    void geometryComesFromTheHeader();
    void theFigureOffersLayersWithAFileAndTheBlend();
    void theFigureStartsOnTheSelectedLayerOrTheBlend();
    void aFigureRowFindsItsImageByFileNotByName();
};
