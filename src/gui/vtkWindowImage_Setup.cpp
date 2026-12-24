#include "vtkWindowImage.h"
#include "CubeWcsUtil.h"
#include "CommandGate.h"
#include "LteInputGate.h"
#include "ToolRowText.h"
#include "ColourBarColumn.h"
#include "ContourSettingsPanel.h"
#include "LutColourBar.h"
#include "ContourToolBlock.h"
#include "BackendLocality.h"
#include "app/BackendWording.h"
#include "app/DatasetName.h"
#include "ui_vtkWindowImage.h"
#include "CubeViewportGeometry.h"

#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "CatalogueTableModel.h"
#include "ColorMaps.h"
#include "CatalogueOverlayUtils.h"
#include "DiagnosticsWindow.h"
#include "ImageLayerContext.h"
#include "ImageLayerController.h"
#include "FitsHeaderEditorDialog.h"
#include "ImageLayerImportService.h"
#include "ImageLayerLoadTask.h"
#include "LUTCustomizerDialog.h"
#include "LutPanelDock.h"
#include "LayerListModel.h"
#include "ProfileWidget.h"
#include <QSplitter>
#include "RemoteFileBrowserDialog.h"
#include "qcustomplot.h"
#include "SidebarPanel.h"
#include "ElidedLabel.h"
#include "ViewerModeState.h"
#include "theme/SegmentedToggle.h"
#include "app/ThumbnailCache.h"
#include "theme/DockWidgets.h"
#include "theme/VisivoTheme.h"
#include "WorkspaceChrome.h"
#include "AssistantPanel.h"
#include "CopilotActionRouter.h"
#include "DatasetBeamControl.h"
#include "DatasetUnitControl.h"
#include "InspectorPanel.h"
#include "theme/DockRowLayout.h"
#include "ToolResultDialog.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <vtkCamera.h>
#include <vtkCallbackCommand.h>
#include <vtkAxisActor2D.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageSlice.h>
#include <vtkImageStack.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkPolyData.h>
#include "vtkFITSReader.h"
#include <vtkContourFilter.h>
#include <vtkFlyingEdges2D.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDebug>
#include <QKeySequence>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QPushButton>
#include <QTableWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMetaObject>
#include <QMessageBox>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QDialog>
#include <QSlider>
#include <QStringList>
#include <QShortcut>
#include <QToolBar>
#include <QToolButton>
#include <QTableView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)

// ── Setup: renderer, toolbar, sidebar, LUT customizer, FITS header ───────────
// Extracted verbatim from vtkWindowImage.cpp. One-time UI/renderer construction
// helpers invoked from the constructor (which stays in the main TU).

namespace {
QString compactDirPath(const QString &fullPath)
{
    const QStringList parts = fullPath.split(u'/', Qt::SkipEmptyParts);
    if (parts.size() <= 2) {
        return fullPath;
    }
    return QStringLiteral("\u2026/%1/%2").arg(parts[parts.size() - 2], parts.last());
}
}  // namespace

void vtkWindowImage::showLUTCustomizer()
{
    const int index = this->currentLayerIndex();
    if (!this->layers || index < 0 || index >= this->layers->rowCount()) {
        return;
    }
    // The user chose the panel: the Edit button shows it rather than the window.
    if (this->m_lutPanel && LutPanelDock::preferred()) {
        this->m_lutPanel->setPanelShown(true);
        this->bindLutPanel();
        return;
    }
    qDebug().noquote() << QStringLiteral("[lut] open request index=%1 existing=%2")
                                  .arg(index)
                                  .arg(this->lutCustomizer != nullptr);
    if (!this->lutCustomizer) {
        this->lutCustomizer = new LUTCustomizerDialog(this);
        QObject::connect(this->lutCustomizer, &LUTCustomizerDialog::lutUpdated, this,
                         [this]() {
                             if (this->lutCustomizer)
                                 this->applyLutEditorEdit(this->lutCustomizer->editor());
                         });
    }
    this->lutCustomizer->show();
    this->lutCustomizer->raise();
    this->lutCustomizer->activateWindow();
    qDebug().noquote() << QStringLiteral("[lut] dialog shown/raised");
    if (this->suspendLutEditorUpdates) {
        return;
    }
    QPointer<LUTCustomizerDialog> dialog = this->lutCustomizer;
    auto *dataset = this->layers->getImageData(index);
    auto *lut = this->layers->getLookupTable(index);
    const LutScale::Mode mode = this->layers->scaleMode(index);
    const double gamma = this->layers->scaleGamma(index);
    QTimer::singleShot(0, this, [this, dialog, dataset, lut, mode, gamma]() {
        if (!dialog || this->suspendLutEditorUpdates || !dataset || !lut) {
            return;
        }
        qDebug().noquote() << QStringLiteral("[lut] deferred init started");
        dialog->init(dataset, lut, mode, gamma);
        this->refreshValueUnits();
    });
}

void vtkWindowImage::updateLUTCustomizer()
{
    this->bindLutPanel();
    if (this->lutCustomizer && !this->suspendLutEditorUpdates) {
        const int index = this->currentLayerIndex();
        this->lutCustomizer->init(this->layers->getImageData(index),
                                  this->layers->getLookupTable(index),
                                  this->layers->scaleMode(index),
                                  this->layers->scaleGamma(index));
        this->refreshValueUnits();
    }
}

void vtkWindowImage::setupRenderer()
{
    this->wcsOverlayInitialized = false;
    vtkNew<vtkRenderer> ren;
    ren->SetBackground(0.21, 0.23, 0.25);
    ren->GetActiveCamera()->ParallelProjectionOn();

    vtkNew<vtkGenericOpenGLRenderWindow> win;
    win->AddRenderer(ren);
    ui->vtk->setRenderWindow(win);
    ui->vtk->setEnableTouchEventProcessing(false);

    win->GetInteractor()->SetInteractorStyle(this->makeImageInteractorStyle());
    // Selecting, moving and editing a region of the list come first: a press on
    // a region must neither pan the image nor start a new region under it. The
    // callback runs ahead of the interactor style (higher priority) and aborts
    // the events it uses, so nothing after it sees them.
    this->m_regionEditCommand = vtkSmartPointer<vtkCallbackCommand>::New();
    this->m_regionEditCommand->SetClientData(this);
    this->m_regionEditCommand->SetCallback(&vtkWindowImage::regionEditCallback);
    for (unsigned long event : { vtkCommand::LeftButtonPressEvent, vtkCommand::MouseMoveEvent,
                                 vtkCommand::LeftButtonReleaseEvent,
                                 vtkCommand::LeftButtonDoubleClickEvent,
                                 vtkCommand::RightButtonPressEvent })
        win->GetInteractor()->AddObserver(event, this->m_regionEditCommand, 10.0f);
    win->GetInteractor()->AddObserver(vtkCommand::MouseMoveEvent, this,
                                      &vtkWindowImage::mouseCallback);
    win->GetInteractor()->AddObserver(vtkCommand::LeftButtonPressEvent, this,
                                      &vtkWindowImage::beginImageInteraction);
    win->GetInteractor()->AddObserver(vtkCommand::LeftButtonPressEvent, this,
                                      &vtkWindowImage::toggleProbeFreeze);
    win->GetInteractor()->AddObserver(vtkCommand::LeftButtonReleaseEvent, this,
                                      &vtkWindowImage::endImageInteraction);
    // A pending annotation sees the button before anything else does (#891): its release is
    // where a dragged arrow ends, and a right click gives the placement up.
    for (unsigned long event : { vtkCommand::LeftButtonReleaseEvent, vtkCommand::RightButtonPressEvent,
                                 vtkCommand::LeftButtonDoubleClickEvent })
        win->GetInteractor()->AddObserver(event, this, &vtkWindowImage::annotationPointerEvent);
    win->GetInteractor()->AddObserver(vtkCommand::LeftButtonReleaseEvent, this,
                                      &vtkWindowImage::finishRegionInteraction);
    win->GetInteractor()->AddObserver(vtkCommand::RightButtonPressEvent, this,
                                      &vtkWindowImage::finishRegionInteraction);
    win->GetInteractor()->AddObserver(vtkCommand::LeftButtonDoubleClickEvent, this,
                                      &vtkWindowImage::finishRegionInteraction);
    // Double-click on a catalogue source zooms to it, the same gesture the table
    // already had. A single click selects and highlights it (that already
    // worked); this is the other half of "point at it, look closer".
    win->GetInteractor()->AddObserver(vtkCommand::LeftButtonDoubleClickEvent, this,
                                      &vtkWindowImage::zoomToCatalogueSourceUnderCursor);
    // Viewport-driven LOD: when a drawn frame shows the camera moved (pan, zoom,
    // a reset, a zoom to a source), re-arm a short debounce; if the view settled
    // on a different region/zoom we stream the visible tiles at the appropriate
    // pyramid level.
    // The same frames redraw the WCS labels once the camera settles (issue #362).
    this->m_overlayRedrawTimer = new QTimer(this);
    this->m_overlayRedrawTimer->setSingleShot(true);
    this->m_overlayRedrawTimer->setInterval(LinkedCameraSync::kOverlayRedrawDelayMs);
    QObject::connect(this->m_overlayRedrawTimer, &QTimer::timeout, this, [this]() {
        if (ui && ui->vtk && ui->vtk->renderWindow()) {
            // Render() alone: the widget presents the frame it draws, as for the
            // Product panes; an update() on top would draw it a second time.
            ui->vtk->renderWindow()->Render();
        }
    });
    win->AddObserver(vtkCommand::EndEvent, this, &vtkWindowImage::onImageCameraFrame);
    this->m_lodSettleTimer = new QTimer(this);
    this->m_lodSettleTimer->setSingleShot(true);
    this->m_lodSettleTimer->setInterval(150);
    QObject::connect(this->m_lodSettleTimer, &QTimer::timeout, this,
                     &vtkWindowImage::maybeStreamViewportLod);

    // Stack
    this->stack->AddImage(this->layers->getMasterLayerActor());
    this->stack->SetActiveLayer(0);
    ren->AddViewProp(this->stack);

    // The view sits in a vertical splitter whose second place is the row of result plots
    // (#862), hidden until a tool opens one. The colour-bar strip wraps the view inside it.
    {
        auto *viewSplit = new QSplitter(Qt::Vertical, ui->viewerContainer);
        viewSplit->setObjectName(u"viewSplitter"_s);
        viewSplit->setChildrenCollapsible(false);
        ui->viewerVLayout->replaceWidget(ui->vtk, viewSplit);
        viewSplit->addWidget(ui->vtk);
        viewSplit->setStretchFactor(0, 1);
        this->buildPlotRow(viewSplit);
    }

    // Colour bar: in a strip beside the image, never over it (#682).
    this->barColumn = ColourBarColumn::wrap(ui->vtk);
    this->barColumn->setBackground(QColor::fromRgbF(0.21, 0.23, 0.25));   // the renderer's
    // Stepping through layers changes the labels' width (2.20e+09, 704): the picture must stay
    // where it is, so the strip keeps the widest it has had (#855).
    this->barColumn->setKeepWidest(true);
    this->colourBar = new LutColourBar(this->barColumn, this);
    this->colourBar->setLookupTable(this->layers->getLookupTable(this->layers->getMasterIndex()));
    this->colourBar->setTitle(this->shownBunit());
    this->layerController =
            std::make_unique<ImageLayerController>(*(this->layers), this->stack, this->colourBar);
    this->colourBar->setScale([this] {
        const int i = this->layerController->activeLayer();
        return std::make_pair(this->layers->scaleMode(i), this->layers->scaleGamma(i));
    });
    // The bar keeps room for the widest labels of any layer's range, so the strip beside the
    // picture has its final width from the start and the first step to a layer with wider
    // labels does not shift the picture (#855). A layer added or rescaled re-reads them.
    this->colourBar->setLabelRanges([this]() { return this->layerLabelRanges(); });
    QObject::connect(this->layers, &QAbstractItemModel::rowsInserted, this,
                     [this]() { this->refreshBarLabelRoom(); });
    QObject::connect(this->layers, &QAbstractItemModel::rowsRemoved, this,
                     [this]() { this->refreshBarLabelRoom(); });
    QObject::connect(this->layers, &QAbstractItemModel::dataChanged, this,
                     [this]() { this->refreshBarLabelRoom(); });
    // The loads queued for added layers are done: their tables have their ranges now.
    QObject::connect(this, &vtkWindowImage::layerQueueIdle, this,
                     [this]() { this->refreshBarLabelRoom(); });

    // Legend: local AstroUtils-based legend not used in backend mode; remote WCS overlay actors are used instead.
    ren->AddViewProp(this->overlayXAxis);
    ren->AddViewProp(this->overlayYAxis);
    ren->AddViewProp(this->overlayXTitleActor);
    ren->AddViewProp(this->overlayYTitleActor);
    vtkNew<vtkPolyDataMapper> probeHorizontalMapper;
    probeHorizontalMapper->SetInputConnection(this->probeHorizontalLine->GetOutputPort());
    this->probeHorizontalActor->SetMapper(probeHorizontalMapper);
    this->probeHorizontalActor->GetProperty()->SetColor(1.0, 0.85, 0.1);
    this->probeHorizontalActor->GetProperty()->SetLineWidth(1.5);
    this->probeHorizontalActor->VisibilityOff();
    ren->AddActor(this->probeHorizontalActor);
    vtkNew<vtkPolyDataMapper> probeVerticalMapper;
    probeVerticalMapper->SetInputConnection(this->probeVerticalLine->GetOutputPort());
    this->probeVerticalActor->SetMapper(probeVerticalMapper);
    this->probeVerticalActor->GetProperty()->SetColor(1.0, 0.85, 0.1);
    this->probeVerticalActor->GetProperty()->SetLineWidth(1.5);
    this->probeVerticalActor->VisibilityOff();
    ren->AddActor(this->probeVerticalActor);
    // ── Measurement actors ─────────────────────────────────────────────────
    {
        const auto configureMeasActor = [&ren](vtkLineSource *line, vtkActor *actor) {
            vtkNew<vtkPolyDataMapper> mapper;
            mapper->SetInputConnection(line->GetOutputPort());
            actor->SetMapper(mapper);
            actor->GetProperty()->SetColor(1.0, 0.65, 0.0);
            actor->GetProperty()->SetLineWidth(2.0);
            actor->GetProperty()->SetLineStipplePattern(0xF0F0);
            actor->VisibilityOff();
            ren->AddActor(actor);
        };
        configureMeasActor(this->m_measLine1, this->m_measLineActor1);
        configureMeasActor(this->m_measLine2, this->m_measLineActor2);

        this->m_measLabelActor = vtkSmartPointer<vtkTextActor>::New();
        this->m_measLabelActor->GetTextProperty()->SetColor(1.0, 0.85, 0.1);
        this->m_measLabelActor->GetTextProperty()->SetFontSize(14);
        this->m_measLabelActor->GetTextProperty()->SetBold(true);
        this->m_measLabelActor->GetTextProperty()->SetShadow(true);
        // The label reads "130.0 px (15.6′)": Lato has the arcminute and arcsecond signs,
        // VTK's built-in font has not (#877).
        CubeWcs::applyOverlayFont(this->m_measLabelActor->GetTextProperty());
        this->m_measLabelActor->VisibilityOff();
        ren->AddViewProp(this->m_measLabelActor);

        // What the next click does, at the top of the view while a ruler, an angle or an
        // annotation waits for it (issue #860): the status bar, bottom-left, was easy to miss.
        this->m_viewHintActor = vtkSmartPointer<vtkTextActor>::New();
        auto *hintProperty = this->m_viewHintActor->GetTextProperty();
        hintProperty->SetColor(1.0, 0.85, 0.1);
        hintProperty->SetFontSize(14);
        hintProperty->SetBold(true);
        hintProperty->SetShadow(true);
        CubeWcs::applyOverlayFont(hintProperty);
        hintProperty->SetJustificationToCentered();
        hintProperty->SetVerticalJustificationToTop();
        this->m_viewHintActor->GetPositionCoordinate()->SetCoordinateSystemToNormalizedViewport();
        this->m_viewHintActor->SetPosition(0.5, 0.97);
        this->m_viewHintActor->VisibilityOff();
        ren->AddViewProp(this->m_viewHintActor);
    }

    // ── Polarization vector overlay actor ─────────────────────────────────
    {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(this->m_polVecData);
        this->m_polVecActor->SetMapper(mapper);
        this->m_polVecActor->GetProperty()->SetColor(0.95, 0.95, 0.25);
        this->m_polVecActor->GetProperty()->SetLineWidth(1.2);
        this->m_polVecActor->VisibilityOff();
        ren->AddActor(this->m_polVecActor);
    }

    // ── Annotation placement preview actor ────────────────────────────────
    {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(this->m_annotPreviewData);
        this->m_annotPreviewActor->SetMapper(mapper);
        this->m_annotPreviewActor->GetProperty()->SetColor(1.0, 1.0, 0.3);
        this->m_annotPreviewActor->GetProperty()->SetLineWidth(2.0);
        this->m_annotPreviewActor->GetProperty()->SetOpacity(0.7);
        this->m_annotPreviewActor->VisibilityOff();
        ren->AddActor(this->m_annotPreviewActor);
    }

    vtkRenderer *renderer = ren;
    const auto configureRegionLineActor = [renderer](vtkLineSource *line, vtkActor *actor) {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(line->GetOutputPort());
        actor->SetMapper(mapper);
        actor->GetProperty()->SetColor(0.2, 0.9, 1.0);
        actor->GetProperty()->SetLineWidth(2.0);
        actor->VisibilityOff();
        renderer->AddActor(actor);
    };
    configureRegionLineActor(this->regionTopLine, this->regionTopActor);
    configureRegionLineActor(this->regionBottomLine, this->regionBottomActor);
    configureRegionLineActor(this->regionLeftLine, this->regionLeftActor);
    configureRegionLineActor(this->regionRightLine, this->regionRightActor);
    this->regionCircleSource->SetNumberOfSides(96);
    this->regionCircleSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> regionCircleMapper;
    regionCircleMapper->SetInputConnection(this->regionCircleSource->GetOutputPort());
    this->regionCircleActor->SetMapper(regionCircleMapper);
    this->regionCircleActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->regionCircleActor->GetProperty()->SetLineWidth(2.0);
    this->regionCircleActor->VisibilityOff();
    ren->AddActor(this->regionCircleActor);
    this->regionAnnulusOuterSource->SetNumberOfSides(96);
    this->regionAnnulusOuterSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> regionAnnulusOuterMapper;
    regionAnnulusOuterMapper->SetInputConnection(this->regionAnnulusOuterSource->GetOutputPort());
    this->regionAnnulusOuterActor->SetMapper(regionAnnulusOuterMapper);
    this->regionAnnulusOuterActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->regionAnnulusOuterActor->GetProperty()->SetLineWidth(2.0);
    this->regionAnnulusOuterActor->GetProperty()->SetRepresentationToWireframe();
    this->regionAnnulusOuterActor->VisibilityOff();
    ren->AddActor(this->regionAnnulusOuterActor);
    this->regionAnnulusInnerSource->SetNumberOfSides(96);
    this->regionAnnulusInnerSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> regionAnnulusInnerMapper;
    regionAnnulusInnerMapper->SetInputConnection(this->regionAnnulusInnerSource->GetOutputPort());
    this->regionAnnulusInnerActor->SetMapper(regionAnnulusInnerMapper);
    this->regionAnnulusInnerActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->regionAnnulusInnerActor->GetProperty()->SetLineWidth(1.5);
    this->regionAnnulusInnerActor->GetProperty()->SetRepresentationToWireframe();
    this->regionAnnulusInnerActor->VisibilityOff();
    ren->AddActor(this->regionAnnulusInnerActor);
    vtkNew<vtkPolyDataMapper> regionAnnulusFillMapper;
    regionAnnulusFillMapper->SetInputData(this->regionAnnulusFillData);
    this->regionAnnulusFillActor->SetMapper(regionAnnulusFillMapper);
    this->regionAnnulusFillActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->regionAnnulusFillActor->GetProperty()->SetOpacity(0.18);
    this->regionAnnulusFillActor->GetProperty()->SetRepresentationToSurface();
    this->regionAnnulusFillActor->VisibilityOff();
    ren->AddActor(this->regionAnnulusFillActor);
    vtkNew<vtkPolyDataMapper> regionPolygonMapper;
    regionPolygonMapper->SetInputData(this->regionPolygonData);
    this->regionPolygonActor->SetMapper(regionPolygonMapper);
    this->regionPolygonActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->regionPolygonActor->GetProperty()->SetLineWidth(2.0);
    this->regionPolygonActor->VisibilityOff();
    ren->AddActor(this->regionPolygonActor);
    vtkNew<vtkPolyDataMapper> regionPolygonFillMapper;
    regionPolygonFillMapper->SetInputData(this->regionPolygonFillData);
    this->regionPolygonFillActor->SetMapper(regionPolygonFillMapper);
    this->regionPolygonFillActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->regionPolygonFillActor->GetProperty()->SetOpacity(0.18);
    this->regionPolygonFillActor->VisibilityOff();
    ren->AddActor(this->regionPolygonFillActor);
    // The regions the user keeps (issue #341), drawn over the one being drawn.
    this->setupRegionList(ren);
    // The catalogue overlays make their own actors when they are loaded (#889).
    this->overlayXAxis->GetTitleTextProperty()->SetFontSize(16);
    this->overlayXAxis->GetTitleTextProperty()->SetBold(false);
    this->overlayYAxis->GetTitleTextProperty()->SetFontSize(16);
    this->overlayYAxis->GetTitleTextProperty()->SetOrientation(90.);
    this->overlayYAxis->GetTitleTextProperty()->SetBold(false);
    this->overlayXTitleActor->GetTextProperty()->SetColor(1., 1., 1.);
    this->overlayXTitleActor->GetTextProperty()->SetFontSize(14);
    this->overlayXTitleActor->GetTextProperty()->SetJustificationToCentered();
    this->overlayXTitleActor->GetTextProperty()->SetVerticalJustificationToCentered();
    this->overlayYTitleActor->GetTextProperty()->SetColor(1., 1., 1.);
    this->overlayYTitleActor->GetTextProperty()->SetFontSize(14);
    this->overlayYTitleActor->GetTextProperty()->SetOrientation(90.);
    this->overlayYTitleActor->GetTextProperty()->SetJustificationToCentered();
    this->overlayYTitleActor->GetTextProperty()->SetVerticalJustificationToCentered();
    this->ensureOverlayTickActors(ren);
    this->wcsOverlayInitialized = true;
    this->setWcsOverlayVisible(this->showWcsAxes);
    win->AddObserver(vtkCommand::EndEvent, this, &vtkWindowImage::updateWcsOverlay);
    win->AddObserver(vtkCommand::EndEvent, this, &vtkWindowImage::updateCatalogueOverlayLabels);

    // Loading placeholder — visible until first image data arrives.
    {
        auto *prop = this->m_loadingActor->GetTextProperty();
        prop->SetFontSize(16);
        double r, g, b;
        ThemeManager::instance().vtkTextColor(r, g, b);
        prop->SetColor(r, g, b);
        prop->SetJustificationToCentered();
        prop->SetVerticalJustificationToCentered();
        prop->BoldOff();
        prop->ShadowOff();
        this->m_loadingActor->SetInput("Loading image\xe2\x80\xa6");
        this->m_loadingActor->GetPositionCoordinate()
                ->SetCoordinateSystemToNormalizedViewport();
        this->m_loadingActor->SetPosition(0.5, 0.5);
        this->m_loadingActor->VisibilityOn();
        ren->AddActor2D(this->m_loadingActor);

        // Track runtime theme changes so the loading text stays readable.
        QObject::connect(&ThemeManager::instance(), &ThemeManager::themeChanged,
                         this, [this](EffectiveTheme) {
                             double tr, tg, tb;
                             ThemeManager::instance().vtkTextColor(tr, tg, tb);
                             this->m_loadingActor->GetTextProperty()->SetColor(tr, tg, tb);
                         });
    }

    ren->ResetCamera();
    win->Render();
}

void vtkWindowImage::showFitsHeaderDialog()
{
    // The header of the layer selected in the list, not always the base image's:
    // with layers stacked, the title names the file the cards come from.
    const QString layerPath = this->selectedLayerPath();
    BackendClient client(this->remoteBackendUrl, this->remoteBackendToken);
    const auto result = client.fileHeader(layerPath);

    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::NonModal);
    dlg->setWindowTitle(u"FITS Header - %1"_s.arg(visivo::datasetDisplayName(layerPath)));
    dlg->resize(620, 480);

    auto *vbox = new QVBoxLayout(dlg);
    vbox->setContentsMargins(0, 0, 0, 0);
    vbox->setSpacing(0);

    auto *header = new QFrame(dlg);
    header->setStyleSheet(
            QStringLiteral(
                    "QFrame {"
                    "  background-color: %1;"
                    "  border-bottom: 1px solid %2;"
                    "}"
                    "QFrame QLabel { background: transparent; }")
                    .arg(QLatin1StringView(VisivoTheme::kSurfaceContainerLow()),
                         QLatin1StringView(VisivoTheme::kOutline())));
    auto *headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(16, 12, 16, 12);
    headerLayout->setSpacing(2);
    auto *title = new QLabel(u"FITS Header"_s, header);
    title->setStyleSheet(
            QStringLiteral("color: %1; font-size: 14px; font-weight: 700;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
    headerLayout->addWidget(title);
    auto *sub = new QLabel(layerPath, header);
    sub->setStyleSheet(
            QStringLiteral("color: %1; font-size: 11px; "
                            "font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    sub->setTextInteractionFlags(Qt::TextSelectableByMouse);
    headerLayout->addWidget(sub);
    vbox->addWidget(header);

    auto *body = new QPlainTextEdit(dlg);
    body->setReadOnly(true);
    body->setLineWrapMode(QPlainTextEdit::NoWrap);
    body->setStyleSheet(
            QStringLiteral(
                    "QPlainTextEdit {"
                    "  background-color: %1; color: %2;"
                    "  font-family: 'JetBrains Mono', 'SF Mono', Menlo, monospace;"
                    "  font-size: 11px;"
                    "  border: none;"
                    "  padding: 12px 14px;"
                    "}")
                    .arg(QLatin1StringView(VisivoTheme::kSurface()),
                         QLatin1StringView(VisivoTheme::kOnSurface())));
    if (result.valid && !result.cards.isEmpty()) {
        body->setPlainText(result.cards.join(u"\n"_s));
    } else if (!result.valid) {
        body->setPlainText(
                QStringLiteral("Could not load FITS header.\n\n%1")
                        .arg(result.error.isEmpty() ? u"Unknown error."_s : result.error));
    } else {
        body->setPlainText(u"(empty header)"_s);
    }
    vbox->addWidget(body, 1);

    // The header was read-only, which is where the legacy's separate "header
    // modifier" dialog came from — a second window, reachable only when a file
    // failed to open. Editing belongs where the header already is.
    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(12, 8, 12, 12);
    actions->addStretch(1);
    auto *edit = new QPushButton(u"Edit…"_s, dlg);
    edit->setEnabled(result.valid && !result.cards.isEmpty());
    edit->setToolTip(u"Correct keywords and save the result as a new FITS file "
                     u"in the Workspace. This file is not modified."_s);
    const QStringList cards = result.cards;
    QPointer<vtkWindowImage> self(this);
    QObject::connect(edit, &QPushButton::clicked, dlg, [this, self, dlg, cards, layerPath]() {
        if (!self)
            return;
        auto *editor = new FitsHeaderEditorDialog(layerPath, cards,
                                                  this->remoteBackendUrl,
                                                  this->remoteBackendToken, self);
        editor->setAttribute(Qt::WA_DeleteOnClose);
        QObject::connect(editor, &FitsHeaderEditorDialog::saved, self,
                         [self](const QString &path) {
                             if (!self)
                                 return;
                             // A repaired copy of THIS image: same sky, so it
                             // goes on as a layer.
                             self->addLayerFromBackendPath(path, QFileInfo(path).fileName());
                         });
        editor->open();
        dlg->close();
    });
    actions->addWidget(edit);
    vbox->addLayout(actions);

    dlg->show();
}

void vtkWindowImage::setupViewerToolbar()
{
    VisivoTheme::ViewerToolbarSpec spec;
    spec.filePath = this->filepath;
    spec.primaryTag = QStringLiteral("IMAGE");
    spec.secondaryTag = visivo::fullResolutionTag(visivo::backendIsLocal(this->remoteBackendUrl));
    spec.colourMapToggle = true;

    VisivoTheme::ViewerToolbarWidgets w;
    QWidget *bar = VisivoTheme::makeViewerToolbar(spec, &w, this);

    if (w.primaryTag) {
        QObject::connect(w.primaryTag, &QToolButton::clicked, this, [this]() {
            this->showFitsHeaderDialog();
        });
    }

    auto *qtBar = new QToolBar(this);
    qtBar->setObjectName(u"viewerToolbarHost"_s);
    qtBar->setMovable(false);
    qtBar->setFloatable(false);
    qtBar->setContextMenuPolicy(Qt::PreventContextMenu);
    qtBar->setStyleSheet(
            QStringLiteral(
                    "QToolBar#viewerToolbarHost {"
                    "  background-color: transparent;"
                    "  border: none;"
                    "  padding: 6px 10px 4px 10px;"
                    "  spacing: 0px;"
                    "}"));
    qtBar->addWidget(bar);
    this->addToolBar(Qt::TopToolBarArea, qtBar);

    // Shared chrome wiring (⌘K, dataset switcher, theme toggle, live health
    // chip). installStatusRail()/start() run later from the constructor, after
    // the window's own permanent status labels are added.
    m_workspaceChrome = new WorkspaceChrome(
            this, this->remoteBackendUrl, this->remoteBackendToken,
            this->remoteSessionId, this);
    m_workspaceChrome->attachCommandBar(w);
}

// ── The mode strip ───────────────────────────────────────────────────────────
//
// Pan, Probe, Region, Ruler and Annotate are mutually exclusive — arming one
// disarms the others, and the code has always known that. What it never showed
// was WHICH one is on: they were entered from the Tools menu, whose checkmarks
// are invisible until the menu is open, so the way to find out was to click on
// the image and see what happened. The redesign calls this "the missing
// affordance"; this strip is it, in the pane toolbar beside 1 / 2 / 4.
//
// The strip holds no state of its own. `currentViewerMode()` reads the modes
// themselves, so the strip cannot drift out of step with them — which matters
// because a mode can also be armed from the menu, the palette, or by another
// mode disarming it.

void vtkWindowImage::setupModeStrip()
{
    // The strip lives in the pane toolbar, to the right of 1 / 2 / 4 (buildPanelsChrome puts
    // it there), so the image window has the cube window's one control row. Until then it
    // is a plain child of the window.
    auto *row = new ShrinkableRow(this);
    m_modeRow = row;
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);   // the pane toolbar's own spacing

    auto *label = new QLabel(u"Mode"_s, row);
    label->setStyleSheet(
            QStringLiteral("color:%1; font-family:'Lato'; font-size:11px;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    layout->addWidget(label);

    m_modeStrip = new SegmentedToggle(row);
    m_modeStrip->addItem(u"Pan"_s,
                         u"No tool armed: drag with the left button to set the colour range, "
                         u"with Shift held or the middle button to pan; wheel to zoom."_s);
    m_modeStrip->addItem(u"Probe"_s, u"Read pixel values and the profile under the cursor."_s);
    m_modeStrip->addItem(u"Region"_s, u"Drag a region and measure inside it."_s);
    // Angle is the second measurement of this segment: it reads "Angle" while that is armed.
    m_modeStrip->addItem(u"Ruler"_s, u"Ruler or Angle: measure a distance, or an angle from three points. "
                                     u"Tools ▸ Measure chooses which."_s);
    m_modeStrip->addItem(u"Annotate"_s, u"Place a text annotation on the image."_s);
    m_modeStrip->setCurrentIndex(0);
    layout->addWidget(m_modeStrip);

    m_regionShapeStrip = new SegmentedToggle(row);
    m_regionShapeStrip->addItem(u"Box"_s, u"Rectangular region."_s);
    m_regionShapeStrip->addItem(u"Circle"_s, u"Circular region."_s);
    m_regionShapeStrip->addItem(u"Poly"_s, u"Polygon region: click the vertices."_s);
    m_regionShapeStrip->addItem(u"Annulus"_s, u"Annular region: inner and outer radius."_s);
    m_regionShapeStrip->addItem(u"Point"_s, u"Point region: click a pixel for its value and position."_s);
    m_regionShapeStrip->addItem(u"Line"_s, u"Line region: drag for the profile along it."_s);
    m_regionShapeStrip->addItem(u"Path"_s, u"Path region: click points, double-click to finish; "
                                           u"the profile along it is in Tools."_s);
    m_regionShapeStrip->setCurrentIndex(0);
    // Only meaningful while Region is armed — a shape picker for a mode you are
    // not in is a control that does nothing.
    m_regionShapeStrip->setVisible(false);
    layout->addWidget(m_regionShapeStrip);

    // Dropped whole, not wrapped or cut to "c…", when the window is narrow: the hint is the
    // first thing to go (its tooltip and the in-view prompt keep the text).
    auto *modeHint = new ElidedLabel(row);
    modeHint->setWholeOrNothing(true);
    m_modeHint = modeHint;
    m_modeHint->setStyleSheet(
            QStringLiteral("color:%1; font-family:'JetBrains Mono','SF Mono',monospace;"
                           "font-size:10px;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
    layout->addWidget(m_modeHint, 1);

    QObject::connect(m_modeStrip, &SegmentedToggle::currentIndexChanged, this,
                     [this](int index) {
                         if (m_syncingModeStrip)
                             return;
                         this->applyViewerMode(static_cast<ViewerMode>(index));
                     });
    QObject::connect(m_regionShapeStrip, &SegmentedToggle::currentIndexChanged, this,
                     [this](int index) {
                         if (m_syncingModeStrip)
                             return;
                         static const RegionMode shapes[] = {
                             RegionMode::Box, RegionMode::Circle,
                             RegionMode::Polygon, RegionMode::Annulus,
                             RegionMode::Point, RegionMode::Line, RegionMode::Polyline,
                         };
                         if (index < 0 || index >= 7)
                             return;
                         m_lastRegionShape = shapes[index];
                         this->applyViewerMode(ViewerMode::Region);
                     });

    m_escapeShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    m_escapeShortcut->setContext(Qt::WindowShortcut);
    m_escapeShortcut->setEnabled(false);
    QObject::connect(m_escapeShortcut, &QShortcut::activated, this,
                     [this]() { this->cancelPendingPlacement(); });
    // Esc follows the focus: a text field takes it, the image gives it to the tool.
    QObject::connect(qApp, &QApplication::focusChanged, this,
                     [this](QWidget *, QWidget *) { this->updateEscapeShortcut(); });

    this->syncModeStrip();
}

QList<std::pair<double, double>> vtkWindowImage::layerLabelRanges() const
{
    QList<std::pair<double, double>> ranges;
    for (int row = 0; this->layers && row < this->layers->rowCount(); ++row) {
        if (auto *lut = this->layers->getLookupTable(row)) {
            const double *range = lut->GetRange();
            if (range && range[1] > range[0])
                ranges.append({ range[0], range[1] });
        }
    }
    return ranges;
}

void vtkWindowImage::refreshBarLabelRoom()
{
    if (m_barLabelRoomPending)
        return;
    m_barLabelRoomPending = true;
    // After the model's change is done: a layer's table gets its range a moment after its row.
    QTimer::singleShot(0, this, [this]() {
        m_barLabelRoomPending = false;
        const auto ranges = this->layerLabelRanges();
        if (ranges == m_barLabelRanges || !this->colourBar)
            return;
        m_barLabelRanges = ranges;
        this->colourBar->refresh();
    });
}

vtkWindowImage::ViewerMode vtkWindowImage::currentViewerMode() const
{
    // The precedence lives in ViewerModeState.h, where it can be tested without
    // a window: what to show when the four flags somehow disagree is exactly
    // the part that goes wrong silently.
    const auto kind = visivo::viewerModeFor(
            this->regionMode != RegionMode::None,
            this->m_measMode != MeasurementMode::None,
            this->m_annotPlaceMode != AnnotPlaceMode::None,
            this->probeModeActive);
    return static_cast<ViewerMode>(static_cast<int>(kind));
}

void vtkWindowImage::updateEscapeShortcut()
{
    if (!m_escapeShortcut)
        return;
    // Esc ends a placement or any armed tool but the probe; off otherwise so it keeps its
    // other uses. Off too while a text field of the window has the focus: there Esc belongs to
    // the field (cancel an edit), not to the tool.
    visivo::PointerTool armed{};
    const bool haveTool = this->armedPointerTool(&armed);
    const QWidget *focus = QApplication::focusWidget();
    const bool typing = focus && (qobject_cast<const QLineEdit *>(focus)
                                  || qobject_cast<const QAbstractSpinBox *>(focus)
                                  || qobject_cast<const QTextEdit *>(focus)
                                  || qobject_cast<const QPlainTextEdit *>(focus))
            && this->isAncestorOf(focus);
    m_escapeShortcut->setEnabled(
            !typing
            && (this->m_annotPlaceMode != AnnotPlaceMode::None
                || this->m_measMode != MeasurementMode::None
                || (haveTool && visivo::pointerToolCancelsOnEsc(armed))));
}

bool vtkWindowImage::armedPointerTool(visivo::PointerTool *tool) const
{
    using visivo::PointerTool;
    const auto report = [tool](PointerTool found) {
        if (tool)
            *tool = found;
        return true;
    };
    // The pick takes the pointer over everything; Profile is the line or polyline it draws.
    for (const QAction *pick : { m_actVlkbSources.data(), m_actVlkbFilaments.data(),
                                 m_actVlkbBubbles.data() })
        if (pick && pick->isChecked())
            return report(PointerTool::VlkbPick);
    if (m_actPathProfile && m_actPathProfile->isChecked()
        && (this->regionMode == RegionMode::Line || this->regionMode == RegionMode::Polyline))
        return report(this->regionMode == RegionMode::Polyline ? PointerTool::ProfilePath
                                                               : PointerTool::ProfileLine);
    switch (this->regionMode) {
    case RegionMode::Box:      return report(PointerTool::Box);
    case RegionMode::Circle:   return report(PointerTool::Circle);
    case RegionMode::Polygon:  return report(PointerTool::Polygon);
    case RegionMode::Annulus:  return report(PointerTool::Annulus);
    case RegionMode::Point:    return report(PointerTool::Point);
    case RegionMode::Line:     return report(PointerTool::Line);
    case RegionMode::Polyline: return report(PointerTool::Polyline);
    case RegionMode::None:     break;
    }
    if (this->probeModeActive)
        return report(PointerTool::Probe);
    return false;
}

void vtkWindowImage::applyViewerMode(ViewerMode mode)
{
    // Everything goes through the existing actions rather than through the
    // setters: the actions carry the checked state the menu draws, and the
    // setters are what they call. Driving the actions keeps both surfaces in
    // agreement for free.
    const auto uncheck = [](QAction *action) {
        if (action && action->isChecked())
            action->setChecked(false);
    };

    if (mode != ViewerMode::Region) {
        uncheck(this->actionBoxRegion);
        uncheck(this->actionCircleRegion);
        uncheck(this->actionPolygonRegion);
        uncheck(this->actionAnnulusRegion);
        uncheck(this->actionPointRegion);
        uncheck(this->actionLineRegion);
        uncheck(this->actionPolylineRegion);
    }
    if (mode != ViewerMode::Ruler) {
        uncheck(this->m_actRuler);
        uncheck(this->m_actAngle);
    }
    if (mode != ViewerMode::Probe)
        uncheck(ui->actionProfile);
    if (mode != ViewerMode::Annotate && this->m_annotPlaceMode != AnnotPlaceMode::None) {
        // An annotation waiting to be placed is armed state like any other: it
        // holds the next click. Leaving it pending means the strip says Pan
        // while the image is still waiting to receive text.
        this->cancelAnnotationPlacement();
    }

    switch (mode) {
    case ViewerMode::Pan:
        this->disarmDrawingTools();   // the one armed tool of the pointer group, whichever it is
        break;
    case ViewerMode::Probe:
        if (ui->actionProfile)
            ui->actionProfile->setChecked(true);
        break;
    case ViewerMode::Region: {
        QAction *shape = nullptr;
        switch (m_lastRegionShape) {
        case RegionMode::Circle:  shape = this->actionCircleRegion;  break;
        case RegionMode::Polygon: shape = this->actionPolygonRegion; break;
        case RegionMode::Annulus: shape = this->actionAnnulusRegion; break;
        case RegionMode::Point:   shape = this->actionPointRegion;   break;
        case RegionMode::Line:    shape = this->actionLineRegion;    break;
        case RegionMode::Polyline: shape = this->actionPolylineRegion; break;
        case RegionMode::Box:
        case RegionMode::None:    shape = this->actionBoxRegion;     break;
        }
        // Between the line and the polyline the exclusive action group unchecks the old
        // shape before the new one is checked, and for that instant no region mode is
        // armed. With Profile on that is not "another mode started": it is Profile's
        // own drawing tool changing shape, so it stays on and follows the shape.
        const bool profileShape = m_lastRegionShape == RegionMode::Line
                || m_lastRegionShape == RegionMode::Polyline;
        const bool profileOn = m_actPathProfile && m_actPathProfile->isChecked();
        const QScopeGuard done([this]() { m_profileArming = false; });
        if (profileOn && profileShape)
            m_profileArming = true;
        if (shape && !shape->isChecked())
            shape->setChecked(true);
        break;
    }
    case ViewerMode::Ruler:
        if (m_actRuler && !m_actRuler->isChecked())
            m_actRuler->setChecked(true);
        break;
    case ViewerMode::Annotate:
        // Placing an annotation needs its text first, so this opens the same
        // dialog the menu entry does; the mode begins when it is accepted.
        this->addTextAnnotation();
        break;
    }

    this->syncModeStrip();
}

void vtkWindowImage::syncModeStrip()
{
    this->syncProfileTool();
    this->updateViewHint();
    this->updateEscapeShortcut();
    visivo::PointerTool armed{};
    const bool haveTool = this->armedPointerTool(&armed);
    if (!m_modeStrip)
        return;
    const ViewerMode mode = this->currentViewerMode();

    m_syncingModeStrip = true;
    m_modeStrip->setCurrentIndex(static_cast<int>(mode));
    m_modeStrip->setItemLabel(static_cast<int>(ViewerMode::Ruler),
                              this->m_measMode == MeasurementMode::Angle ? u"Angle"_s : u"Ruler"_s);
    if (m_regionShapeStrip) {
        m_regionShapeStrip->setVisible(mode == ViewerMode::Region);
        int shapeIndex = 0;
        switch (this->regionMode) {
        case RegionMode::Circle:  shapeIndex = 1; break;
        case RegionMode::Polygon: shapeIndex = 2; break;
        case RegionMode::Annulus: shapeIndex = 3; break;
        case RegionMode::Point:   shapeIndex = 4; break;
        case RegionMode::Line:    shapeIndex = 5; break;
        case RegionMode::Polyline: shapeIndex = 6; break;
        case RegionMode::Box:
        case RegionMode::None:    shapeIndex = 0; break;
        }
        if (this->regionMode != RegionMode::None) {
            m_lastRegionShape = this->regionMode;
            m_regionShapeStrip->setCurrentIndex(shapeIndex);
        }
    }
    m_syncingModeStrip = false;

    if (!m_modeHint)
        return;
    // The hint is elided in a narrow window; the tooltip carries it whole.
    const auto showHint = [this](const QString &text, const QString &full = QString()) {
        m_modeHint->setText(text);
        m_modeHint->setToolTip(full.isEmpty() ? text : full);
    };
    // The hint of an armed tool comes from one table (ViewerModeState.h), the same text the
    // prompt over the image shows.
    // The strip is short; the tooltip has the whole line, as the prompt over the image does.
    const auto showToolHint = [&]() {
        const QString text = visivo::pointerToolHint(armed);
        showHint(visivo::pointerToolShortHint(armed),
                 visivo::pointerToolCancelsOnEsc(armed) ? text + u" \u00b7 Esc cancels"_s : text);
    };
    switch (mode) {
    case ViewerMode::Pan:
        // The VLKB pick has no segment of its own: the strip rests on Pan and says what it asks.
        if (haveTool && armed == visivo::PointerTool::VlkbPick)
            showToolHint();
        else
            showHint(u"drag: colour range"_s,
                     u"drag: colour range · shift-drag / middle-drag: pan · wheel: zoom"_s);
        break;
    case ViewerMode::Probe:
        if (haveTool)
            showToolHint();
        else
            showHint(visivo::pointerToolShortHint(visivo::PointerTool::Probe),
                     visivo::pointerToolHint(visivo::PointerTool::Probe));
        break;
    case ViewerMode::Region:
        if (haveTool)
            showToolHint();
        else
            showHint(u"drag"_s, u"drag on the image"_s);
        break;
    case ViewerMode::Ruler:
        // Ruler and Angle share the segment; the hint names the point that is next.
        showHint(this->placementHint() + u" · Esc cancels"_s);
        break;
    case ViewerMode::Annotate:
        showHint(this->placementHint() + u" · Esc cancels"_s);
        break;
    }
}


// ── The overlays block ───────────────────────────────────────────────────────
//
// Four things can be drawn on top of the image, and each was switched somewhere
// else: catalogue sources and their labels in Tools, polarisation vectors in
// Tools, the WCS grid in View, and annotations nowhere — they could be added and
// cleared, never hidden. None of the four said how many objects were up there,
// so "is that everything?" had no answer short of exporting the catalogue.
//
// The rows are checkboxes over the SAME QActions, not a second set of state:
// toggling from the menu moves the row and vice versa, and the counts come from
// the window's own vectors.

void vtkWindowImage::setupOverlaysBlock()
{
    // A section like the others of the left dock (#684).
    auto *block = new visivo::dock::CollapsibleSection(u"OVERLAYS"_s, true, false, this);
    auto *layout = block->contentLayout();
    layout->setSpacing(4);

    // Each row is a checkbox plus a right-aligned count. The count is the part
    // that did not exist anywhere before.
    const auto addRow = [this, block, layout](const QString &text,
                                              const QString &toolTip) -> QCheckBox * {
        auto *row = new QWidget(block);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(8);
        auto *box = new QCheckBox(text, row);
        box->setToolTip(toolTip);
        rowLayout->addWidget(box, 1);
        auto *count = new QLabel(QString(), row);
        count->setStyleSheet(
                QStringLiteral("color:%1; font-family:'JetBrains Mono','SF Mono',monospace;"
                               "font-size:10px;")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        rowLayout->addWidget(count, 0);
        layout->addWidget(row);
        m_overlayCounts.insert(box, count);
        return box;
    };

    m_overlayCatalogue = addRow(u"Catalogue sources"_s,
                                u"The selected catalogue overlay (each one is a row of Session Data)."_s);
    m_overlayLabels = addRow(u"Source labels"_s,
                             u"Names beside the sources of the selected catalogue overlay."_s);
    m_overlayPolVectors = addRow(u"Polarisation vectors"_s,
                                 u"Vectors computed from the Stokes companions."_s);
    m_overlayWcsGrid = addRow(u"WCS axes"_s, u"Coordinate ticks around the image."_s);
    m_overlayAnnotations = addRow(u"Annotations"_s, u"Text and arrows you placed."_s);

    // Each checkbox drives the action that already owns the behaviour; the
    // action's own toggled() brings the row back in step, whichever surface
    // started it. m_syncingOverlays keeps the two from echoing.
    const auto bind = [this](QCheckBox *box, QAction *action) {
        if (!box || !action)
            return;
        QObject::connect(box, &QCheckBox::toggled, this, [this, action](bool on) {
            if (m_syncingOverlays)
                return;
            if (action->isChecked() != on)
                action->setChecked(on);
        });
        QObject::connect(action, &QAction::toggled, this,
                         [this]() { this->refreshOverlaysBlock(); });
        QObject::connect(action, &QAction::changed, this,
                         [this]() { this->refreshOverlaysBlock(); });
    };
    bind(m_overlayCatalogue, this->actionShowCatalogueOverlay);
    bind(m_overlayLabels, this->actionShowCatalogueLabels);
    bind(m_overlayPolVectors, this->m_actTogglePolVecs);
    bind(m_overlayWcsGrid, this->actionShowWcsAxes);

    // Annotations had no visibility toggle at all — this is the one place it
    // exists, so the checkbox owns it rather than mirroring an action.
    QObject::connect(m_overlayAnnotations, &QCheckBox::toggled, this, [this](bool on) {
        if (m_syncingOverlays)
            return;
        this->setAnnotationsVisible(on);
    });

    m_overlaysBlock = block;
    this->refreshOverlaysBlock();
}

void vtkWindowImage::styleLayerDock()
{
    // The left dock page of this window, from the UI file, in the one style of
    // both docks (#684): collapsible sections (CollapsibleSection), label-column
    // rows (makeKeyValueRow) and the shared field size (fitControlsToColumn, done
    // by addSessionLayers). The widgets are the same ones; only their frame is.
    using visivo::dock::CollapsibleSection;
    using visivo::dock::makeKeyValueRow;
    auto *page = qobject_cast<QVBoxLayout *>(ui->pageLayer ? ui->pageLayer->layout() : nullptr);
    auto *frameLayout = qobject_cast<QVBoxLayout *>(ui->frameLayerControls->layout());
    if (!page || !frameLayout)
        return;
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(0);

    // LAYER SETTINGS: the layer these controls edit, its colour map and opacity.
    auto *settings = new CollapsibleSection(u"LAYER SETTINGS"_s, true, false, ui->pageLayer);
    page->removeWidget(ui->labelLayerHdr);
    ui->labelLayerHdr->setStyleSheet(
            QStringLiteral("color:%1; font-family:'Lato'; font-size:11px; font-weight:600;")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurface())));
    // The layer's name elides to the column (its own text logic keeps it short);
    // the label may be narrower than that text, so it never widens the dock.
    ui->labelLayerHdr->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    settings->contentLayout()->addWidget(ui->labelLayerHdr);

    frameLayout->setContentsMargins(0, 0, 0, 0);
    frameLayout->setSpacing(6);
    // The colour map and its editor: one value of one row.
    if (ui->hboxColorMap) {
        ui->hboxColorMap->removeWidget(ui->comboLut);
        ui->hboxColorMap->removeWidget(ui->btnLutEdit);
        ui->labelColorMap->hide();
        frameLayout->removeItem(ui->hboxColorMap);
        delete ui->hboxColorMap;
        ui->hboxColorMap = nullptr;
    }
    // The names shown whole: the dock's field shrink would leave "Ini" of
    // "Inferno", and the combo's own style is the one of the cube window's.
    visivo::dock::styleColourMapCombo(ui->comboLut);
    visivo::dock::styleLinkButton(ui->btnLutEdit);
    ui->btnLutEdit->setFixedHeight(visivo::dock::kFieldHeight);
    QWidget *mapValue = visivo::dock::makeValueWithAction(ui->comboLut, ui->btnLutEdit,
                                                          ui->frameLayerControls);
    frameLayout->insertWidget(0, makeKeyValueRow(u"Colour map"_s, mapValue, ui->frameLayerControls));
    frameLayout->removeWidget(ui->sliderOpacity);
    ui->sliderOpacity->setProperty("inspectorFillRow", true);
    frameLayout->addWidget(makeKeyValueRow(u"Opacity"_s, ui->sliderOpacity, ui->frameLayerControls));
    page->removeWidget(ui->frameLayerControls);
    settings->contentLayout()->addWidget(ui->frameLayerControls);
    page->addWidget(settings);

    // LAYERS: the list, with what adds one and what blends them.
    auto *layers = new CollapsibleSection(u"LAYERS"_s, true, false, ui->pageLayer);
    ui->labelLayerListHdr->hide();   // the section's header says it
    // The old header row held only that label (and a Remove button, now the context menu
    // and Delete), so it is dropped instead of leaving an empty row above Compare.
    page->removeItem(ui->hboxLayerListHdr);
    delete ui->hboxLayerListHdr;
    ui->hboxLayerListHdr = nullptr;
    // How the layers are compared (#577, #48, #860): Overlay, Blend, Swipe or Step in
    // one control, with the controls of the mode that is on under it. Swipe's two layers
    // are picked on their cards.
    if (QWidget *compareRow = this->buildCompareRow(layers))
        layers->contentLayout()->addWidget(compareRow);
    // Panels (#48): the window cut into a grid, one layer in each. Chosen in the strip above
    // the image (and the View / Tools menus), not here: like the cube's panes.
    this->setupLayerPanels();
    page->removeWidget(ui->listLayer);
    ui->listLayer->setMinimumHeight(110);
    layers->contentLayout()->addWidget(ui->listLayer);
    page->removeWidget(ui->btnAddLayer);
    layers->contentLayout()->addWidget(ui->btnAddLayer);
    page->addWidget(layers);

    // UNITS: the brightness unit of the image, when it can be shown in another (#582).
    this->addBrightnessDisplaySection(page);
}

void vtkWindowImage::refreshOverlaysBlock()
{
    if (!m_overlaysBlock)
        return;
    m_syncingOverlays = true;

    const auto sync = [this](QCheckBox *box, QAction *action, int count) {
        if (!box)
            return;
        if (action) {
            box->setChecked(action->isChecked());
            // An overlay that has nothing loaded cannot be switched on, and the
            // row says so rather than failing silently when clicked.
            box->setEnabled(action->isEnabled());
        }
        if (QLabel *label = m_overlayCounts.value(box))
            label->setText(count >= 0 ? QString::number(count) : QString());
    };

    const CatalogueOverlayLayer *activeOverlay = this->activeCatalogue();
    const int sources = activeOverlay ? activeOverlay->sourceCount() : 0;
    sync(m_overlayCatalogue, this->actionShowCatalogueOverlay, sources);
    // No count on the labels row: there is one label per source, so repeating
    // the number says nothing the row above did not already say.
    sync(m_overlayLabels, this->actionShowCatalogueLabels, -1);
    sync(m_overlayPolVectors, this->m_actTogglePolVecs,
         static_cast<int>(m_polVecCells->GetNumberOfCells()));
    sync(m_overlayWcsGrid, this->actionShowWcsAxes, -1);

    if (m_overlayAnnotations) {
        m_overlayAnnotations->setChecked(m_annotationsVisible);
        m_overlayAnnotations->setEnabled(!m_annotations.empty());
        if (QLabel *label = m_overlayCounts.value(m_overlayAnnotations))
            label->setText(QString::number(m_annotations.size()));
    }

    m_syncingOverlays = false;
    // The same state, as rows of Session Data (#861).
    this->refreshOverlayRows();
}

void vtkWindowImage::setAnnotationsVisible(bool visible)
{
    m_annotationsVisible = visible;
    // A row hidden in Session Data stays hidden when the whole set is shown again.
    for (std::size_t i = 0; i < m_annotations.size() && i < m_annotTextActors.size(); ++i) {
        const bool show = visible && m_annotations[i].visible;
        if (m_annotTextActors[i])
            m_annotTextActors[i]->SetVisibility(show);
        if (i < m_annotArrowActors.size() && m_annotArrowActors[i])
            m_annotArrowActors[i]->SetVisibility(show);
    }
    if (ui->vtk && ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
    this->refreshOverlaysBlock();
}


void vtkWindowImage::setupInspector()
{
    if (!this->m_workspaceChrome)
        return;
    InspectorPanel *panel = this->m_workspaceChrome->installInspectorDock();
    if (!panel)
        return;

    // The same sections as the cube window's Properties tab (#684): the identity
    // rows, then DATASET, LAYER and WCS, each collapsible.
    panel->setProperties({
            { u"Dataset"_s, visivo::datasetDisplayName(this->filepath) },
            { u"Type"_s, u"IMAGE"_s },
    });
    panel->addPropertyCaption(u"DATASET"_s);
    panel->addPropertyRow(u"Path"_s, visivo::datasetPathLabel(this->filepath));
    panel->addPropertyRow(u"Session"_s, this->remoteSessionId);
    panel->addPropertyRow(u"Backend"_s, this->remoteBackendUrl);
    m_unitControl = new DatasetUnitControl();
    m_unitControl->setDataset(this->remoteBackendUrl, this->remoteBackendToken,
                              this->remoteDatasetId);
    m_unitValueLabel = m_unitControl->label();
    panel->addPropertyRow(u"Unit"_s, m_unitControl.data());
    connect(m_unitControl, &DatasetUnitControl::unitChanged, this,
            [this](const QString &unit, const QString &note, const QString &source) {
                this->setIntensityUnit(unit, note, source);
            });
    m_beamControl = new DatasetBeamControl();
    m_beamControl->setDataset(this->remoteBackendUrl, this->remoteBackendToken,
                              this->remoteDatasetId);
    panel->addPropertyRow(u"Beam"_s, m_beamControl.data());
    connect(m_beamControl, &DatasetBeamControl::beamChanged, this,
            [this](double majorDeg, double minorDeg, double paDeg, const QString &source) {
                m_beamSource = source;
                this->setBeamInfo(majorDeg, minorDeg, paDeg);
                if (ui->vtk && ui->vtk->renderWindow())
                    ui->vtk->renderWindow()->Render();
            });
    this->refreshUnitAndBeamRows();
    // Migrate the former rail pages (layers, catalogue, info/stats) here.
    // Design #1d: layer/catalogue (view) controls live in the LEFT column's
    // LAYERS block; only info/stats stays in the Inspector Properties.
    // The overlays go under the layer list, in the same column: what is drawn
    // over the image belongs next to what the image is made of.
    this->setupOverlaysBlock();
    // The sections and rows of the cube window's left dock, on the same widgets.
    this->styleLayerDock();
    if (m_overlaysBlock && ui->pageLayer && ui->pageLayer->layout()) {
        ui->pageLayer->layout()->addWidget(m_overlaysBlock);
        static_cast<QVBoxLayout *>(ui->pageLayer->layout())->addStretch(1);
    }
    if (this->m_inspectorPageLayer)     this->m_workspaceChrome->addSessionLayers(this->m_inspectorPageLayer);
    // No catalogue block in the left column any more: its two buttons were tools
    // and moved to the tool table. The page stays parked with the others.
    if (this->m_inspectorPageCatalogue) {
        this->m_inspectorPageCatalogue->setParent(panel);
        this->m_inspectorPageCatalogue->hide();
    }
    // Contour settings are a TOOL's parameters, not a permanent view control:
    // they are built here, parked hidden, and mounted in the Inspector's
    // Parameters tab while the tool is on (setContoursVisible). One place for
    // every tool's settings, instead of a block that sits in the dock whether or
    // not anything is using it.
    m_contourSettingsBlock = this->buildContourControlsBlock();
    if (m_contourSettingsBlock) {
        m_contourSettingsBlock->setParent(panel);
        m_contourSettingsBlock->hide();
    }
    m_polVecSettingsBlock = this->buildPolVectorSettingsBlock();
    if (m_polVecSettingsBlock) {
        m_polVecSettingsBlock->setParent(panel);
        m_polVecSettingsBlock->hide();
    }
    if (this->m_inspectorPageInfo) {
        panel->addPropertyCaption(u"LAYER"_s);
        panel->addPropertiesSection(this->m_inspectorPageInfo);
    }
    if (this->m_inspectorPageWcs) {
        panel->addPropertyCaption(u"WCS"_s);
        panel->addPropertiesSection(this->m_inspectorPageWcs);
    }
    // Re-home the kept-alive Tools page as a HIDDEN child of the inspector (not a
    // free child of the QMainWindow, where it could paint over the left dock).
    if (this->m_orphanToolsPage) {
        this->m_orphanToolsPage->setParent(panel);
        this->m_orphanToolsPage->hide();
    }

    // Scientific-copilot tab, wired so its visualisation actions reach this image
    // viewer (only for a remote/server-backed dataset).
    if (!this->remoteBackendUrl.isEmpty()) {
        AssistantPanel *copilot = this->m_workspaceChrome->installCopilot(
                this->remoteBackendUrl, this->remoteBackendToken, this->remoteDatasetId);
        if (copilot) {
            CopilotActionRouter::instance()->registerTarget(
                    this->remoteDatasetId, this,
                    [this](const QList<QJsonObject> &acts) { this->applyCopilotActions(acts); },
                    [this]() { this->undoCopilotActions(); });
            copilot->setSuggestions({
                    u"What are the image statistics?"_s,
                    u"Measure the flux at RA 10.0 Dec 20.0"_s,
                    u"Fit the source at RA 10.0 Dec 20.0"_s,
                    u"Show it in log scale"_s });
        }
    }

    // View → "Inspector Panel" expands/collapses the dock (never setVisible, which
    // would hide the rail to 0 px and bypass the collapse state — §4.1).
    if (this->actionShowControlsSidebar && this->m_workspaceChrome) {
        QObject::connect(this->actionShowControlsSidebar, &QAction::toggled, this,
                         [this](bool checked) {
                             if (this->m_workspaceChrome)
                                 this->m_workspaceChrome->setInspectorCollapsed(!checked);
                         });
        QObject::connect(this->m_workspaceChrome, &WorkspaceChrome::dockCollapseChanged, this,
                         [this]() {
                             if (!this->m_workspaceChrome)
                                 return;
                             QSignalBlocker b(this->actionShowControlsSidebar);
                             this->actionShowControlsSidebar->setChecked(
                                     !this->m_workspaceChrome->inspectorCollapsed());
                         });
        QSignalBlocker b(this->actionShowControlsSidebar);
        this->actionShowControlsSidebar->setChecked(
                !this->m_workspaceChrome->inspectorCollapsed());
    }

    // Two tools that used to live only in the Data Hub's Science menu, where
    // they ran against whatever dataset had been opened last. They take a
    // single 2-D map, which is exactly what this window shows, so they belong
    // here and the host resolves them against THIS window's dataset.
    // Both surfaces, like every other tool in this window: the Tools menu is
    // where the user guide sends people, and the Inspector list is where they
    // browse. Adding them only to the Inspector made the documented menu route
    // a dead end.
    // The Blend mode and colour by wavelength built on it (issues #45, #881).
    if (!this->m_blend)
        this->setupLayerBlend();
    if (!this->m_actPublicationFigure) {
        this->m_actPublicationFigure = ui->menuTools->addAction(u"Publication Figure…"_s);
        this->m_actPublicationFigure->setToolTip(
                u"Render this map as a publication-ready PNG (WCS grid, colorbar, "
                u"stretch and colormap of your choice)."_s);
        QObject::connect(this->m_actPublicationFigure, &QAction::triggered, this,
                         [this]() { emit this->publicationFigureRequested(); });
    }
    if (!this->m_actImageQuality) {
        this->m_actImageQuality = ui->menuTools->addAction(u"Image Quality / Artifacts"_s);
        this->m_actImageQuality->setToolTip(
                u"Report blanked fraction, dynamic range, noise and artefact "
                u"indicators for this map."_s);
        QObject::connect(this->m_actImageQuality, &QAction::triggered, this,
                         [this]() { emit this->imageQualityRequested(); });
    }
    if (!this->m_actLteCo) {
        this->m_actLteCo = ui->menuTools->addAction(u"CO Isotopologues (LTE)…"_s);
        this->m_actLteCo->setToolTip(
                u"Optical depth, T_ex, column densities, N(H₂) and mass from ¹³CO and C¹⁸O "
                u"(optionally ¹²CO) open in this session, per region and as maps. Settings in "
                u"Inspector ▸ Parameters."_s);
        this->m_lteGate = new LteInputGate(this->m_actLteCo, this);   // greyed until two inputs
        this->setupLteTool();
    }

    // Every tool, from the one table, on both surfaces — the same treatment the
    // cube viewer got and for the same reason: this list held eleven entries
    // chosen by hand out of thirty-four, so two thirds of the window's tools
    // existed only in the Tools menu, which was itself one flat run of
    // thirty-four items.
    const auto add = [panel](const QString &grp, const QString &label, QAction *a) {
        if (a) panel->addTool(grp, label, a);
    };
    for (const ImageTool &t : imageTools())
        add(t.group, t.action->text().remove(u'&'), t.action);

    // …and the menu itself, regrouped from that table.
    regroupImageToolsMenu();
    this->refreshDataNeedGates();


    // Single-view window: no pane grid / Linked (those live in the cube's centre
    // toolbar, not the image viewer).

    // Belt-and-suspenders: neutralise any stray direct-child widget painting at (0,0).
    this->parkOrphanDirectChildren();
}

void vtkWindowImage::claimToolSettings(const QString &toolName, QWidget *settings)
{
    m_toolSettings.claim(toolName, settings, /*reveal=*/true);
}

void vtkWindowImage::releaseToolSettings(const QString &toolName)
{
    m_toolSettings.release(toolName);
}

void vtkWindowImage::refreshToolSettingsPanel(bool reveal)
{
    m_toolSettings.refresh(reveal);
}

void vtkWindowImage::mountToolBlock(const QString &toolName, QWidget *block)
{
    if (!block)
        return;
    if (m_workspaceChrome && m_workspaceChrome->inspectorPanel()) {
        this->claimToolSettings(toolName, block);
        return;
    }
    // No Inspector: the block opens as a small tool window of its own rather
    // than leaving the tool with nowhere to show.
    block->setParent(this, Qt::Tool);
    block->show();
    block->raise();
}

void vtkWindowImage::unmountToolBlock(const QString &toolName, QWidget *block)
{
    this->releaseToolSettings(toolName);
    this->refreshToolSettingsPanel(/*reveal=*/false);
    if (block && !(m_workspaceChrome && m_workspaceChrome->inspectorPanel()))
        block->hide();
}

QWidget *vtkWindowImage::buildPolVectorSettingsBlock()
{
    auto *page = new QWidget;
    auto *form = new QFormLayout(page);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(4);

    auto *gridSpin = new QSpinBox(page);
    gridSpin->setRange(2, 200);
    gridSpin->setValue(m_polVecGridStep);
    gridSpin->setToolTip(u"One vector every N pixels."_s);
    form->addRow(u"Grid step (px)"_s, gridSpin);
    QObject::connect(gridSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) {
        m_polVecGridStep = v;
        if (m_polVecsVisible)
            rebuildPolarizationVectors();
        if (ui->vtk->renderWindow())
            ui->vtk->renderWindow()->Render();
    });

    auto *snrEdit = new QLineEdit(QString::number(m_polVecSnrMin, 'f', 1), page);
    snrEdit->setValidator(new QDoubleValidator(0.0, 100.0, 2, page));
    snrEdit->setToolTip(u"Draw a vector only where P exceeds this many σ (MAD)."_s);
    form->addRow(u"SNR threshold"_s, snrEdit);
    QObject::connect(snrEdit, &QLineEdit::editingFinished, this, [this, snrEdit]() {
        m_polVecSnrMin = snrEdit->text().toDouble();
        if (m_polVecsVisible)
            rebuildPolarizationVectors();
        if (ui->vtk->renderWindow())
            ui->vtk->renderWindow()->Render();
    });

    auto *scaleSlider = new QSlider(Qt::Horizontal, page);
    scaleSlider->setRange(10, 300);
    scaleSlider->setValue(static_cast<int>(m_polVecScale * 100.0));
    scaleSlider->setToolTip(u"Length of the drawn vectors (display only)."_s);
    form->addRow(u"Length scale"_s, scaleSlider);
    QObject::connect(scaleSlider, &QSlider::valueChanged, this, [this](int v) {
        m_polVecScale = v / 100.0;
        if (m_polVecsVisible)
            rebuildPolarizationVectors();
        if (ui->vtk->renderWindow())
            ui->vtk->renderWindow()->Render();
    });
    return page;
}

QWidget *vtkWindowImage::buildContourControlsBlock()
{
    // The shared block (ContourToolBlock): the check box shows or hides the set
    // that is picked, which for the image's own contours is Tools > Show
    // Contours (it follows, and the other way round, through
    // refreshContourTargets()). The box lists any image layer (it follows the
    // layer list) and the files loaded with Contours of Another Image.
    m_contourBlock = new ContourToolBlock(
            u"Write the contour lines drawn on the image (not the image itself) as a ds9 "
            u"region file (a polygon per line, with its colour and width) or as a table of "
            u"vertices."_s);
    QObject::connect(m_contourBlock, &ContourToolBlock::showToggled, this,
                     &vtkWindowImage::setEditedContoursShown);
    QObject::connect(m_contourBlock, &ContourToolBlock::targetPicked, this,
                     [this]() { showEditedContourSet(); });
    QObject::connect(m_contourBlock, &ContourToolBlock::deleteRequested, this,
                     &vtkWindowImage::deleteEditedContourSet);
    QObject::connect(m_contourBlock, &ContourToolBlock::exportRequested, this,
                     &vtkWindowImage::exportContours);
    m_contourPanel = m_contourBlock->panel();
    QObject::connect(m_contourPanel, &ContourSettingsPanel::changed, this,
                     &vtkWindowImage::onContourPanelChanged);
    QObject::connect(m_contourPanel, &ContourSettingsPanel::estimateRequested, this,
                     &vtkWindowImage::estimateContourNoise);
    m_contourBlock->setShown(m_contoursVisible);
    // The box lists the layers there already are.
    refreshContourTargets();
    return m_contourBlock;
}

QVector<vtkWindowImage::ImageTool> vtkWindowImage::imageTools() const
{
    // Grouped by what the astronomer is trying to DO. Same shape, and the same
    // reasoning, as vtkWindowCube::cubeTools(): one table feeds the Tools menu
    // and Inspector ▸ Analysis, so a tool cannot exist on one surface and not
    // the other. No labels here — each QAction carries its own text.
    const auto *self = this;
    QVector<ImageTool> t;
    // Every tool says what it does with its switch once it has done its job (ToolRole): the one
    // rule for "does it stay on after its result", shared with the cube window.
    using ToolRole = ToolRowText::ToolRole;
    // The table is read-only, but the compute group is a child of the window and made on first use.
    QObject *window = const_cast<QObject *>(static_cast<const QObject *>(this));
    const auto add = [&t, window](const QString &g, QAction *a, ToolRole role) {
        if (!a)
            return;
        ToolRowText::declareRole(window, a, role);   // a compute tool joins the one-at-a-time group (#1029)
        Q_ASSERT_X(role != ToolRole::Compute || a->property(ToolRowText::kPanelToolProperty).toBool(),
                   "imageTools", "a Compute tool is a panel tool (ToolRowText::markPanelTool)");
        t.append({ g, a });
    };

    add(u"Spectral"_s, self->actionExtractSpectrum, ToolRole::Command);
    add(u"Spectral"_s, self->m_actLteCo, ToolRole::Compute);

    add(u"Regions"_s, self->actionBoxRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionCircleRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionPolygonRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionAnnulusRegion, ToolRole::Pointer);
    add(u"Regions"_s, self->actionPointRegion, ToolRole::Pointer);
    // Line, polyline and the path profile are ONE tool, Profile, under Measure (#860).
    add(u"Regions"_s, self->m_actEstimateNoise, ToolRole::Command);
    // Undo, Redo, Delete and Region Properties are in the Edit menu; Analyse is the region's
    // right-click menu (#860, #947): they edit the regions, they are not analysis tools.
    add(u"Regions"_s, self->m_actHiDistance, ToolRole::Mode);
    add(u"Regions"_s, self->m_actImportRegions, ToolRole::Command);
    add(u"Regions"_s, self->m_actExportRegions, ToolRole::Command);

    // Issue #522: the regions and the PV path of this image go to the linked cube.
    add(u"Regions"_s, self->m_actSendSelectedRegion, ToolRole::Command);
    add(u"Regions"_s, self->m_actSendAllRegions, ToolRole::Command);
    add(u"Regions"_s, self->m_actExtractPvInCube, ToolRole::Command);

    // Link Views is the Linked button of the image toolbar, as in the cube window (#860).

    add(u"Catalogue"_s, self->actionLoadCatalogueOverlay, ToolRole::Command);
    add(u"Catalogue"_s, self->actionCrossmatch, ToolRole::Command);
    add(u"Catalogue"_s, self->actionShowCatalogueOverlay, ToolRole::Mode);
    add(u"Catalogue"_s, self->actionShowCatalogueLabels, ToolRole::Mode);
    add(u"Catalogue"_s, self->actionClearCatalogueOverlay, ToolRole::Command);
    add(u"Catalogue"_s, self->actionClearAllCatalogueOverlays, ToolRole::Command);
    add(u"Catalogue"_s, self->m_actVlkbSources, ToolRole::Gesture);
    add(u"Catalogue"_s, self->m_actVlkbFilaments, ToolRole::Gesture);
    add(u"Catalogue"_s, self->m_actVlkbBubbles, ToolRole::Gesture);
    add(u"Catalogue"_s, self->m_actVlkbQuery, ToolRole::Command);
    add(u"Catalogue"_s, self->m_actExportCatalogue, ToolRole::Command);

    add(u"Contours"_s, self->m_actToggleContours, ToolRole::Mode);
    add(u"Contours"_s, self->m_actLoadExternalContour, ToolRole::Command);
    add(u"Contours"_s, self->m_actClearAllContours, ToolRole::Command);
    add(u"Contours"_s, self->m_actExportContours, ToolRole::Command);

    // The pixel probe / profile crosshair. It was on neither surface after the
    // regroup - only on the Tools page the Analysis tab superseded, which is
    // never shown - so the tool existed with no way to reach it.
    add(u"Measure"_s, self->ui->actionProfile, ToolRole::Pointer);
    add(u"Measure"_s, self->m_actPathProfile, ToolRole::Mode);
    add(u"Measure"_s, self->m_actRuler, ToolRole::Pointer);
    add(u"Measure"_s, self->m_actAngle, ToolRole::Pointer);
    add(u"Measure"_s, self->m_actClearAllMeas, ToolRole::Command);

    add(u"Statistics"_s, self->m_actHistogram, ToolRole::Command);
    // Issue #493: Gaussian components fitted to a region (position, size, flux).
    add(u"Statistics"_s, self->m_actImageFit, ToolRole::Compute);

    // Issue #29: the two map-texture tools, which were reachable only through
    // the Copilot. Settings in Inspector > Parameters, results as products.
    add(u"Structure"_s, self->m_actAngularPower, ToolRole::Compute);
    add(u"Structure"_s, self->m_actSkeleton, ToolRole::Compute);

    add(u"Annotations"_s, self->m_actAddText, ToolRole::Command);
    add(u"Annotations"_s, self->m_actAddArrow, ToolRole::Command);
    add(u"Annotations"_s, self->m_actClearAnnot, ToolRole::Command);
    add(u"Annotations"_s, self->m_actSaveAnnot, ToolRole::Command);
    add(u"Annotations"_s, self->m_actLoadAnnot, ToolRole::Command);

    add(u"Polarisation"_s, self->m_actLoadStokesCompanions, ToolRole::Command);
    add(u"Polarisation"_s, self->m_actComputeStokesP, ToolRole::Command);
    add(u"Polarisation"_s, self->m_actComputeStokesPA, ToolRole::Command);
    add(u"Polarisation"_s, self->m_actComputeStokesFrac, ToolRole::Command);
    add(u"Polarisation"_s, self->m_actComputeStokesPdebiased, ToolRole::Command);
    add(u"Polarisation"_s, self->m_actComputeSpectralIndex, ToolRole::Command);
    add(u"Polarisation"_s, self->m_actComputeFaradayRM, ToolRole::Command);
    add(u"Polarisation"_s, self->m_actTogglePolVecs, ToolRole::Mode);

    // No Layers group (#860): Step, Swipe and Compare in Panels are in the left dock and the
    // View menu (display, not analysis); Colour by wavelength and Save blend as PNG are the
    // Blend block under the Compare control (and Save is in File > Export).

    add(u"Products"_s, self->m_actPublicationFigure, ToolRole::Command);
    add(u"Products"_s, self->m_actImageQuality, ToolRole::Command);

    add(u"Export"_s, self->m_actFilterFits, ToolRole::Command);
    return t;
}

void vtkWindowImage::makeVlkbPickAction(QAction *action, void (vtkWindowImage::*arm)())
{
    // A pick takes the pointer for a drag, so its button is a tool of the pointer group: checked
    // while the pick is armed, a second click or another tool turns it off (#947).
    visivo::addToPointerGroup(m_pointerGroup, action);
    QObject::connect(action, &QAction::toggled, this, [this, arm](bool on) {
        if (on)
            (this->*arm)();
        else if (this->m_vlkbPressTag)
            this->endVlkbRegionSelect(/*immediate=*/true);
    });
}

void vtkWindowImage::refreshDataNeedGates()
{
    // A time x frequency plane has its own set of tools (setDynamicSpectrumMode).
    if (m_dynamicSpectrumMode)
        return;
    // Tools that place things by sky position need celestial axes in the header; the
    // ones that read the file need it open on a backend. Greyed with the reason, as the
    // linked-cube and polarisation tools are (#858): not a message box after the click.
    const CommandGate::Gate sky = CommandGate::needsSkyAxes(this->remoteHasCelestialAxes());
    for (QAction *a : { this->actionLoadCatalogueOverlay.data(), this->actionCrossmatch.data(),
                        this->m_actVlkbSources.data(), this->m_actVlkbFilaments.data(),
                        this->m_actVlkbBubbles.data(), this->m_actVlkbQuery.data() })
        CommandGate::applyGate(a, sky);
    // A pick cannot arm while a query runs: grey instead of switching the tool in use off
    // through the pointer group and then refusing.
    if (this->m_vlkbCatWatcher.isRunning() && sky.enabled)
        for (QAction *a : { this->m_actVlkbSources.data(), this->m_actVlkbFilaments.data(),
                            this->m_actVlkbBubbles.data() })
            CommandGate::applyGate(a, CommandGate::deny(u"A VLKB query is still running."_s));
    const CommandGate::Gate backend =
            CommandGate::needsBackendDataset(!this->remoteDatasetId.isEmpty());
    for (QAction *a : { this->m_actEstimateNoise.data(), this->m_actImageFit.data() })
        CommandGate::applyGate(a, backend, /*keepOn=*/true);
    // CO Isotopologues also needs two inputs in the session (#885): the gate lists it.
    if (this->m_lteGate) {
        this->m_lteGate->setSession(this->remoteBackendUrl, this->remoteBackendToken,
                                    this->remoteSessionId);
        this->m_lteGate->apply(!this->remoteDatasetId.isEmpty());
    }
    CommandGate::applyGate(this->m_actPathProfile.data(), backend, /*keepOn=*/true);
}

void vtkWindowImage::regroupImageToolsMenu()
{
    if (!ui->menuTools)
        return;
    // Rebuild, never QMenu::clear(): most of these were created by
    // menu->addAction("text"), which parents them to the MENU, and clear()
    // deletes what it owns. Reparent first, then detach one by one. (The cube
    // viewer learned this the same way — see regroupToolsMenu() there.)
    const auto tools = imageTools();
    const auto existing = ui->menuTools->actions();
    for (QAction *a : existing) {
        if (!a)
            continue;
        if (a->parent() == ui->menuTools)
            a->setParent(this);
        ui->menuTools->removeAction(a);
    }

    ui->menuTools->setToolTipsVisible(true);
    QString current;
    QMenu *sub = nullptr;
    for (const ImageTool &t : tools) {
        if (!t.action)
            continue;
        if (t.group != current) {
            current = t.group;
            sub = ui->menuTools->addMenu(current);
            if (sub)
                sub->setToolTipsVisible(true);   // not inherited from the parent
        }
        if (sub)
            sub->addAction(t.action);
    }
}

void vtkWindowImage::parkOrphanDirectChildren()
{
    if (!this->m_hiddenPageHolder)
        return;
    const auto children = this->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
    for (QWidget *w : children) {
        if (w == this->centralWidget() || w == this->m_hiddenPageHolder
            || w == this->menuBar() || w == this->statusBar()
            || qobject_cast<QDockWidget *>(w) || qobject_cast<QToolBar *>(w)
            || w->isWindow())
            continue;
        qWarning().noquote() << QStringLiteral("[workspace] parking orphan direct child: %1 (%2)")
                                        .arg(w->objectName(),
                                             QString::fromLatin1(w->metaObject()->className()));
        w->setParent(this->m_hiddenPageHolder);
        w->hide();
    }
}

void vtkWindowImage::setupSidebar()
{
    // Remove the UI-file sidebar container and replace it with SidebarPanel.
    auto *mainLayout = qobject_cast<QHBoxLayout *>(ui->centralwidget->layout());
    mainLayout->removeWidget(ui->sidebarContainer);
    ui->sidebarContainer->hide();

    // ── Shared style constants (same palette as VBT / catalogue viewers) ──────
    const QString hdrStyle     = VisivoTheme::sidebarHeaderStyleSheet();
    const QString cardStyle    = VisivoTheme::sidebarCardStyleSheet();
    const QString subHdrStyle  = VisivoTheme::sidebarSubHeaderStyleSheet();
    const QString keyStyle     = VisivoTheme::infoKeyStyleSheet();
    const QString valStyle     = VisivoTheme::infoValueStyleSheet();
    const QString toolBtnStyle = VisivoTheme::sidebarToolButtonStyleSheet();

    // ── Page 0: Layer Settings (from UI file) ──────────────────────────────────
    // Apply styles to existing UI-file page widgets (page3D is hidden; not styled)
    for (QLabel *lbl : { ui->labelLayerHdr, ui->labelCatalogueHdr }) {
        lbl->setStyleSheet(hdrStyle);
    }
    for (QLabel *lbl : { ui->labelLayerListHdr }) {
        lbl->setStyleSheet(subHdrStyle);
    }
    for (QFrame *f : { ui->frameLayerControls, ui->frameCatalogueActions }) {
        f->setStyleSheet(cardStyle);
    }

    // ── Page 1: Tools ─────────────────────────────────────────────────────────
    auto *pageTools = new QWidget;
    auto *toolsLayout = new QVBoxLayout(pageTools);
    toolsLayout->setContentsMargins(8, 8, 8, 8);
    toolsLayout->setSpacing(8);

    {
        auto *hdr = new QLabel(u"TOOLS"_s, pageTools);
        hdr->setStyleSheet(hdrStyle);
        toolsLayout->addWidget(hdr);
    }

    // Helper: create a full-width tool button bound to an action
    const auto makeToolBtn = [&toolBtnStyle](QAction *action, QWidget *parent) -> QToolButton * {
        auto *btn = new QToolButton(parent);
        btn->setDefaultAction(action);
        btn->setStyleSheet(toolBtnStyle);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        return btn;
    };

    // Card: Analysis Tools (probe + region stats)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Analysis Tools"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(ui->actionProfile,          card));
        cl->addWidget(makeToolBtn(this->actionBoxRegion,      card));
        cl->addWidget(makeToolBtn(this->actionCircleRegion,   card));
        cl->addWidget(makeToolBtn(this->actionPolygonRegion,  card));
        cl->addWidget(makeToolBtn(this->actionAnnulusRegion,  card));
        cl->addWidget(makeToolBtn(this->actionPointRegion,    card));
        // One Profile entry for the line, the polyline and the profile along it (#860): the
        // shape is its Draw setting, and stays reachable from the mode strip.
        cl->addWidget(makeToolBtn(this->m_actPathProfile,     card));
        cl->addWidget(makeToolBtn(this->m_actEstimateNoise,   card));
        toolsLayout->addWidget(card);
    }

    // Card: Catalogue Overlay
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Catalogue Overlay"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(this->actionLoadCatalogueOverlay,  card));
        cl->addWidget(makeToolBtn(this->actionShowCatalogueOverlay,  card));
        cl->addWidget(makeToolBtn(this->actionShowCatalogueLabels,   card));
        cl->addWidget(makeToolBtn(this->actionClearCatalogueOverlay, card));
        cl->addWidget(makeToolBtn(this->actionClearAllCatalogueOverlays, card));
        toolsLayout->addWidget(card);
        m_dynspecHiddenCards.append(QPointer<QFrame>(card));
    }

    // Card: Measurement Tools (Ruler / Angle)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Measurement"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actRuler,     card));
        cl->addWidget(makeToolBtn(m_actAngle,     card));
        cl->addWidget(makeToolBtn(m_actClearAllMeas, card));
        toolsLayout->addWidget(card);
    }

    // Card: I/O — Export to Workspace (mirror the Tools menu)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"I/O"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actExportToWorkspace, card));
        toolsLayout->addWidget(card);
    }

    // Card: WCS Display — toggle button for axes + SegmentedToggle for
    // format (Sexagesimal / Decimal) and frame (Galactic / FK5 / Ecliptic),
    // consistent with the cube viewer's mode selectors.
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(6);

        auto *cardHdr = new QLabel(u"WCS Display"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(this->actionShowWcsAxes, card));

        const QString secStyle =
                QStringLiteral("QLabel { color: %1; font-size: 9px; margin-top: 4px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()));

        // Coordinate format: Sexagesimal | Decimal
        auto *fmtHdr = new QLabel(u"Coordinate format"_s, card);
        fmtHdr->setStyleSheet(secStyle);
        cl->addWidget(fmtHdr);
        auto *fmtToggle = new SegmentedToggle(card);
        fmtToggle->addItem(u"Sexagesimal"_s, u"HMS / DMS"_s);
        fmtToggle->addItem(u"Decimal"_s,     u"Decimal degrees"_s);
        fmtToggle->setCurrentIndex(
                this->actionWcsDecimal->isChecked() ? 1 : 0);
        cl->addWidget(fmtToggle);
        QObject::connect(fmtToggle, &SegmentedToggle::currentIndexChanged, this,
                         [this](int idx) {
                             if (idx == 0 && !this->actionWcsSexagesimal->isChecked())
                                 this->actionWcsSexagesimal->trigger();
                             else if (idx == 1 && !this->actionWcsDecimal->isChecked())
                                 this->actionWcsDecimal->trigger();
                         });
        // A frame change (or the file's own frame at opening) picks the format
        // from the menu actions: the toggle shows whichever is checked.
        QObject::connect(this->actionWcsSexagesimal, &QAction::toggled, fmtToggle,
                         [fmtToggle](bool on) {
                             if (on)
                                 fmtToggle->setCurrentIndex(0);
                         });
        QObject::connect(this->actionWcsDecimal, &QAction::toggled, fmtToggle,
                         [fmtToggle](bool on) {
                             if (on)
                                 fmtToggle->setCurrentIndex(1);
                         });

        // Coordinate frame: Galactic | FK5 | Ecliptic
        auto *frameHdr = new QLabel(u"Coordinate frame"_s, card);
        frameHdr->setStyleSheet(secStyle);
        cl->addWidget(frameHdr);
        auto *frameToggle = new SegmentedToggle(card);
        frameToggle->addItem(u"Galactic"_s, u"Galactic l, b"_s);
        frameToggle->addItem(u"FK5"_s,      u"RA, Dec (J2000)"_s);
        frameToggle->addItem(u"Ecliptic"_s, u"Ecliptic λ, β"_s);
        if (ui->actionGalactic->isChecked())       frameToggle->setCurrentIndex(0);
        else if (ui->actionFK5->isChecked())       frameToggle->setCurrentIndex(1);
        else if (ui->actionEcliptic->isChecked())  frameToggle->setCurrentIndex(2);
        cl->addWidget(frameToggle);
        QObject::connect(frameToggle, &SegmentedToggle::currentIndexChanged, this,
                         [this](int idx) {
                             QAction *targets[] = { ui->actionGalactic,
                                                    ui->actionFK5,
                                                    ui->actionEcliptic };
                             if (idx >= 0 && idx < 3 && !targets[idx]->isChecked())
                                 targets[idx]->trigger();
                         });
        // The frame the window opens in follows the file (setSkyFrame), and the
        // menu can change it: the toggle shows whichever is checked, and none
        // when the file's frame is one the menu does not offer (FK4-NO-E).
        {
            QAction *shown[] = { ui->actionGalactic, ui->actionFK5, ui->actionEcliptic };
            for (int i = 0; i < 3; ++i)
                QObject::connect(shown[i], &QAction::toggled, frameToggle,
                                 [frameToggle, shown](bool) {
                                     for (int k = 0; k < 3; ++k) {
                                         if (shown[k]->isChecked()) {
                                             frameToggle->setCurrentIndex(k);
                                             return;
                                         }
                                     }
                                     frameToggle->clearSelection();
                                 });
        }

        toolsLayout->addWidget(card);
        m_dynspecHiddenCards.append(QPointer<QFrame>(card));
    }

    // Card: Histogram
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Histogram"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        auto *btn = new QToolButton(card);
        btn->setText(u"Pixel Histogram…"_s);
        btn->setStyleSheet(toolBtnStyle);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btn, &QToolButton::clicked, this, &vtkWindowImage::showHistogramPanel);
        cl->addWidget(btn);
        toolsLayout->addWidget(card);
    }

    // Card: Annotations
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Annotations"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        auto *btnText = new QToolButton(card);
        btnText->setText(u"Add Text…"_s);
        btnText->setStyleSheet(toolBtnStyle);
        btnText->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnText->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnText, &QToolButton::clicked, this, &vtkWindowImage::addTextAnnotation);
        cl->addWidget(btnText);

        auto *btnArrow = new QToolButton(card);
        btnArrow->setText(u"Add Arrow…"_s);
        btnArrow->setStyleSheet(toolBtnStyle);
        btnArrow->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnArrow->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnArrow, &QToolButton::clicked, this, &vtkWindowImage::addArrowAnnotation);
        cl->addWidget(btnArrow);

        auto *btnClear = new QToolButton(card);
        btnClear->setText(u"Clear All"_s);
        btnClear->setStyleSheet(toolBtnStyle);
        btnClear->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnClear->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnClear, &QToolButton::clicked, this, &vtkWindowImage::clearAnnotations);
        cl->addWidget(btnClear);

        auto *rowIO = new QHBoxLayout;
        rowIO->setSpacing(4);
        auto *btnSave = new QToolButton(card);
        btnSave->setText(u"Save"_s);
        btnSave->setStyleSheet(toolBtnStyle);
        btnSave->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnSave->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnSave, &QToolButton::clicked, this, &vtkWindowImage::saveAnnotationsJson);
        rowIO->addWidget(btnSave);

        auto *btnLoad = new QToolButton(card);
        btnLoad->setText(u"Load"_s);
        btnLoad->setStyleSheet(toolBtnStyle);
        btnLoad->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnLoad->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnLoad, &QToolButton::clicked, this, &vtkWindowImage::loadAnnotationsJson);
        rowIO->addWidget(btnLoad);

        cl->addLayout(rowIO);
        toolsLayout->addWidget(card);
    }

    // Card: Blink / Compare
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Blink / Compare"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actBlink, card));

        auto *speedLbl = new QLabel(u"Speed"_s, card);
        speedLbl->setStyleSheet(
                QStringLiteral("QLabel { color: %1; font-size: 9px; "
                               "font-weight: 600; margin-top: 2px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        cl->addWidget(speedLbl);

        auto *speedSlider = new QSlider(Qt::Horizontal, card);
        speedSlider->setRange(50, 1000);
        speedSlider->setValue(m_blinkIntervalMs);
        speedSlider->setToolTip(u"Blink interval in ms (50–1000)"_s);
        cl->addWidget(speedSlider);
        QObject::connect(speedSlider, &QSlider::valueChanged, this,
                         [this](int val) {
                             m_blinkIntervalMs = val;
                             if (m_blinkTimer.isActive())
                                 m_blinkTimer.setInterval(val);
                         });

        toolsLayout->addWidget(card);
    }

    // Card: Stokes Analysis (radio polarimetry workflow)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Stokes Analysis"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actLoadStokesCompanions, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesP, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesPdebiased, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesPA, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesFrac, card));
        cl->addWidget(makeToolBtn(m_actComputeSpectralIndex, card));
        cl->addWidget(makeToolBtn(m_actComputeFaradayRM, card));
        cl->addWidget(makeToolBtn(m_actTogglePolVecs, card));

        // The vector parameters are NOT here: they are the tool's settings and
        // live in the Inspector's Parameters tab while the overlay is on
        // (buildPolVectorSettingsBlock). On this page - which the Analysis tab
        // superseded and which is never shown - they were unreachable.
        toolsLayout->addWidget(card);
        m_dynspecHiddenCards.append(QPointer<QFrame>(card));
    }

    // Card: Measurement Tools (Ruler / Angle)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Measurement"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actRuler,     card));
        cl->addWidget(makeToolBtn(m_actAngle,     card));
        cl->addWidget(makeToolBtn(m_actClearAllMeas, card));
        toolsLayout->addWidget(card);
    }

    // Card: I/O — Export to Workspace (mirror the Tools menu)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"I/O"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actExportToWorkspace, card));
        toolsLayout->addWidget(card);
    }

    // Card: WCS Display — toggle button for axes + SegmentedToggle for
    // format (Sexagesimal / Decimal) and frame (Galactic / FK5 / Ecliptic),
    // consistent with the cube viewer's mode selectors.
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(6);

        auto *cardHdr = new QLabel(u"WCS Display"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(this->actionShowWcsAxes, card));

        const QString secStyle =
                QStringLiteral("QLabel { color: %1; font-size: 9px; margin-top: 4px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()));

        // Coordinate format: Sexagesimal | Decimal
        auto *fmtHdr = new QLabel(u"Coordinate format"_s, card);
        fmtHdr->setStyleSheet(secStyle);
        cl->addWidget(fmtHdr);
        auto *fmtToggle = new SegmentedToggle(card);
        fmtToggle->addItem(u"Sexagesimal"_s, u"HMS / DMS"_s);
        fmtToggle->addItem(u"Decimal"_s,     u"Decimal degrees"_s);
        fmtToggle->setCurrentIndex(
                this->actionWcsDecimal->isChecked() ? 1 : 0);
        cl->addWidget(fmtToggle);
        QObject::connect(fmtToggle, &SegmentedToggle::currentIndexChanged, this,
                         [this](int idx) {
                             if (idx == 0 && !this->actionWcsSexagesimal->isChecked())
                                 this->actionWcsSexagesimal->trigger();
                             else if (idx == 1 && !this->actionWcsDecimal->isChecked())
                                 this->actionWcsDecimal->trigger();
                         });
        // A frame change (or the file's own frame at opening) picks the format
        // from the menu actions: the toggle shows whichever is checked.
        QObject::connect(this->actionWcsSexagesimal, &QAction::toggled, fmtToggle,
                         [fmtToggle](bool on) {
                             if (on)
                                 fmtToggle->setCurrentIndex(0);
                         });
        QObject::connect(this->actionWcsDecimal, &QAction::toggled, fmtToggle,
                         [fmtToggle](bool on) {
                             if (on)
                                 fmtToggle->setCurrentIndex(1);
                         });

        // Coordinate frame: Galactic | FK5 | Ecliptic
        auto *frameHdr = new QLabel(u"Coordinate frame"_s, card);
        frameHdr->setStyleSheet(secStyle);
        cl->addWidget(frameHdr);
        auto *frameToggle = new SegmentedToggle(card);
        frameToggle->addItem(u"Galactic"_s, u"Galactic l, b"_s);
        frameToggle->addItem(u"FK5"_s,      u"RA, Dec (J2000)"_s);
        frameToggle->addItem(u"Ecliptic"_s, u"Ecliptic λ, β"_s);
        if (ui->actionGalactic->isChecked())       frameToggle->setCurrentIndex(0);
        else if (ui->actionFK5->isChecked())       frameToggle->setCurrentIndex(1);
        else if (ui->actionEcliptic->isChecked())  frameToggle->setCurrentIndex(2);
        cl->addWidget(frameToggle);
        QObject::connect(frameToggle, &SegmentedToggle::currentIndexChanged, this,
                         [this](int idx) {
                             QAction *targets[] = { ui->actionGalactic,
                                                    ui->actionFK5,
                                                    ui->actionEcliptic };
                             if (idx >= 0 && idx < 3 && !targets[idx]->isChecked())
                                 targets[idx]->trigger();
                         });
        // The frame the window opens in follows the file (setSkyFrame), and the
        // menu can change it: the toggle shows whichever is checked, and none
        // when the file's frame is one the menu does not offer (FK4-NO-E).
        {
            QAction *shown[] = { ui->actionGalactic, ui->actionFK5, ui->actionEcliptic };
            for (int i = 0; i < 3; ++i)
                QObject::connect(shown[i], &QAction::toggled, frameToggle,
                                 [frameToggle, shown](bool) {
                                     for (int k = 0; k < 3; ++k) {
                                         if (shown[k]->isChecked()) {
                                             frameToggle->setCurrentIndex(k);
                                             return;
                                         }
                                     }
                                     frameToggle->clearSelection();
                                 });
        }

        toolsLayout->addWidget(card);
        m_dynspecHiddenCards.append(QPointer<QFrame>(card));
    }

    // Card: Histogram
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Histogram"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        auto *btn = new QToolButton(card);
        btn->setText(u"Pixel Histogram…"_s);
        btn->setStyleSheet(toolBtnStyle);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btn, &QToolButton::clicked, this, &vtkWindowImage::showHistogramPanel);
        cl->addWidget(btn);
        toolsLayout->addWidget(card);
    }

    // Card: Annotations
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Annotations"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        auto *btnText = new QToolButton(card);
        btnText->setText(u"Add Text…"_s);
        btnText->setStyleSheet(toolBtnStyle);
        btnText->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnText->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnText, &QToolButton::clicked, this, &vtkWindowImage::addTextAnnotation);
        cl->addWidget(btnText);

        auto *btnArrow = new QToolButton(card);
        btnArrow->setText(u"Add Arrow…"_s);
        btnArrow->setStyleSheet(toolBtnStyle);
        btnArrow->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnArrow->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnArrow, &QToolButton::clicked, this, &vtkWindowImage::addArrowAnnotation);
        cl->addWidget(btnArrow);

        auto *btnClear = new QToolButton(card);
        btnClear->setText(u"Clear All"_s);
        btnClear->setStyleSheet(toolBtnStyle);
        btnClear->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnClear->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnClear, &QToolButton::clicked, this, &vtkWindowImage::clearAnnotations);
        cl->addWidget(btnClear);

        auto *rowIO = new QHBoxLayout;
        rowIO->setSpacing(4);
        auto *btnSave = new QToolButton(card);
        btnSave->setText(u"Save"_s);
        btnSave->setStyleSheet(toolBtnStyle);
        btnSave->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnSave->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnSave, &QToolButton::clicked, this, &vtkWindowImage::saveAnnotationsJson);
        rowIO->addWidget(btnSave);

        auto *btnLoad = new QToolButton(card);
        btnLoad->setText(u"Load"_s);
        btnLoad->setStyleSheet(toolBtnStyle);
        btnLoad->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnLoad->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(btnLoad, &QToolButton::clicked, this, &vtkWindowImage::loadAnnotationsJson);
        rowIO->addWidget(btnLoad);

        cl->addLayout(rowIO);
        toolsLayout->addWidget(card);
    }

    // Card: Blink / Compare
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Blink / Compare"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actBlink, card));

        auto *speedLbl = new QLabel(u"Speed"_s, card);
        speedLbl->setStyleSheet(
                QStringLiteral("QLabel { color: %1; font-size: 9px; "
                               "font-weight: 600; margin-top: 2px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        cl->addWidget(speedLbl);

        auto *speedSlider = new QSlider(Qt::Horizontal, card);
        speedSlider->setRange(50, 1000);
        speedSlider->setValue(m_blinkIntervalMs);
        speedSlider->setToolTip(u"Blink interval in ms (50–1000)"_s);
        cl->addWidget(speedSlider);
        QObject::connect(speedSlider, &QSlider::valueChanged, this,
                         [this](int val) {
                             m_blinkIntervalMs = val;
                             if (m_blinkTimer.isActive())
                                 m_blinkTimer.setInterval(val);
                         });

        toolsLayout->addWidget(card);
    }

    // Card: Stokes Analysis (radio polarimetry workflow)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *cardHdr = new QLabel(u"Stokes Analysis"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        cl->addWidget(makeToolBtn(m_actLoadStokesCompanions, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesP, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesPdebiased, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesPA, card));
        cl->addWidget(makeToolBtn(m_actComputeStokesFrac, card));
        cl->addWidget(makeToolBtn(m_actComputeSpectralIndex, card));
        cl->addWidget(makeToolBtn(m_actComputeFaradayRM, card));
        cl->addWidget(makeToolBtn(m_actTogglePolVecs, card));

        // Pol-vector parameters
        const QString secStyle =
                QStringLiteral("QLabel { color: %1; font-size: 9px; "
                               "font-weight: 600; margin-top: 4px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()));

        auto *gridLbl = new QLabel(u"Vector grid step (px)"_s, card);
        gridLbl->setStyleSheet(secStyle);
        cl->addWidget(gridLbl);
        auto *gridSpin = new QSpinBox(card);
        gridSpin->setRange(2, 200);
        gridSpin->setValue(m_polVecGridStep);
        cl->addWidget(gridSpin);
        QObject::connect(gridSpin, qOverload<int>(&QSpinBox::valueChanged),
                         this, [this](int v) {
            m_polVecGridStep = v;
            if (m_polVecsVisible) rebuildPolarizationVectors();
            if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
        });

        auto *snrLbl = new QLabel(u"SNR threshold (σ_MAD multiples)"_s, card);
        snrLbl->setStyleSheet(secStyle);
        cl->addWidget(snrLbl);
        auto *snrEdit = new QLineEdit(QString::number(m_polVecSnrMin, 'f', 1), card);
        snrEdit->setValidator(new QDoubleValidator(0.0, 100.0, 2, card));
        cl->addWidget(snrEdit);
        QObject::connect(snrEdit, &QLineEdit::editingFinished,
                         this, [this, snrEdit]() {
            m_polVecSnrMin = snrEdit->text().toDouble();
            if (m_polVecsVisible) rebuildPolarizationVectors();
            if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
        });

        auto *scaleLbl = new QLabel(u"Vector length scale"_s, card);
        scaleLbl->setStyleSheet(secStyle);
        cl->addWidget(scaleLbl);
        auto *scaleSlider = new QSlider(Qt::Horizontal, card);
        scaleSlider->setRange(10, 300);
        scaleSlider->setValue(static_cast<int>(m_polVecScale * 100.0));
        cl->addWidget(scaleSlider);
        QObject::connect(scaleSlider, &QSlider::valueChanged,
                         this, [this](int v) {
            m_polVecScale = v / 100.0;
            if (m_polVecsVisible) rebuildPolarizationVectors();
            if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
        });

        toolsLayout->addWidget(card);
        m_dynspecHiddenCards.append(QPointer<QFrame>(card));
    }

    // Card: Time-Series Tools (only visible in dynamic-spectrum mode)
    {
        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(6);

        auto *cardHdr = new QLabel(u"Time-Series Tools"_s, card);
        cardHdr->setStyleSheet(subHdrStyle);
        cl->addWidget(cardHdr);

        const QString miniHdrStyle =
                QStringLiteral("QLabel { color: %1; font-size: 9px; "
                               "font-weight: 600; margin-top: 4px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()));

        // ── Incoherent Dedispersion ────────────────────────────────────
        cl->addWidget(([&]() {
            auto *l = new QLabel(u"Dedispersion (DM, pc cm⁻³)"_s, card);
            l->setStyleSheet(miniHdrStyle);
            return l;
        })());
        auto *dmEdit = new QLineEdit(u"0.0"_s, card);
        dmEdit->setValidator(new QDoubleValidator(0.0, 1e6, 4, card));
        dmEdit->setObjectName(u"dynspecDmEdit"_s);
        cl->addWidget(dmEdit);
        auto *dedispBtn = new QToolButton(card);
        dedispBtn->setText(u"Compute Dedispersion"_s);
        dedispBtn->setStyleSheet(toolBtnStyle);
        dedispBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        dedispBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(dedispBtn, &QToolButton::clicked, this,
                         &vtkWindowImage::runDynspecDedispersion);
        cl->addWidget(dedispBtn);

        // ── Pulse profile folding ──────────────────────────────────────
        cl->addWidget(([&]() {
            auto *l = new QLabel(u"Pulse profile (period, s)"_s, card);
            l->setStyleSheet(miniHdrStyle);
            return l;
        })());
        auto *periodEdit = new QLineEdit(u"1.0"_s, card);
        periodEdit->setValidator(new QDoubleValidator(1e-9, 1e6, 9, card));
        periodEdit->setObjectName(u"dynspecPeriodEdit"_s);
        cl->addWidget(periodEdit);
        auto *foldBtn = new QToolButton(card);
        foldBtn->setText(u"Compute Pulse Profile"_s);
        foldBtn->setStyleSheet(toolBtnStyle);
        foldBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        foldBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(foldBtn, &QToolButton::clicked, this,
                         &vtkWindowImage::runDynspecPulseProfile);
        cl->addWidget(foldBtn);

        // ── RFI flagging mask ──────────────────────────────────────────
        cl->addWidget(([&]() {
            auto *l = new QLabel(u"RFI mask (σ-clip, σ-MAD multiple)"_s, card);
            l->setStyleSheet(miniHdrStyle);
            return l;
        })());
        auto *sigmaEdit = new QLineEdit(u"5.0"_s, card);
        sigmaEdit->setValidator(new QDoubleValidator(0.5, 50.0, 2, card));
        sigmaEdit->setObjectName(u"dynspecSigmaEdit"_s);
        cl->addWidget(sigmaEdit);
        auto *rfiBtn = new QToolButton(card);
        rfiBtn->setText(u"Compute RFI Mask"_s);
        rfiBtn->setStyleSheet(toolBtnStyle);
        rfiBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        rfiBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        QObject::connect(rfiBtn, &QToolButton::clicked, this,
                         &vtkWindowImage::runDynspecRfiMask);
        cl->addWidget(rfiBtn);

        toolsLayout->addWidget(card);
        card->setVisible(false);  // shown only when setDynamicSpectrumMode(true)
        m_dynspecToolsCard = card;
    }

    toolsLayout->addStretch(1);

    // ── Page 2: Info / Stats ─────────────────────────────────────────────────
    // The same label-column rows as the cube window's statistics and the other
    // Inspector pages (#684): makeKeyValueRow, no private card style. A long
    // path elides to its row and carries the whole text as its tooltip.
    auto *pageInfo = new QWidget;
    auto *infoLayout = new QVBoxLayout(pageInfo);
    infoLayout->setContentsMargins(0, 0, 0, 0);
    infoLayout->setSpacing(6);
    // The sky coordinates are a section of their own in the Inspector, like the
    // cube's WCS section.
    auto *pageWcs = new QWidget;
    auto *wcsLayout = new QVBoxLayout(pageWcs);
    wcsLayout->setContentsMargins(0, 0, 0, 0);
    wcsLayout->setSpacing(6);

    {
        const QFileInfo fi(this->filepath);
        const int nLayers = this->layers ? this->layers->rowCount() : 1;

        // A row whose value is a label made here, so a later change of layer can
        // write to it (refreshUnitAndBeamRows).
        const auto addValue = [&](QVBoxLayout *into, QWidget *host, const QString &key,
                                  const QString &value, const QString &tip = {}) {
            auto *label = new QLabel;
            visivo::dock::styleValueLabel(label, value);
            if (!tip.isEmpty())
                label->setToolTip(VisivoTheme::wrappingToolTip(tip));
            into->addWidget(visivo::dock::makeKeyValueRow(key, label, host));
            return label;
        };
        m_activeLayerValueLabel = addValue(infoLayout, pageInfo, u"Active layer"_s,
                                           visivo::datasetDisplayName(this->filepath),
                                           fi.absoluteFilePath());
        m_layerCountValueLabel = addValue(infoLayout, pageInfo, u"Layers"_s,
                                          QString::number(nLayers));
        addValue(infoLayout, pageInfo, u"Directory"_s, compactDirPath(fi.absolutePath()),
                 fi.absolutePath());
        addValue(wcsLayout, pageWcs, u"Status"_s, this->remoteWcsStatus);
    }

    // Axes: one row each, the type (and unit) and the step.
    {
        for (int ax = 0; ax < 3; ++ax) {
            const QString &ctype = this->remoteDatasetCtype[ax];
            if (ctype.isEmpty())
                continue;
            const QString &cunit = this->remoteDatasetCunit[ax];
            // This window shows a plane: whatever lies beyond the two sky
            // axes is collapsed. Said so, because "VRAD [m s-1]" beside the
            // image reads like the unit of its values.
            const bool collapsed = ax >= 2;
            const QString typeStr = visivo::layerctx::axisTypeLabel(ctype, cunit, collapsed);
            const QString deltaStr =
                    QStringLiteral("%1").arg(this->remoteDatasetCdelt[ax], 0, 'g', 5);
            auto *label = new QLabel;
            visivo::dock::styleValueLabel(label, u"%1  \u0394 %2"_s.arg(typeStr, deltaStr));
            label->setToolTip(VisivoTheme::wrappingToolTip(
                    visivo::layerctx::axisRowText(ax + 1, ctype, cunit, collapsed)
                    + (collapsed ? u". An axis of the plane, not the unit of the values (see Unit)."_s
                                 : QString())));
            wcsLayout->addWidget(
                    visivo::dock::makeKeyValueRow(u"Axis %1"_s.arg(ax + 1), label, pageWcs));
        }
    }

    // ── WCS Warning (amber, only when present) ───────────────────────────────
    if (!this->remoteWcsWarningMessage.isEmpty()) {
        auto *warnMsg = new QLabel(u"\u26A0  "_s + this->remoteWcsWarningMessage);
        warnMsg->setStyleSheet(u"QLabel { color: #BB9900; font-size: 10px; }"_s);
        warnMsg->setWordWrap(true);
        wcsLayout->addWidget(warnMsg);
    }


    // VLKB catalogue overlays: compact sources / filaments over the image
    // footprint. They are TOOLS - they query the Hi-GAL / VLKB catalogues and
    // produce an overlay, a source table and a product - so they belong with
    // the other tools (Tools menu + Inspector ▸ Analysis, from imageTools()),
    // not as two loose buttons in the left column, which answers "how is this
    // view drawn". As buttons they were also reachable from ONE surface only,
    // the same way Profile was.
    {
        const bool celestial = this->remoteHasCelestialAxes();
        const QString noWcs = u"This image has no celestial WCS, so there is no sky "
                              u"position to query the catalogue over."_s;
        // They arm the pointer: the button reads on until the drag is done.
        const QString pickHow = u" Then drag a rectangle on the image for that area, or click once "
                                u"for all of it; click the button again or press Esc to cancel."_s;
        m_actVlkbSources = ui->menuTools->addAction(u"Overlay VLKB Compact Sources"_s);
        m_actVlkbSources->setEnabled(celestial);
        m_actVlkbSources->setToolTip(
                celestial ? u"Overlay the VLKB compact sources that fall inside this "
                            u"image's footprint."_s + pickHow
                          : noWcs);
        this->makeVlkbPickAction(m_actVlkbSources, &vtkWindowImage::overlayVlkbSources);

        m_actExportCatalogue = ui->menuTools->addAction(u"Export Catalogue…"_s);
        m_actExportCatalogue->setToolTip(
                u"Write the loaded catalogue overlay to CSV: names, positions in "
                u"the overlay's own sky frame, pixel coordinates and shapes."_s);
        QObject::connect(m_actExportCatalogue, &QAction::triggered, this,
                         &vtkWindowImage::exportCatalogueOverlay);

        m_actVlkbFilaments = ui->menuTools->addAction(u"Overlay VLKB Filaments"_s);
        m_actVlkbFilaments->setEnabled(celestial);
        m_actVlkbFilaments->setToolTip(
                celestial ? u"Overlay the VLKB filaments that cross this image's footprint."_s
                                    + pickHow
                          : noWcs);
        this->makeVlkbPickAction(m_actVlkbFilaments, &vtkWindowImage::overlayVlkbFilaments);

        m_actVlkbBubbles = ui->menuTools->addAction(u"Overlay VLKB Bubbles"_s);
        m_actVlkbBubbles->setEnabled(celestial);
        m_actVlkbBubbles->setToolTip(
                celestial ? u"Overlay the VLKB bubbles whose rim falls inside this "
                            u"image's footprint."_s + pickHow
                          : noWcs);
        this->makeVlkbPickAction(m_actVlkbBubbles, &vtkWindowImage::overlayVlkbBubbles);

        m_actVlkbQuery = ui->menuTools->addAction(u"VLKB Catalogue Query…"_s);
        m_actVlkbQuery->setToolTip(
                u"Run any of the VLKB catalogue queries over a Galactic box — or your "
                u"own ADQL — and save the result as a catalogue."_s);
        QObject::connect(m_actVlkbQuery, &QAction::triggered, this,
                         &vtkWindowImage::openVlkbQueryComposer);
    }
    QObject::connect(&this->m_vlkbCatWatcher, &QFutureWatcher<std::shared_ptr<VlkbCatalogueRaw>>::started, this,
                     &vtkWindowImage::refreshDataNeedGates);
    QObject::connect(&this->m_vlkbCatWatcher, &QFutureWatcher<std::shared_ptr<VlkbCatalogueRaw>>::finished, this,
                     &vtkWindowImage::refreshDataNeedGates, Qt::QueuedConnection);
    QObject::connect(&this->m_vlkbCatWatcher, &QFutureWatcher<std::shared_ptr<VlkbCatalogueRaw>>::finished, this,
                     &vtkWindowImage::onVlkbCatalogueReady);

    // Design #1d: no rail in the central widget. Stash the setting pages for the
    // Inspector's Properties tab (setupInspector()); the Tools page is superseded
    // by the Inspector's Analysis tab (kept alive, hidden). Parent + hide until
    // setupInspector() reparents them so they don't flash as top-level windows.
    // Bug-class fix (see vtkWindowCube_Setup.cpp): park ALL assembler pages in one
    // hidden holder so none is a free child of the QMainWindow painting at (0,0)
    // over the left dock. setupInspector() reparents the shown ones out of it.
    auto *holder = new QWidget(this);
    holder->setObjectName(u"hiddenSidebarPageHolder"_s);
    holder->hide();
    auto *holderLayout = new QVBoxLayout(holder);
    holderLayout->setContentsMargins(0, 0, 0, 0);
    for (QWidget *p : { ui->pageLayer, ui->pageCatalogue, pageTools, pageInfo, pageWcs })
        holderLayout->addWidget(p);
    this->m_hiddenPageHolder       = holder;
    this->m_inspectorPageLayer     = ui->pageLayer;
    this->m_inspectorPageCatalogue = ui->pageCatalogue;
    this->m_inspectorPageInfo      = pageInfo;
    this->m_inspectorPageWcs       = pageWcs;
    this->m_orphanToolsPage        = pageTools;

    this->actionShowControlsSidebar = new QAction(u"Inspector Panel"_s, this);
    this->actionShowControlsSidebar->setCheckable(true);
    this->actionShowControlsSidebar->setChecked(true);
    ui->menuView->addAction(this->actionShowControlsSidebar);
}
