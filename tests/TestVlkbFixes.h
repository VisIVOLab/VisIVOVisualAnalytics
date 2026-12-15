#pragma once
// TestVlkbFixes.h
// QTest class for issue #857: the order in which the cutouts of one VLKB
// inventory become layers, the sky position of a filament, and the archive's
// "no value" markers in a 3-D catalogue. Header-only logic; no GUI, no network.

#include <QObject>

class TestVlkbFixes : public QObject
{
    Q_OBJECT

private slots:
    // ── Download & Open: every cutout becomes a layer, in selection order ───
    void completionsInSelectionOrderAreReleasedAtOnce();
    void completionsInAnyOrderComeOutInSelectionOrder();
    void aLateFirstCutoutReleasesTheOnesThatWaited();
    void theOrderOutlivesTheInventoryThatMadeIt();
    void aFailedCutoutDoesNotHoldTheOthersBack();
    void everyRequestEndsAsALayerOrAFailure();
    void aSlotSettledTwiceOrNeverIssuedIsIgnored();
    void aNewBatchAfterAnOldOneStartsAtOnce();
    // The window's busy test must outlast the future (the root cause).
    void aWatcherStopsRunningBeforeItsFinishedSlotRuns();

    // ── Filaments: a sky position from the outline ─────────────────────────
    void aFilamentCentroidAndLength();
    void aFilamentAcrossLongitudeZeroIsNotOnTheFarSideOfTheSky();
    void anEmptyOrDegenerateOutlineHasNoPosition();

    // ── 3-D catalogue: -9999 and "missing" are no values ───────────────────
    void theArchivesNoValueMarkersAreMissing();
    void missingValuesAreNeverNumbers();
    void aMissingCoordinateSkipsTheRow();
    void aTableOfXyzHasNoSkyPosition();
    void aSkyTableKeepsItsPosition();

    // ── 3-D catalogue: a Galactic (l/b) table, the VLKB's band-merged view ──
    void aGalacticTableIsReadInItsOwnFrame();
    void aGalacticTableNamesASourceByItsDesignation();
    void theRowsLeftOutAreCountedWithTheirReason();
};
