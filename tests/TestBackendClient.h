#pragma once
// TestBackendClient.h
// QTest class for BackendClient static JSON-parsing methods.
// No network connection required: all tests pass hardcoded QJsonObjects.

#include <QObject>

class TestBackendClient : public QObject
{
    Q_OBJECT

private slots:
    void localBackendUrl_onlyTheConfiguredPortIsLocal();
    void explicitTokenKeptForAnotherLocalhostPort();
    void noLocalBackend_aTunnelKeepsItsToken();
    void readTokenFile_envBeatsFileAndBlankEnvFallsThrough();
    void readTokenFile_cachedUntilTheFileChanges();
    void readTokenFile_renameAndUnreadableFile();
    void parseKinematicFit_readsFitsAndNullsAsNaN();
    void parseKinematicFit_rejectsMapsOfTheWrongSize();
    // PV tool (#520): the spectral range in the request, the width in arcsec,
    // the vertex offsets and the channels covered in the result.
    void pvRange_addsOnlyTheBoundsThatAreSet();
    void pvResult_readsWidthVertexOffsetsAndChannels();
    // Diagnostics "Operation" column — derived from the request path.
    void operationTag_stripsVersionAndTransportSuffix();
    void operationTag_keepsTwoSegments();
    void operationTag_dropsIdsAndOddSegments();
    void operationTag_edgeCases();

    // ── parseMomentResultObject ───────────────────────────────────────────────
    void parseMoment_happyPath();
    void parseMoment_errorResponse();
    void parseMoment_missingFields_defaults();
    void parseMoment_wcsStatusDefaultsToOk();
    void parseMoment_wcsSanitized();

    // ── parsePvResultObject ───────────────────────────────────────────────────
    void parsePv_happyPath();
    void parsePv_errorResponse();
    void parsePv_widthPixelsDefault();
    void parsePv_beamFields();

    // ── parseNoiseResultObject ────────────────────────────────────────────────
    void parseNoise_happyPath();
    void parseNoise_madSigmaArrays();
    void parseNoise_emptyArrays();
    void parseNoise_errorResponse();
    void parseNoise_missingRegion_defaultsToZero();
    void parseNoise_blankFractionParsed();
    void parseNoise_blankFractionMissing_defaultsToZero();

    // ── Workspace Exports parsers ─────────────────────────────────────────────
    void parseSaveSubregion_happyPath();
    void parseSaveSubregion_errorResponse();
    void parseSaveMomentFits_happyPath();
    void parseSaveMomentFits_missingBunit_defaultsToEmpty();
    void parseExportsList_happyPath();
    void parseExportsList_empty();
    void parseExportsList_errorResponse();
    void parseExportsDelete_happyPath();
    void parseExportsDelete_missingFile();

    // ── parseImageTileObject ──────────────────────────────────────────────
    void parseImageTile_happyPath();
    void parseImageTile_errorResponse();
    void parseImageTile_missingFields_defaults();

    // ── Copilot status / config: why the copilot is off ──────────────────────
    void parseAssistantStatus_readsProblem();
    void parseAssistantStatus_olderBackendHasNoProblem();
    void parseAssistantStatus_rejectsABodyWithoutProvider();
    void parseAssistantConfig_readsProblem();
    void parseAssistantConfig_olderBackendHasNoProblem();

    // ── A particle snapshot's components (issue #31) ──────────────────────────
    void parseParticleComponents_readsNameAndPath();
    void parsePointSeries_readsNumberedSnapshots();
    void parsePointSeries_rejectsMalformedPositions();
    void parsePointSeries_readsWhichOutputsOpen();

    // ── Cross-match when the catalogue service is down (issue #858) ───────────
    void crossmatchOutage_showsTheBackendsDetail();
    void crossmatchError_withoutJsonKeepsTheTransportText();

    // ── A cube plane as the 2-D layer a cube added to an image window is (#875) ─
    void cubePlane_wholePlaneIsNotAPreview();
    void cubePlane_stridedPlaneKeepsTheFullSize();
    void cubePlane_carriesAnError();

    // ── The axes a cube drops, from the open answer (#875) ────────────────────
    void imageRefusal_showsTheBackendsReason();
    void extraAxes_areParsedAndNamed();
    void extraAxes_aStokesAxisOfSeveralPlanesIsTheFilesOwn();

    // ── The line-width task's answer, as the binary route's frames (#1011) ────
    void linewidthTask_resultBecomesTheBinaryRoutesFramesAndNotes();
    void linewidthTask_refusesAnIncompleteMapAndCarriesTheError();
};
