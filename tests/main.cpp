// tests/main.cpp
// Combined QTest runner for VisIVO Visual Analytics unit tests.
// Runs all test classes in sequence; returns non-zero if any test fails.
// QCoreApplication is used — no GUI, no display required.

#include "TestBackendClient.h"
#include "TestCatalogueParser.h"
#include "TestBackendRouting.h"
#include "TestImageLod.h"
#include "TestAnalysisParamStore.h"
#include "TestBackendContract.h"
#include "TestRemoteSliceCache.h"
#include "TestCubeLayerPlane.h"
#include "TestSliceDetailPlan.h"
#include "TestLinkedWindowRegistry.h"
#include "TestPaneLayout.h"
#include "TestPaneVariables.h"
#include "TestPaneFields.h"
#include "TestResultPlots.h"
#include "TestSpectrumRow.h"
#include "TestPaneDebug.h"
#include "TestWindowGeometry.h"
#include "TestSharedRows.h"
#include "TestLinkedCameraSync.h"
#include "TestSnapshotTimelineSteps.h"
#include "TestBrightnessUnitPrefs.h"
#include "TestSpectralUnitConvert.h"
#include "TestSpectralStripText.h"
#include "TestCubeRegionGeom.h"
#include "TestCubeToolGate.h"
#include "TestCatalogueToolGate.h"
#include "TestCommandGate.h"
#include "TestToolClarity.h"
#include "TestSaveFitsAs.h"
#include "TestLayerSourceChoice.h"
#include "TestFileSheetPath.h"
#include "TestFieldCardModel.h"
#include "TestFieldSelection.h"
#include "TestSimulationVolume.h"
#include "TestVolumeSeries.h"
#include "TestDisplayFixes.h"
#include "TestPlutoCartesianView.h"
#include "TestPlutoCompanions.h"
#include "TestAmrView.h"
#include "TestCubeLodGeometry.h"
#include "TestCubeLodPlan.h"
#include "TestCubeLodGate.h"
#include "TestCubeLodAssembly.h"
#include "TestCubeRenderHint.h"
#include "TestCubeLodAuto.h"
#include "TestToolResultRecord.h"
#include "TestProductOrigin.h"
#include "TestCatalogueCsv.h"
#include "TestFitsHeaderString.h"
#include "TestStokesCompanion.h"
#include "TestSpectralAxisInfer.h"
#include "TestKinematicLevelField.h"
#include "TestKinematicRings.h"
#include "TestRayVoxelPick.h"
#include "TestSedBuilder.h"
#include "TestSedPlotStyle.h"
#include "TestMolecularLineClient.h"
#include "TestLteCoRequest.h"
#include "TestPublicationFigure.h"
#include "TestAnnotationStyle.h"
#include "TestVlkbPosString.h"
#include "TestVlkbFixes.h"
#include "TestRecipeReplay.h"
#include "TestSkyOverlap.h"
#include "TestCatalogueReproject.h"
#ifdef VISIVO_TEST_ASTRO_MATCH
#include "TestAstroMatch.h"
#include "TestCubeSky.h"
#endif
#include "TestCatalogueCosmology.h"
#include "TestFitsHeaderCard.h"
#include "TestViewerModeState.h"
#include "TestLutEditorPrefs.h"
#include "TestRemoteLevels.h"
#include "TestValueText.h"
#include "TestDefaultMask.h"
#include "TestLutHistogram.h"
#include "TestLutLogFloor.h"
#include "TestDialogPlacement.h"
#include "TestPlaneRayPick.h"
#include "TestRemoteCameraPreset.h"
#include "TestCatalogueSelection.h"
#include "TestRemoteRenderQueue.h"
#include "TestRenderSessionCalls.h"
#include "TestRegionFullRes.h"
#include "TestContourSettings.h"
#include "TestContourSets.h"
#include "TestToolParams.h"
#include "TestLiveRegionSpectra.h"
#include "TestDatasetName.h"
#include "TestVbtByteOrder.h"
#include "TestCubeStatRows.h"
#include "TestDockRowLayout.h"
#include "TestRecentReopen.h"
#include "TestColourBarTicks.h"
#include "TestColourBarLayout.h"
#include "TestCameraFraming.h"
#include "TestViewportRefitGate.h"
#include "TestIsoLevels.h"
#include "TestSequentialColors.h"
#include "TestImageLayerContext.h"
#include "TestProductPaneDisplay.h"
#include "TestProbeSpectrumFetch.h"
#include "TestSkyHeaderGate.h"
#include "TestWcsAxisTicks.h"
#include "TestBoxAxisTicks.h"
#include "TestRadioDisplay.h"
#include "TestOpenJobMerge.h"
#include "TestTaskQuitDrain.h"
#include "TestQuitWatchdog.h"
#include "TestVelocityLodGeometry.h"
#include "TestSolidSplats.h"
#include "TestRaytraceViewRules.h"
#include "TestSystemQuitRedirect.h"
#include "TestSupportedFormats.h"
#include "TestTypedPath.h"
#include "TestFilePreview.h"
#include "TestMissingRoute.h"
#include "TestWorkspaceExportsView.h"
#include "TestBackendWebrtcEnv.h"
#include "TestVrLink.h"
#include "TestVrPair.h"
#include "TestVrHeadsetHub.h"
#include "TestVrSpectator.h"
#include "TestVrHeadsetApp.h"
#include "TestBackendProcessTree.h"
#include "TestClusterConnection.h"
#include "TestBusyFeedback.h"
#include "TestThresholdShare.h"
#include "TestVolumeOpacityRamp.h"
#include "TestLayerCardGeometry.h"
#include "TestLayerBlend.h"
#include "TestFieldOverlay.h"
#include "TestRegionReadout.h"
#include "TestRegionModel.h"
#include "TestRegionFillMesh.h"
#include "TestRegionFlux.h"
#include "TestRegionMeasure.h"
#include "TestBackendUrlLocality.h"
#include "TestSkavaClient.h"
#include "TestOidcLoginFailure.h"
#include "TestOidcPkce.h"
#include "TestPvPathGeometry.h"
#include "TestSliceToolRules.h"
#include "TestPvDisplay.h"
#include "TestOrbitPath.h"
#include "TestCubeAxesEdgeOn.h"
#include "TestParticleFrame.h"
#include "TestRenderExportPlan.h"
#include "TestMoviePlan.h"
#include "TestSeriesMoviePlan.h"
#include "TestMovieExporter.h"
#include "TestSimulationMovie.h"
#include "TestSnapshotMovieLive.h"
#include "TestProductRecipe.h"
#include "TestExternalMap.h"
#include "TestLinkViewsMessage.h"
#include "TestMomentRange.h"
#include "TestLineFitComponents.h"
#include "TestSessionRemoval.h"
#include "TestOverlayTreeRows.h"
#include "TestCatalogueOverlays.h"
#include "TestCatalogueColumns.h"
#include "TestMeasurementList.h"
#include "TestArrowGesture.h"
#include "TestOpenSelection.h"
#include "TestLayerSelection.h"
#include "TestLayerSwipe.h"
#include "TestImagePanels.h"
#include "TestLassoReplay.h"
#include "TestSharedSelection.h"
#include "TestSharedSelectionLink.h"
#include "TestSofiaSuggest.h"
#include "TestUpdateCheck.h"
#include "TestSourceTable.h"
#include "TestBackendTaskFollow.h"
#include "TestParticleLightReport.h"
#include "TestParticleLayers.h"
#include "TestDiagnosticsTask.h"
#include "TestAlmaArchive.h"
#include "TestParticleProfiles.h"
#include "TestSelectionStatistics.h"
#include "TestMassFunctions.h"
#include "TestRunLog.h"
#include "TestParticleSmooth.h"
#include "TestSnapshotState.h"
#include "TestParticleTableRule.h"
#include "TestPointTableDisplay.h"
#include "TestSamp.h"
#include "TestCosmologyTools.h"
#include "TestImageFitRequest.h"
#include "TestCopilotStatus.h"
#include "TestCopilotChoice.h"

#include <QCoreApplication>
#include <QTest>
#include <QThreadPool>

#include <cstdio>
#include <cstdlib>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    int status = 0;
    { TestBackendClient    t; status |= QTest::qExec(&t, argc, argv); }
    { TestCatalogueParser  t; status |= QTest::qExec(&t, argc, argv); }
    { TestBackendRouting   t; status |= QTest::qExec(&t, argc, argv); }
    { TestImageLod         t; status |= QTest::qExec(&t, argc, argv); }
    { TestAnalysisParamStore t; status |= QTest::qExec(&t, argc, argv); }
    { TestBackendContract  t; status |= QTest::qExec(&t, argc, argv); }
    { TestRemoteSliceCache t; status |= QTest::qExec(&t, argc, argv); }
    { TestSliceDetailPlan  t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeLayerPlane  t; status |= QTest::qExec(&t, argc, argv); }
    { TestLinkedWindowRegistry t; status |= QTest::qExec(&t, argc, argv); }
    { TestPaneLayout t; status |= QTest::qExec(&t, argc, argv); }
    { TestPaneVariables t; status |= QTest::qExec(&t, argc, argv); }
    { TestPaneFields t; status |= QTest::qExec(&t, argc, argv); }
    { TestSpectrumRow t; status |= QTest::qExec(&t, argc, argv); }
    { TestResultPlots t; status |= QTest::qExec(&t, argc, argv); }
    { TestPaneDebug t; status |= QTest::qExec(&t, argc, argv); }
    { TestWindowGeometry t; status |= QTest::qExec(&t, argc, argv); }
    { TestSharedRows t; status |= QTest::qExec(&t, argc, argv); }
    { TestLinkedCameraSync     t; status |= QTest::qExec(&t, argc, argv); }
    { TestSnapshotTimelineSteps t; status |= QTest::qExec(&t, argc, argv); }
    { TestSpectralUnitConvert t; status |= QTest::qExec(&t, argc, argv); }
    { TestSpectralStripText t; status |= QTest::qExec(&t, argc, argv); }
    { TestBrightnessUnitPrefs t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeRegionGeom   t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeToolGate     t; status |= QTest::qExec(&t, argc, argv); }
    { TestCatalogueToolGate t; status |= QTest::qExec(&t, argc, argv); }
    { TestCommandGate t; status |= QTest::qExec(&t, argc, argv); }
    { TestToolClarity t; status |= QTest::qExec(&t, argc, argv); }
    { TestSaveFitsAs t; status |= QTest::qExec(&t, argc, argv); }
    { TestLayerSourceChoice t; status |= QTest::qExec(&t, argc, argv); }
    { TestFileSheetPath t; status |= QTest::qExec(&t, argc, argv); }
    { TestFieldSelection   t; status |= QTest::qExec(&t, argc, argv); }
    { TestFieldCardModel   t; status |= QTest::qExec(&t, argc, argv); }
    { TestSimulationVolume t; status |= QTest::qExec(&t, argc, argv); }
    { TestVolumeSeries t; status |= QTest::qExec(&t, argc, argv); }
    { TestDisplayFixes t; status |= QTest::qExec(&t, argc, argv); }
    { TestPlutoCartesianView t; status |= QTest::qExec(&t, argc, argv); }
    { TestPlutoCompanions t; status |= QTest::qExec(&t, argc, argv); }
    { TestAmrView t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeLodGeometry  t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeLodPlan      t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeLodGate      t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeLodAssembly  t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeRenderHint   t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeLodAuto      t; status |= QTest::qExec(&t, argc, argv); }
    { TestToolResultRecord t; status |= QTest::qExec(&t, argc, argv); }
    { TestProductOrigin   t; status |= QTest::qExec(&t, argc, argv); }
    { TestCatalogueCsv    t; status |= QTest::qExec(&t, argc, argv); }
    { TestFitsHeaderString t; status |= QTest::qExec(&t, argc, argv); }
    { TestStokesCompanion t; status |= QTest::qExec(&t, argc, argv); }
    { TestSpectralAxisInfer t; status |= QTest::qExec(&t, argc, argv); }
    { TestKinematicLevelField t; status |= QTest::qExec(&t, argc, argv); }
    { TestKinematicRings t; status |= QTest::qExec(&t, argc, argv); }
    { TestRayVoxelPick     t; status |= QTest::qExec(&t, argc, argv); }
    { TestSedBuilder       t; status |= QTest::qExec(&t, argc, argv); }
    { TestSedPlotStyle     t; status |= QTest::qExec(&t, argc, argv); }
    { TestMolecularLineClient t; status |= QTest::qExec(&t, argc, argv); }
    { TestLteCoRequest t; status |= QTest::qExec(&t, argc, argv); }
    { TestPublicationFigure t; status |= QTest::qExec(&t, argc, argv); }
    { TestAnnotationStyle  t; status |= QTest::qExec(&t, argc, argv); }
    { TestVlkbPosString    t; status |= QTest::qExec(&t, argc, argv); }
    { TestVlkbFixes        t; status |= QTest::qExec(&t, argc, argv); }
    { TestRecipeReplay     t; status |= QTest::qExec(&t, argc, argv); }
    { TestSkyOverlap       t; status |= QTest::qExec(&t, argc, argv); }
    { TestCatalogueReproject t; status |= QTest::qExec(&t, argc, argv); }
#ifdef VISIVO_TEST_ASTRO_MATCH
    { TestAstroMatch       t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeSky          t; status |= QTest::qExec(&t, argc, argv); }
#endif
    { TestCatalogueCosmology       t; status |= QTest::qExec(&t, argc, argv); }
    { TestFitsHeaderCard   t; status |= QTest::qExec(&t, argc, argv); }
    { TestViewerModeState  t; status |= QTest::qExec(&t, argc, argv); }
    { TestLutEditorPrefs   t; status |= QTest::qExec(&t, argc, argv); }
    { TestRemoteLevels     t; status |= QTest::qExec(&t, argc, argv); }
    { TestValueText        t; status |= QTest::qExec(&t, argc, argv); }
    { TestDefaultMask      t; status |= QTest::qExec(&t, argc, argv); }
    { TestLutHistogram     t; status |= QTest::qExec(&t, argc, argv); }
    { TestLutLogFloor      t; status |= QTest::qExec(&t, argc, argv); }
    { TestDialogPlacement  t; status |= QTest::qExec(&t, argc, argv); }
    { TestRemoteCameraPreset t; status |= QTest::qExec(&t, argc, argv); }
    { TestPlaneRayPick     t; status |= QTest::qExec(&t, argc, argv); }
    { TestCatalogueSelection t; status |= QTest::qExec(&t, argc, argv); }
    { TestRemoteRenderQueue t; status |= QTest::qExec(&t, argc, argv); }
    { TestRenderSessionCalls t; status |= QTest::qExec(&t, argc, argv); }
    { TestRegionFullRes    t; status |= QTest::qExec(&t, argc, argv); }
    { TestContourSettings  t; status |= QTest::qExec(&t, argc, argv); }
    { TestContourSets      t; status |= QTest::qExec(&t, argc, argv); }
    { TestToolParams       t; status |= QTest::qExec(&t, argc, argv); }
    { TestLiveRegionSpectra t; status |= QTest::qExec(&t, argc, argv); }
    { TestDatasetName      t; status |= QTest::qExec(&t, argc, argv); }
    { TestVbtByteOrder     t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeStatRows     t; status |= QTest::qExec(&t, argc, argv); }
    { TestDockRowLayout    t; status |= QTest::qExec(&t, argc, argv); }
    { TestRecentReopen     t; status |= QTest::qExec(&t, argc, argv); }
    { TestThresholdShare   t; status |= QTest::qExec(&t, argc, argv); }
    { TestVolumeOpacityRamp t; status |= QTest::qExec(&t, argc, argv); }
    { TestColourBarTicks   t; status |= QTest::qExec(&t, argc, argv); }
    { TestColourBarLayout  t; status |= QTest::qExec(&t, argc, argv); }
    { TestCameraFraming    t; status |= QTest::qExec(&t, argc, argv); }
    { TestViewportRefitGate t; status |= QTest::qExec(&t, argc, argv); }
    { TestIsoLevels        t; status |= QTest::qExec(&t, argc, argv); }
    { TestSequentialColors t; status |= QTest::qExec(&t, argc, argv); }
    { TestImageLayerContext t; status |= QTest::qExec(&t, argc, argv); }
    { TestProductPaneDisplay t; status |= QTest::qExec(&t, argc, argv); }
    { TestProbeSpectrumFetch t; status |= QTest::qExec(&t, argc, argv); }
    { TestSkyHeaderGate    t; status |= QTest::qExec(&t, argc, argv); }
    { TestWcsAxisTicks     t; status |= QTest::qExec(&t, argc, argv); }
    { TestBoxAxisTicks     t; status |= QTest::qExec(&t, argc, argv); }
    { TestRadioDisplay     t; status |= QTest::qExec(&t, argc, argv); }
    { TestOpenJobMerge     t; status |= QTest::qExec(&t, argc, argv); }
    { TestTaskQuitDrain    t; status |= QTest::qExec(&t, argc, argv); }
    { TestQuitWatchdog     t; status |= QTest::qExec(&t, argc, argv); }
    { TestSystemQuitRedirect t; status |= QTest::qExec(&t, argc, argv); }
    { TestSupportedFormats t; status |= QTest::qExec(&t, argc, argv); }
    { TestTypedPath t; status |= QTest::qExec(&t, argc, argv); }
    { TestFilePreview      t; status |= QTest::qExec(&t, argc, argv); }
    { TestMissingRoute     t; status |= QTest::qExec(&t, argc, argv); }
    { TestWorkspaceExportsView t; status |= QTest::qExec(&t, argc, argv); }
    { TestBackendWebrtcEnv t; status |= QTest::qExec(&t, argc, argv); }
    { TestVrLink           t; status |= QTest::qExec(&t, argc, argv); }
    { TestVrPair           t; status |= QTest::qExec(&t, argc, argv); }
    { TestVrHeadsetHub     t; status |= QTest::qExec(&t, argc, argv); }
    { TestVrSpectator      t; status |= QTest::qExec(&t, argc, argv); }
    { TestVrHeadsetApp     t; status |= QTest::qExec(&t, argc, argv); }
    { TestBackendProcessTree t; status |= QTest::qExec(&t, argc, argv); }
    { TestClusterConnection t; status |= QTest::qExec(&t, argc, argv); }
    { TestBusyFeedback     t; status |= QTest::qExec(&t, argc, argv); }
    { TestLayerCardGeometry t; status |= QTest::qExec(&t, argc, argv); }
    { TestLayerBlend       t; status |= QTest::qExec(&t, argc, argv); }
    { TestFieldOverlay     t; status |= QTest::qExec(&t, argc, argv); }
    { TestRegionReadout    t; status |= QTest::qExec(&t, argc, argv); }
    { TestRegionModel      t; status |= QTest::qExec(&t, argc, argv); }
    { TestRegionFillMesh   t; status |= QTest::qExec(&t, argc, argv); }
    { TestRegionFlux       t; status |= QTest::qExec(&t, argc, argv); }
    { TestRegionMeasure    t; status |= QTest::qExec(&t, argc, argv); }
    { TestBackendUrlLocality t; status |= QTest::qExec(&t, argc, argv); }
    { TestSkavaClient      t; status |= QTest::qExec(&t, argc, argv); }
    { TestOidcPkce         t; status |= QTest::qExec(&t, argc, argv); }
    { TestOidcLoginFailure t; status |= QTest::qExec(&t, argc, argv); }
    { TestPvPathGeometry   t; status |= QTest::qExec(&t, argc, argv); }
    { TestSliceToolRules   t; status |= QTest::qExec(&t, argc, argv); }
    { TestPvDisplay        t; status |= QTest::qExec(&t, argc, argv); }
    { TestOrbitPath        t; status |= QTest::qExec(&t, argc, argv); }
    { TestCubeAxesEdgeOn   t; status |= QTest::qExec(&t, argc, argv); }
    { TestParticleFrame    t; status |= QTest::qExec(&t, argc, argv); }
    { TestProductRecipe    t; status |= QTest::qExec(&t, argc, argv); }
    { TestExternalMap      t; status |= QTest::qExec(&t, argc, argv); }
    { TestLinkViewsMessage t; status |= QTest::qExec(&t, argc, argv); }
    { TestMomentRange      t; status |= QTest::qExec(&t, argc, argv); }
    { TestLineFitComponents t; status |= QTest::qExec(&t, argc, argv); }
    { TestSessionRemoval   t; status |= QTest::qExec(&t, argc, argv); }
    { TestOverlayTreeRows  t; status |= QTest::qExec(&t, argc, argv); }
    { TestCatalogueOverlays t; status |= QTest::qExec(&t, argc, argv); }
    { TestCatalogueColumns t; status |= QTest::qExec(&t, argc, argv); }
    { TestMeasurementList  t; status |= QTest::qExec(&t, argc, argv); }
    { TestArrowGesture  t; status |= QTest::qExec(&t, argc, argv); }
    { TestOpenSelection    t; status |= QTest::qExec(&t, argc, argv); }
    { TestLayerSelection   t; status |= QTest::qExec(&t, argc, argv); }
    { TestLayerSwipe       t; status |= QTest::qExec(&t, argc, argv); }
    { TestImagePanels      t; status |= QTest::qExec(&t, argc, argv); }
    { TestLassoReplay      t; status |= QTest::qExec(&t, argc, argv); }
    { TestSharedSelection  t; status |= QTest::qExec(&t, argc, argv); }
    { TestSharedSelectionLink t; status |= QTest::qExec(&t, argc, argv); }
    { TestSofiaSuggest     t; status |= QTest::qExec(&t, argc, argv); }
    { TestUpdateCheck      t; status |= QTest::qExec(&t, argc, argv); }
    { TestSourceTable      t; status |= QTest::qExec(&t, argc, argv); }
    { TestBackendTaskFollow t; status |= QTest::qExec(&t, argc, argv); }
    { TestParticleLightReport t; status |= QTest::qExec(&t, argc, argv); }
    { TestParticleLayers t; status |= QTest::qExec(&t, argc, argv); }
    { TestDiagnosticsTask t; status |= QTest::qExec(&t, argc, argv); }
    { TestParticleProfiles t; status |= QTest::qExec(&t, argc, argv); }
    { TestSelectionStatistics t; status |= QTest::qExec(&t, argc, argv); }
    { TestAlmaArchive t; status |= QTest::qExec(&t, argc, argv); }
    { TestMassFunctions t; status |= QTest::qExec(&t, argc, argv); }
    { TestRunLog t; status |= QTest::qExec(&t, argc, argv); }
    { TestParticleSmooth t; status |= QTest::qExec(&t, argc, argv); }
    { TestSnapshotState t; status |= QTest::qExec(&t, argc, argv); }
    { TestParticleTableRule t; status |= QTest::qExec(&t, argc, argv); }
    { TestPointTableDisplay t; status |= QTest::qExec(&t, argc, argv); }
    { TestSamp             t; status |= QTest::qExec(&t, argc, argv); }
    { TestCosmologyTools   t; status |= QTest::qExec(&t, argc, argv); }
    { TestImageFitRequest  t; status |= QTest::qExec(&t, argc, argv); }
    { TestCopilotStatus    t; status |= QTest::qExec(&t, argc, argv); }
    { TestCopilotChoice    t; status |= QTest::qExec(&t, argc, argv); }
    { TestVelocityLodGeometry t; status |= QTest::qExec(&t, argc, argv); }
    { TestSolidSplats      t; status |= QTest::qExec(&t, argc, argv); }
    { TestRenderExportPlan t; status |= QTest::qExec(&t, argc, argv); }
    { TestMoviePlan t; status |= QTest::qExec(&t, argc, argv); }
    { TestSeriesMoviePlan t; status |= QTest::qExec(&t, argc, argv); }
    { TestMovieExporter t; status |= QTest::qExec(&t, argc, argv); }
    { TestSimulationMovie t; status |= QTest::qExec(&t, argc, argv); }
    { TestSnapshotMovieLive t; status |= QTest::qExec(&t, argc, argv); }
    { TestRaytraceViewRules t; status |= QTest::qExec(&t, argc, argv); }
    // The global pool is joined when the process exits, so a worker still inside a request to a
    // mock that never answers keeps a finished run alive for the length of that request's
    // timeout (a run was seen to sit here after its last suite). Wait a bounded time, name the
    // cause and leave, instead of hanging silently.
    if (!QThreadPool::globalInstance()->waitForDone(20000)) {
        std::fprintf(stderr, "FAIL: a QtConcurrent worker is still running after the last suite; "
                             "some test started work it does not wait for\n");
        std::fflush(stdout);
        std::fflush(stderr);
        std::_Exit(status ? status : 1);
    }
    return status;
}
