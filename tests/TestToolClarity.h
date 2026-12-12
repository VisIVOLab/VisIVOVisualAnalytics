#pragma once
// TestToolClarity.h
// QTest class for the pure rules behind issue #863: what the Parameters tab says about
// itself, when Gaussian components may fit, and when an HI mass is offered.
// Header-only logic; no GUI link.

#include <QObject>

class TestToolClarity : public QObject
{
    Q_OBJECT

private slots:
    void theParametersTabIsMarkedOnlyWhileAToolWaitsInIt();
    void gaussianComponentsFitOnlyInsideAnAreaRegion();
    void hiMassNeedsAnHiFluxMap();
    void hiMassIsOfferedForTheUnitsAnHiMapHas();
};
