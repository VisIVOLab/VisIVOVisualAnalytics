// test_pointer_tool_group.cpp
// The QActionGroup behaviour the image and cube windows rely on for their pointer tools
// (#947): arming one unchecks the one before, the armed one toggles off, and
// ToolRowText::releasePanelTool switches off a panel tool only. The windows' own wiring is not
// built here (it needs VTK and a backend); that is checked in the real app. These need real
// QActions, so they run with a GUI application, not in VisIVOTests (QCoreApplication only).

#include "ElidedLabel.h"
#include "ToolRowText.h"
#include "ViewerModeState.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QFile>
#include <QImage>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>
#include <QTest>

#include <algorithm>
#include <memory>
#include <vector>

using namespace Qt::StringLiterals;

class TestPointerToolGroup : public QObject
{
    Q_OBJECT
private slots:
    void armingOnePointerToolReleasesTheOneBefore()
    {
        // Probe, a region shape, the VLKB pick and the rest are one group: arming B leaves
        // only B on, and A's toggled(false) runs first, so its teardown precedes B's setup.
        QObject owner;
        QAction probe(&owner), box(&owner), vlkb(&owner);
        QActionGroup *group = visivo::makePointerGroup(&owner, { &probe, &box });
        visivo::addToPointerGroup(group, &vlkb);
        QVERIFY(probe.isCheckable() && box.isCheckable() && vlkb.isCheckable());

        QStringList order;
        QObject::connect(&probe, &QAction::toggled, &owner,
                         [&order](bool on) { order << (on ? u"probe on"_s : u"probe off"_s); });
        QObject::connect(&vlkb, &QAction::toggled, &owner,
                         [&order](bool on) { order << (on ? u"vlkb on"_s : u"vlkb off"_s); });

        probe.setChecked(true);
        vlkb.setChecked(true);
        QVERIFY(!probe.isChecked());
        QVERIFY(vlkb.isChecked());
        QCOMPARE(order, (QStringList{ u"probe on"_s, u"probe off"_s, u"vlkb on"_s }));

        box.setChecked(true);
        QVERIFY(!vlkb.isChecked());
        QVERIFY(box.isChecked());
        QCOMPARE(group->checkedAction(), &box);
    }

    void clickingTheArmedPointerToolLeavesNoneArmed()
    {
        QObject owner;
        QAction ruler(&owner), angle(&owner);
        QActionGroup *group = visivo::makePointerGroup(&owner, { &ruler, &angle });
        ruler.trigger();
        QVERIFY(ruler.isChecked());
        ruler.trigger();   // the same button again turns the tool off
        QVERIFY(!ruler.isChecked());
        QVERIFY(!group->checkedAction());
    }

    void theCubeListHoldsEveryPointerTool()
    {
        // The window builds its group from visivo::kCubePointerTools, so this list is what the
        // cube arms one at a time: the lasso and the 3-D pick must stay in it (#968).
        using visivo::CubePointerTool;
        const auto &tools = visivo::kCubePointerTools;
        QCOMPARE(int(tools.size()), 9);
        for (const CubePointerTool must : { CubePointerTool::KinematicLasso,
                                            CubePointerTool::Pick3dSpectrum,
                                            CubePointerTool::ExtractSpectrum,
                                            CubePointerTool::PvPath,
                                            CubePointerTool::PolylineRegion })
            QVERIFY(std::find(tools.begin(), tools.end(), must) != tools.end());
        for (std::size_t i = 0; i < tools.size(); ++i)
            for (std::size_t j = i + 1; j < tools.size(); ++j)
                QVERIFY(tools[i] != tools[j]);   // a tool twice would hide another's absence
    }

    void aGroupOverTheCubeListKeepsOneToolArmedWhateverTheOrder()
    {
        // Qt's group semantics over as many actions as the cube's list has: whichever is armed,
        // arming any other leaves exactly that one on.
        QObject owner;
        std::vector<std::unique_ptr<QAction>> actions;
        QActionGroup *group = visivo::makePointerGroup(&owner);
        for (std::size_t i = 0; i < visivo::kCubePointerTools.size(); ++i) {
            actions.push_back(std::make_unique<QAction>());
            visivo::addToPointerGroup(group, actions.back().get());
        }
        for (auto &first : actions)
            for (auto &second : actions) {
                first->setChecked(true);
                second->setChecked(true);
                int on = 0;
                for (const auto &a : actions)
                    on += a->isChecked() ? 1 : 0;
                QCOMPARE(on, 1);
                QVERIFY(second->isChecked());
                second->setChecked(false);
                QVERIFY(!group->checkedAction());
            }
    }

    void aToolArmingIsPrecededByTheChangedSignalOfItsButton()
    {
        // The refine mode of the lasso ends from the peers' changed(), which Qt emits before
        // toggled(): so it runs before the arming tool's own handler and cannot overwrite what
        // that sets (the PV's interactor style, the probe's cursor).
        QObject owner;
        QAction probe(&owner);
        QActionGroup *group = visivo::makePointerGroup(&owner, { &probe });
        Q_UNUSED(group);
        QStringList order;
        QObject::connect(&probe, &QAction::toggled, &owner,
                         [&order](bool on) { if (on) order << u"tool armed"_s; });   // first
        QObject::connect(&probe, &QAction::changed, &owner,
                         [&order, &probe]() { if (probe.isChecked()) order << u"refine ends"_s; });
        probe.setChecked(true);
        QCOMPARE(order, (QStringList{ u"refine ends"_s, u"tool armed"_s }));
    }

    void aToolSwitchedOffByAnotherSeesItsSuccessor()
    {
        // The lasso suspends (keeps its selection) when a tool took the pointer, and closes
        // when the user switched it off: it tells them apart from its own toggled(false).
        QObject owner;
        QAction lasso(&owner), probe(&owner), pick3d(&owner);
        QActionGroup *group = visivo::makePointerGroup(&owner, { &lasso, &probe, &pick3d });
        QList<bool> displaced;
        QObject::connect(&lasso, &QAction::toggled, &owner, [&](bool on) {
            if (!on)
                displaced << visivo::pointerToolDisplacedBy(group, &lasso);
        });

        lasso.setChecked(true);
        probe.setChecked(true);   // another tool arms: the lasso is displaced
        lasso.setChecked(true);
        lasso.setChecked(false);  // the user turns it off, nothing else is on
        lasso.setChecked(true);
        pick3d.setChecked(true);
        QCOMPARE(displaced, (QList<bool>{ true, false, true }));
        QVERIFY(!visivo::pointerToolDisplacedBy(nullptr, &lasso));
    }

    void aPanelToolIsReleasedOnceItHasRun()
    {
        // A one-shot tool is lit only while its block is open: after the run it goes off.
        QAction power(u"Angular Power Spectrum"_s);
        power.setCheckable(true);
        ToolRowText::markPanelTool(&power);
        power.setChecked(true);
        QVERIFY(ToolRowText::releasePanelTool(&power));
        QVERIFY(!power.isChecked());
        QVERIFY(!ToolRowText::releasePanelTool(&power));   // already off: nothing to do
        QVERIFY(!ToolRowText::releasePanelTool(nullptr));

        // A real setting or mode (no panel-tool mark) is never switched off by this.
        QAction live(u"Live Region Spectrum"_s);
        live.setCheckable(true);
        live.setChecked(true);
        QVERIFY(!ToolRowText::releasePanelTool(&live));
        QVERIFY(live.isChecked());
    }

    void releasingAPanelToolDropsOnlyItsOwnClaimInAStandInStack()
    {
        // A stand-in for the Inspector stack (the real one needs the chrome). Several tools can
        // be on at once (a contour layer and a moment, say), each with its
        // block on the Inspector's stack. A moment that has run goes off through its own
        // toggled(false), which releases ITS claim and nobody else's (#969).
        QAction moment(u"Compute Moment"_s), contours(u"Show Contours"_s);
        QStringList claims;
        for (QAction *a : { &moment, &contours }) {
            a->setCheckable(true);
            ToolRowText::markPanelTool(a);
        }
        QObject::connect(&moment, &QAction::toggled, [&](bool on) {
            if (on)
                claims << u"Moment Maps"_s;
            else
                claims.removeAll(u"Moment Maps"_s);
        });
        QObject::connect(&contours, &QAction::toggled, [&](bool on) {
            if (on)
                claims << u"Contours"_s;
            else
                claims.removeAll(u"Contours"_s);
        });
        contours.setChecked(true);
        moment.setChecked(true);
        QCOMPARE(claims, (QStringList{ u"Contours"_s, u"Moment Maps"_s }));

        QVERIFY(ToolRowText::releasePanelTool(&moment));   // it has run
        QCOMPARE(claims, (QStringList{ u"Contours"_s }));
        QVERIFY(contours.isChecked());
        QVERIFY(!ToolRowText::releasePanelTool(&moment));   // a second completion is harmless

        // Switched on again, it is lit again until its next run.
        moment.setChecked(true);
        QVERIFY(moment.isChecked());
        QVERIFY(ToolRowText::releasePanelTool(&moment));
    }

    void aRunReleasesItsToolOnlyFromTheBlockStillOnScreen()
    {
        // 0 is "no block": a headless run (copilot, recipe) started from none, and a tool that
        // is off now has none live. A run that began in an older session of the tool (it was
        // switched off and on while the run went on) must not close the block opened since.
        QVERIFY(ToolRowText::runReleasesTool(3, 3));
        QVERIFY(!ToolRowText::runReleasesTool(0, 3));   // headless
        QVERIFY(!ToolRowText::runReleasesTool(3, 0));   // the tool was switched off
        QVERIFY(!ToolRowText::runReleasesTool(3, 4));   // off and on again: a new block
        QVERIFY(!ToolRowText::runReleasesTool(0, 0));
    }

    void theRoleDecidesWhatClosesOnSuccess()
    {
        using R = ToolRowText::ToolRole;
        QVERIFY(ToolRowText::closesOnSuccess(R::Compute));
        QVERIFY(ToolRowText::closesOnSuccess(R::Gesture));
        QVERIFY(!ToolRowText::closesOnSuccess(R::Pointer));
        QVERIFY(!ToolRowText::closesOnSuccess(R::Mode));
        QVERIFY(!ToolRowText::closesOnSuccess(R::Command));

        // An action that declares nothing never closes by itself.
        QAction plain(u"Plain"_s);
        QCOMPARE(ToolRowText::roleOf(&plain), R::Command);

        // A panel tool is a Compute tool unless its table says otherwise (HI Mass is a setting).
        QAction hi(u"HI Mass"_s), noise(u"Estimate Noise"_s);
        for (QAction *a : { &hi, &noise }) {
            a->setCheckable(true);
            ToolRowText::markPanelTool(a);
            a->setChecked(true);
        }
        QCOMPARE(ToolRowText::roleOf(&noise), R::Compute);
        ToolRowText::setRole(&hi, R::Mode);
        QVERIFY(!ToolRowText::releasePanelTool(&hi));
        QVERIFY(hi.isChecked());
        QVERIFY(ToolRowText::releasePanelTool(&noise));

        // The path tool is not a panel tool, and still goes off when its gesture is done.
        QAction pv(u"Extract PV Diagram"_s);
        pv.setCheckable(true);
        ToolRowText::setRole(&pv, R::Gesture);
        pv.setChecked(true);
        QVERIFY(ToolRowText::releasePanelTool(&pv));
        QVERIFY(!pv.isChecked());

        // A region shape stays armed: nothing releases it.
        QAction box(u"Box Region"_s);
        box.setCheckable(true);
        ToolRowText::setRole(&box, R::Pointer);
        box.setChecked(true);
        QVERIFY(!ToolRowText::releasePanelTool(&box));
        QVERIFY(box.isChecked());
    }

    void oneComputeToolAtATimeAndNothingReappearsAfterItsRun()
    {
        // #1029. Stack Cubes opened and not run, then a power spectrum run: the Parameters tab
        // used to show the Stack Cubes block again once the power spectrum had released its own.
        // Here a QStringList stands for the ToolSettingsStack: a tool's switch-on claims a block,
        // its switch-off releases it.
        using R = ToolRowText::ToolRole;
        QObject window;
        QStringList stack;
        QAction stackCubes(u"Stack Cubes"_s, &window), power(u"Angular Power Spectrum"_s, &window);
        QAction contours(u"Contours"_s, &window), lasso(u"Kinematic Lasso"_s, &window);
        QActionGroup *pointers = visivo::makePointerGroup(&window, { &lasso });
        QAction *all[] = { &stackCubes, &power, &contours };
        for (QAction *a : all) {
            a->setCheckable(true);
            const QString name = a->text();
            QObject::connect(a, &QAction::toggled, &window, [&stack, name](bool on) {
                if (on)
                    stack << name;
                else
                    stack.removeAll(name);
            });
        }
        QObject::connect(&lasso, &QAction::toggled, &window, [&stack](bool on) {
            if (on)
                stack << u"Kinematic Lasso"_s;
            else
                stack.removeAll(u"Kinematic Lasso"_s);
        });
        // Declared twice, as the window's table is read more than once.
        for (int pass = 0; pass < 2; ++pass) {
            ToolRowText::declareRole(&window, &stackCubes, R::Compute);
            ToolRowText::declareRole(&window, &power, R::Compute);
            ToolRowText::declareRole(&window, &contours, R::Mode);
            ToolRowText::declareRole(&window, &lasso, R::Pointer);
        }
        QActionGroup *compute = ToolRowText::computeGroup(&window);
        QVERIFY(compute);
        QCOMPARE(compute->actions().size(), 2);
        QVERIFY(compute != pointers);
        QCOMPARE(ToolRowText::computeGroup(&window), compute);   // one per window

        contours.setChecked(true);    // a mode, on from before
        lasso.setChecked(true);       // an armed pointer tool
        stackCubes.setChecked(true);
        power.setChecked(true);
        // Only the power spectrum is on among the compute tools, and the others are untouched.
        QVERIFY(!stackCubes.isChecked());
        QVERIFY(power.isChecked());
        QVERIFY(contours.isChecked());
        QVERIFY(lasso.isChecked());
        QCOMPARE(stack, (QStringList{ u"Contours"_s, u"Kinematic Lasso"_s, u"Angular Power Spectrum"_s }));

        // The run succeeds: its switch goes off, and no compute block comes back.
        QVERIFY(ToolRowText::finishRun(&power, true, 2, 2));
        QCOMPARE(stack, (QStringList{ u"Contours"_s, u"Kinematic Lasso"_s }));
        QVERIFY(!stackCubes.isChecked());

        // Clicking the one that is on switches it off, leaving none.
        stackCubes.setChecked(true);
        stackCubes.setChecked(false);
        QVERIFY(!compute->checkedAction());
    }

    void aHeadlessRunIsNotTouchedByTheGroup()
    {
        // A copilot or recipe run never checks its tool's action, so another tool being opened
        // has nothing of it to switch off; the run's own end finds no live block (0) and leaves
        // whatever is on screen alone.
        using R = ToolRowText::ToolRole;
        QObject window;
        QAction moment(u"Compute Moment"_s, &window), noise(u"Estimate Noise"_s, &window);
        for (QAction *a : { &moment, &noise }) {
            a->setCheckable(true);
            ToolRowText::declareRole(&window, a, R::Compute);
        }
        noise.setChecked(true);   // the user opens Estimate Noise while a headless moment runs
        QVERIFY(noise.isChecked());
        QVERIFY(!moment.isChecked());
        QVERIFY(!ToolRowText::finishRun(&moment, true, /*startedIn=*/0, /*liveNow=*/0));
        QVERIFY(noise.isChecked());
    }

    void aFinishedRunClosesItsToolOnlyWhenItSucceeded()
    {
        QAction baseline(u"Baseline Subtraction"_s);
        baseline.setCheckable(true);
        ToolRowText::markPanelTool(&baseline);
        baseline.setChecked(true);
        // Failed or cancelled: the block stays, with its parameters.
        QVERIFY(!ToolRowText::finishRun(&baseline, /*succeeded=*/false, 2, 2));
        QVERIFY(baseline.isChecked());
        // A headless run, or one from a block that is gone: the block on screen is not touched.
        QVERIFY(!ToolRowText::finishRun(&baseline, true, 0, 2));
        QVERIFY(!ToolRowText::finishRun(&baseline, true, 1, 2));
        QVERIFY(baseline.isChecked());
        QVERIFY(ToolRowText::finishRun(&baseline, true, 2, 2));
        QVERIFY(!baseline.isChecked());
    }

    // The tool tables: every tool of the Tools menu and the Analysis list declares what it does
    // once it has done its job. The compiler makes the role a required argument of add(); this
    // lists the choice, so a new tool is a visible decision here too (and a tool that closes by
    // itself is listed apart from the ones that stay armed).
    void everyToolOfTheCubeTableDeclaresItsRole()
    {
        checkTable(u"src/gui/vtkWindowCube.cpp"_s,
                   u"QVector<vtkWindowCube::CubeTool> vtkWindowCube::cubeTools() const"_s,
                   u"void vtkWindowCube::regroupToolsMenu()"_s,
                   { { u"ui->actionExtractSpectrum"_s, u"Pointer"_s },
                     { u"self->actionPickSpectrum3d"_s, u"Pointer"_s },
                     { u"self->actionExtractPvDiagram"_s, u"Gesture"_s },
                     { u"ui->actionLinewidthMap"_s, u"Compute"_s },
                     { u"ui->actionBaselineSubtract"_s, u"Compute"_s },
                     { u"ui->actionStackCubes"_s, u"Compute"_s },
                     { u"self->m_actLteCo"_s, u"Compute"_s },
                     { u"self->m_actLineFit"_s, u"Mode"_s },
                     { u"ui->actionComputeMoment"_s, u"Compute"_s },
                     { u"self->m_actChannelMaps"_s, u"Compute"_s },
                     { u"self->m_actMomentPower"_s, u"Compute"_s },
                     { u"self->m_actMomentSkeleton"_s, u"Compute"_s },
                     { u"self->actionEstimateNoise"_s, u"Compute"_s },
                     { u"self->m_actSliceHistogram"_s, u"Command"_s },
                     { u"self->m_actImageFit"_s, u"Compute"_s },
                     { u"self->m_actContours"_s, u"Mode"_s },
                     { u"self->m_actExportContours"_s, u"Command"_s },
                     { u"self->m_actLoadStokesCompanions"_s, u"Command"_s },
                     { u"self->m_actPolarisedIntensity"_s, u"Command"_s },
                     { u"self->m_actRmSynthesis"_s, u"Command"_s },
                     { u"self->actionBoxRegion"_s, u"Pointer"_s },
                     { u"self->actionCircleRegion"_s, u"Pointer"_s },
                     { u"self->actionPolygonRegion"_s, u"Pointer"_s },
                     { u"self->actionAnnulusRegion"_s, u"Pointer"_s },
                     { u"self->actionPolylineRegion"_s, u"Pointer"_s },
                     { u"self->m_actPathProfile"_s, u"Mode"_s },
                     { u"self->m_actMaskRegion"_s, u"Command"_s },
                     { u"self->m_actAnalyseRegion"_s, u"Command"_s },
                     { u"self->m_actDeleteRegion"_s, u"Command"_s },
                     { u"self->m_actUndoRegion"_s, u"Command"_s },
                     { u"self->m_actRedoRegion"_s, u"Command"_s },
                     { u"self->m_actHiDistance"_s, u"Mode"_s },
                     { u"self->m_actLiveRegionSpectra"_s, u"Mode"_s },
                     { u"self->m_actOverlayRegionSpectra"_s, u"Mode"_s },
                     { u"self->m_actKeepAllRegionSpectra"_s, u"Command"_s },
                     { u"self->m_actImportCubeRegion"_s, u"Command"_s },
                     { u"self->m_actExportCubeRegion"_s, u"Command"_s },
                     { u"self->m_actSendSelectedRegion"_s, u"Command"_s },
                     { u"self->m_actSendAllRegions"_s, u"Command"_s },
                     { u"self->m_actSourceFind"_s, u"Command"_s },
                     { u"self->m_actKinematicLasso"_s, u"Pointer"_s },
                     { u"self->m_actKinematicModel"_s, u"Compute"_s },
                     { u"self->actionLoadCatalogueOverlay"_s, u"Command"_s },
                     { u"self->actionShowCatalogueOverlay"_s, u"Mode"_s },
                     { u"self->actionShowCatalogueLabels"_s, u"Mode"_s },
                     { u"self->actionClearCatalogueOverlay"_s, u"Command"_s },
                     { u"self->m_actExportSelected"_s, u"Command"_s },
                     { u"self->m_actFilterFits"_s, u"Command"_s },
                     { u"self->m_actExportMovie"_s, u"Command"_s },
                     { u"self->m_actSaveView"_s, u"Command"_s },
                     { u"self->m_actSendSliceToImage"_s, u"Command"_s },
                     { u"self->m_actLinkViews"_s, u"Mode"_s },
                     { u"self->m_actOpenInVR"_s, u"Mode"_s },
                     { u"self->m_actOpenInVrHeadset"_s, u"Command"_s },
                     { u"self->m_actShowInHeadset"_s, u"Command"_s },
                     { u"self->m_actShowCubeOnHeadset"_s, u"Command"_s },
                     { u"self->m_actHeadsetActivity"_s, u"Mode"_s },
                     { u"self->m_actIsoLevels"_s, u"Compute"_s },
                     { u"self->m_actRefineBox"_s, u"Command"_s },
                     { u"self->m_actClearRefinedBox"_s, u"Command"_s } });
    }

    void everyToolOfTheImageTableDeclaresItsRole()
    {
        checkTable(u"src/gui/vtkWindowImage_Setup.cpp"_s,
                   u"QVector<vtkWindowImage::ImageTool> vtkWindowImage::imageTools() const"_s,
                   u"void vtkWindowImage::makeVlkbPickAction"_s,
                   { { u"self->actionExtractSpectrum"_s, u"Command"_s },
                     { u"self->m_actLteCo"_s, u"Compute"_s },
                     { u"self->actionBoxRegion"_s, u"Pointer"_s },
                     { u"self->actionCircleRegion"_s, u"Pointer"_s },
                     { u"self->actionPolygonRegion"_s, u"Pointer"_s },
                     { u"self->actionAnnulusRegion"_s, u"Pointer"_s },
                     { u"self->actionPointRegion"_s, u"Pointer"_s },
                     { u"self->m_actEstimateNoise"_s, u"Command"_s },
                     { u"self->m_actHiDistance"_s, u"Mode"_s },
                     { u"self->m_actImportRegions"_s, u"Command"_s },
                     { u"self->m_actExportRegions"_s, u"Command"_s },
                     { u"self->m_actSendSelectedRegion"_s, u"Command"_s },
                     { u"self->m_actSendAllRegions"_s, u"Command"_s },
                     { u"self->m_actExtractPvInCube"_s, u"Command"_s },
                     { u"self->actionLoadCatalogueOverlay"_s, u"Command"_s },
                     { u"self->actionCrossmatch"_s, u"Command"_s },
                     { u"self->actionShowCatalogueOverlay"_s, u"Mode"_s },
                     { u"self->actionShowCatalogueLabels"_s, u"Mode"_s },
                     { u"self->actionClearCatalogueOverlay"_s, u"Command"_s },
                     { u"self->actionClearAllCatalogueOverlays"_s, u"Command"_s },
                     { u"self->m_actVlkbSources"_s, u"Gesture"_s },
                     { u"self->m_actVlkbFilaments"_s, u"Gesture"_s },
                     { u"self->m_actVlkbBubbles"_s, u"Gesture"_s },
                     { u"self->m_actVlkbQuery"_s, u"Command"_s },
                     { u"self->m_actExportCatalogue"_s, u"Command"_s },
                     { u"self->m_actToggleContours"_s, u"Mode"_s },
                     { u"self->m_actLoadExternalContour"_s, u"Command"_s },
                     { u"self->m_actClearAllContours"_s, u"Command"_s },
                     { u"self->m_actExportContours"_s, u"Command"_s },
                     { u"self->ui->actionProfile"_s, u"Pointer"_s },
                     { u"self->m_actPathProfile"_s, u"Mode"_s },
                     { u"self->m_actRuler"_s, u"Pointer"_s },
                     { u"self->m_actAngle"_s, u"Pointer"_s },
                     { u"self->m_actClearAllMeas"_s, u"Command"_s },
                     { u"self->m_actHistogram"_s, u"Command"_s },
                     { u"self->m_actImageFit"_s, u"Compute"_s },
                     { u"self->m_actAngularPower"_s, u"Compute"_s },
                     { u"self->m_actSkeleton"_s, u"Compute"_s },
                     { u"self->m_actAddText"_s, u"Command"_s },
                     { u"self->m_actAddArrow"_s, u"Command"_s },
                     { u"self->m_actClearAnnot"_s, u"Command"_s },
                     { u"self->m_actSaveAnnot"_s, u"Command"_s },
                     { u"self->m_actLoadAnnot"_s, u"Command"_s },
                     { u"self->m_actLoadStokesCompanions"_s, u"Command"_s },
                     { u"self->m_actComputeStokesP"_s, u"Command"_s },
                     { u"self->m_actComputeStokesPA"_s, u"Command"_s },
                     { u"self->m_actComputeStokesFrac"_s, u"Command"_s },
                     { u"self->m_actComputeStokesPdebiased"_s, u"Command"_s },
                     { u"self->m_actComputeSpectralIndex"_s, u"Command"_s },
                     { u"self->m_actComputeFaradayRM"_s, u"Command"_s },
                     { u"self->m_actTogglePolVecs"_s, u"Mode"_s },
                     { u"self->m_actPublicationFigure"_s, u"Command"_s },
                     { u"self->m_actImageQuality"_s, u"Command"_s },
                     { u"self->m_actFilterFits"_s, u"Command"_s } });
    }

    void aHintThatDoesNotFitIsNotPaintedAtAll()
    {
        // The mode strip drops its hint whole rather than cut to "c…" (#947).
        auto paintedPixels = [](int width) {
            ElidedLabel label;
            label.setWholeOrNothing(true);
            label.setText(u"Point: click to place"_s);
            label.setStyleSheet(u"color:black; background:white;"_s);
            label.resize(width, 20);
            const QImage img = label.grab().toImage().convertToFormat(QImage::Format_RGB32);
            int dark = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (qGray(img.pixel(x, y)) < 128)
                        ++dark;
            return dark;
        };
        QCOMPARE(paintedPixels(15), 0);
        QVERIFY(paintedPixels(400) > 0);
    }

private:
    // Parse the add(<group>, <action>, ToolRole::<role>) lines of a window's tool table and compare
    // them with the expected classification: same tools, same roles, and no add() without a role.
    static void checkTable(const QString &file, const QString &from, const QString &to,
                           const QMap<QString, QString> &expected)
    {
        QFile f(QStringLiteral(VISIVO_REPO_ROOT "/") + file);
        if (!f.open(QIODevice::ReadOnly))
            QSKIP("sources not available");
        const QString text = QString::fromUtf8(f.readAll());
        const qsizetype a = text.indexOf(from);
        const qsizetype b = text.indexOf(to, a);
        QVERIFY2(a >= 0 && b > a, "table not found");
        const QString body = text.mid(a, b - a);

        // Every add( ... ); of the table, whatever its layout.
        static const QRegularExpression call(QStringLiteral("\\n\\s+add\\(([^;]*?)\\);"));
        static const QRegularExpression withRole(
                QStringLiteral("^u\"[^\"]+\"_s,\\s*([^,]+?),\\s*ToolRole::(\\w+)$"));
        QMap<QString, QString> found;
        auto it = call.globalMatch(body);
        while (it.hasNext()) {
            const QString args = it.next().captured(1).simplified();
            const auto m = withRole.match(args);
            QVERIFY2(m.hasMatch(), qPrintable(u"add() without a ToolRole: "_s + args));
            found.insert(m.captured(1).trimmed(), m.captured(2));
        }
        QVERIFY(!found.isEmpty());
        for (auto e = found.cbegin(); e != found.cend(); ++e)
            QVERIFY2(expected.contains(e.key()),
                     qPrintable(u"a tool of the table is not classified here: "_s + e.key()));
        for (auto e = expected.cbegin(); e != expected.cend(); ++e)
            QVERIFY2(found.contains(e.key()),
                     qPrintable(u"a classified tool is not in the table: "_s + e.key()));
        // The role of each, which is what decides whether the tool closes by itself.
        for (auto e = found.cbegin(); e != found.cend(); ++e)
            QCOMPARE(e.value(), expected.value(e.key()));
    }
};

QTEST_MAIN(TestPointerToolGroup)
#include "test_pointer_tool_group.moc"
