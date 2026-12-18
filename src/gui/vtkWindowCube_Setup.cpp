#include "vtkWindowCube.h"
#include <QOpenGLWidget>
#include <QPointer>
#include <memory>

#include "ColourBarColumn.h"
#include "Bar3dPlacement.h"
#include "RaytraceViewport.h"
#include "RenderBackground.h"
#include "LutColourBar.h"
#include "BackendLocality.h"
#include "app/BackendWording.h"
#include "ui_vtkWindowCube.h"

#include "qcustomplot.h"
#include "ColorMaps.h"
#include "ColourMapPicker.h"
#include "ChannelOverlay.h"
#include "CubeUiAssembler.h"
#include "CubeLodStatus.h"
#include "CubeRenderHint.h"
#include "CubeViewportGeometry.h"
#include "CubeWcsUtil.h"
#include "CubeVRController.h"
#include "DiagnosticsWindow.h"
#include "theme/SegmentedToggle.h"
#include "CatalogueOverlayUtils.h"
#include "CatalogueTableModel.h"
#include "LUTCustomizerDialog.h"
#include "MomentMapController.h"
#include "NoiseController.h"
#include "RemoteCameraPreset.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "WorkspaceChrome.h"
#include "ToolResultDialog.h"
#include "ProfileWidget.h"
#include "PvController.h"
#include "PvDiagramWidget.h"
#include "RemoteRenderWidget.h"
#include "SidebarPanel.h"
#include "Settings.h"
#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <QVTKInteractor.h>
#include <vtkActor.h>
#include <vtkAxisActor2D.h>
#include <vtkAxesActor.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkColorTransferFunction.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkFlyingEdges2D.h>
#include <vtkFlyingEdges3D.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkImageStack.h>
#include <vtkInteractorStyleImage.h>
#include <vtkInteractorStyleUser.h>
#include <vtkCubeSource.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkCallbackCommand.h>
#include <vtkCommand.h>
#include <vtkCubeAxesActor.h>
#include <vtkOutlineFilter.h>
#include <vtkPropPicker.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkPlaneSource.h>
#include <vtkPiecewiseFunction.h>
#include <vtkTexture.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRegularPolygonSource.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkRenderWindow.h>
#include <vtkScalarBarActor.h>
#include <vtkTextActor.h>
#include <vtkTransform.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkDataArray.h>
#include <vtkIdTypeArray.h>
#include <vtkPointData.h>
#include <vtkTextProperty.h>
#include <vtkTrivialProducer.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>

#include <QFileInfo>
#include <QActionGroup>
#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLineEdit>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolBar>
#include <QToolButton>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include "ChannelMapsSettings.h"
#include "ChannelMapsWindow.h"

#include <QFileDialog>
#include <QStandardPaths>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QList>
#include <QMetaObject>
#include <QMenu>
#include <QMessageBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QSplitter>
#include <QDateTime>
#include <QTimer>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QGroupBox>
#include <QSlider>
#include <QSpinBox>
#include <QTableView>
#include <QThread>
#include <QtConcurrentRun>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>

using namespace Qt::StringLiterals;

// ── Setup: toolbar, sidebar, docks, renderers, camera presets ────────────────
// Extracted verbatim from vtkWindowCube.cpp. One-time UI/renderer construction
// helpers invoked from the (large) constructor, which stays in the main TU.

namespace {
vtkSmartPointer<vtkImageData> createPlaceholderImageData()
{
    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, 0, 0, 0, 0, 0);
    image->AllocateScalars(VTK_FLOAT, 1);
    image->SetScalarComponentFromFloat(0, 0, 0, 0, 0.f);
    return image;
}
}  // namespace

void vtkWindowCube::emptyMomentPipeline()
{
    // The pipeline holds the last product's image by reference
    // (momentDisplaySource output, momentColors input): without this a removed
    // map's pixels stay in memory until another moment replaces them.
    auto placeholder = createPlaceholderImageData();
    this->momentDisplaySource->SetOutput(placeholder);
    this->momentDisplaySource->Modified();
    this->momentColors->SetInputData(placeholder);
}

void vtkWindowCube::setupViewerToolbar()
{
    // Workspace command bar (design #1d): VisIVO mark, dataset pill, centred ⌘K
    // search field, remote chip + theme toggle. Hosted via QMainWindow::addToolBar
    // so we don't have to restructure the .ui central widget — the toolbar sits
    // between the menu bar and centralwidget by default.
    VisivoTheme::ViewerToolbarSpec spec;
    spec.filePath = this->filepath;
    spec.primaryTag = QStringLiteral("CUBE · %1×%2×%3")
                              .arg(this->remoteDatasetWidth)
                              .arg(this->remoteDatasetHeight)
                              .arg(this->remoteDatasetDepth);
    spec.secondaryTag = visivo::fullResolutionTag(visivo::backendIsLocal(this->remoteBackendUrl));
    spec.colourMapToggle = true;

    VisivoTheme::ViewerToolbarWidgets w;
    QWidget *bar = VisivoTheme::makeViewerToolbar(spec, &w, this);

    // Click on the "CUBE · …" tag opens the FITS header viewer.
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
    // Strip QToolBar's default chrome — let the inner widget supply its own.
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
    // chip). The status rail is installed later from the constructor, once the
    // window's own permanent status-bar labels exist, so the rail slots land to
    // their right. See vtkWindowCube.cpp.
    m_workspaceChrome = new WorkspaceChrome(
            this, this->remoteBackendUrl, this->remoteBackendToken,
            this->remoteSessionId, this);
    m_workspaceChrome->attachCommandBar(w);
}

void vtkWindowCube::setupSidebar()
{
    // The UI file creates a hand-rolled sidebarContainer in mainHLayout.
    // Remove it from the layout and replace it with SidebarPanel, reusing the
    // four page content widgets (they are reparented into SidebarPanel's scroll areas).
    auto *mainLayout = qobject_cast<QHBoxLayout *>(ui->centralwidget->layout());
    mainLayout->removeWidget(ui->sidebarContainer);
    ui->sidebarContainer->hide();

    // Construct the assembler (owns all sidebar widget pointers).
    m_uiAssembler = std::make_unique<CubeUiAssembler>(ui);

    // Build pages — each method reparents ui->* widgets and stores QPointers.
    QWidget *page3dSettings = m_uiAssembler->buildThresholdPage();
    QWidget *page2dSettings = m_uiAssembler->build2dViewPage();
    QWidget *pageTools      = m_uiAssembler->buildToolsPage();

    // ── Append "Export & Inspection" card to the Tools page so every menu
    // action that has no representation in the assembler-built cards is
    // also accessible from the sidebar (keeps menu ↔ sidebar coherent).
    if (auto *toolsLayout = qobject_cast<QVBoxLayout *>(pageTools->layout())) {
        const QString cardStyle   = VisivoTheme::sidebarCardStyleSheet();
        const QString subHdrStyle = VisivoTheme::sidebarSubHeaderStyleSheet();
        const QString toolBtnStyle = VisivoTheme::sidebarToolButtonStyleSheet();
        const auto makeBtn = [&toolBtnStyle](QAction *act, QWidget *parent) {
            auto *b = new QToolButton(parent);
            b->setDefaultAction(act);
            b->setStyleSheet(toolBtnStyle);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setToolButtonStyle(Qt::ToolButtonTextOnly);
            return b;
        };

        auto *card = new QFrame(pageTools);
        card->setStyleSheet(cardStyle);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(4);

        auto *hdr = new QLabel(u"Export & Inspection"_s, card);
        hdr->setStyleSheet(subHdrStyle);
        cl->addWidget(hdr);

        if (m_actExportSubCube)     cl->addWidget(makeBtn(m_actExportSubCube,     card));
        if (m_actExportChannel2d)   cl->addWidget(makeBtn(m_actExportChannel2d,   card));
        if (m_actExportMomentFits)  cl->addWidget(makeBtn(m_actExportMomentFits,  card));
        if (m_actSliceHistogram)    cl->addWidget(makeBtn(m_actSliceHistogram,    card));
        if (m_actSendSliceToImage)  cl->addWidget(makeBtn(m_actSendSliceToImage,  card));

        // Insert before any trailing stretch the assembler may have added.
        int insertIdx = toolsLayout->count();
        for (int i = toolsLayout->count() - 1; i >= 0; --i) {
            if (toolsLayout->itemAt(i)->spacerItem()) { insertIdx = i; break; }
        }
        toolsLayout->insertWidget(insertIdx, card);
    }

    CubeUiAssembler::InfoStatsInput infoIn;
    infoIn.filepath         = this->filepath;
    infoIn.datasetWidth     = this->remoteDatasetWidth;
    infoIn.datasetHeight    = this->remoteDatasetHeight;
    infoIn.datasetDepth     = this->remoteDatasetDepth;
    infoIn.wcsFrameLabel    = this->currentWcsFrameLabel();
    infoIn.spectralAxisTitle = this->spectralAxisTitle();
    infoIn.wcsStatus        = this->remoteWcsStatus;
    infoIn.wcsWarningMessage = this->remoteWcsWarningMessage;
    QWidget *pageInfoStats  = m_uiAssembler->buildInfoStatsPage(infoIn);

    // Capture the default LUT names chosen by the assembler.
    this->m_activeColorMapName  = m_uiAssembler->lutCombo()
                                          ? m_uiAssembler->lutCombo()->currentText() : QString();
    this->m_activeSliceLutName  = m_uiAssembler->sliceLutCombo()
                                          ? m_uiAssembler->sliceLutCombo()->currentText() : QString();
    this->m_activeMomentLutName = m_uiAssembler->momentLutCombo()
                                          ? m_uiAssembler->momentLutCombo()->currentText() : QString();

    // ── Extras → distributed across 3D View / 2D View settings ───────────────
    // What used to live in a separate "Cube Extras" tab is now redistributed
    // where it semantically belongs: 3D-scoped affordances (cutting-plane
    // visibility, 3D WCS axes, click-to-pick spectrum on the plane) go into
    // the 3D View Settings tab; the slice animator goes into 2D View Settings.
    // Visual style matches the rest of the sidebar via CubeUiAssembler's
    // shared header / card QSS. All widgets remain *mirrors* of the existing
    // QAction objects (menu + sidebar share one source of truth).
    const auto buildSection = [](const QString &title, QWidget **outCardOpt)
            -> std::pair<QLabel*, QVBoxLayout*> {
        auto *hdr = new QLabel(title);
        hdr->setStyleSheet(CubeUiAssembler::sidebarHdrStyle());
        auto *card = new QFrame();
        card->setStyleSheet(CubeUiAssembler::sidebarCardStyle());
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 8);
        cl->setSpacing(6);
        if (outCardOpt) *outCardOpt = card;
        return { hdr, cl };
    };
    // Append a section (header label + card frame) to a page, keeping the
    // trailing addStretch() at the very bottom so layouts don't collapse.
    const auto appendToPage = [](QWidget *page, QLabel *hdr, QWidget *card) {
        auto *root = qobject_cast<QVBoxLayout *>(page->layout());
        if (!root) return;
        QLayoutItem *trailingStretch = root->takeAt(root->count() - 1);
        root->addWidget(hdr);
        root->addWidget(card);
        if (trailingStretch) root->addItem(trailingStretch);
    };

    // ─── Section: Cutting Plane (→ 3D View Settings) ────────────────────────
    // The "Show cutting plane" toggle is a full-width QToolButton bound to
    // its QAction via setDefaultAction() — same visual treatment as Show
    // WCS Axes / Show Contours (selectable button instead of a checkbox).
    // The opacity row mirrors RENDERING THRESHOLD: full-width slider with
    // a read-only QLineEdit beneath showing the current percentage.
    QSlider   *opacitySlider = nullptr;
    QLineEdit *opacityVal = nullptr;
    {
        QWidget *card = nullptr;
        auto [hdr, cl] = buildSection(u"CUTTING PLANE"_s, &card);
        auto *planeShowBtn = CubeUiAssembler::makeSidebarButton(u"Show cutting plane"_s);
        planeShowBtn->setEnabled(true);
        planeShowBtn->setDefaultAction(this->actionShowCuttingPlane);
        cl->addWidget(planeShowBtn);

        opacitySlider = new QSlider(Qt::Horizontal, card);
        opacitySlider->setRange(0, 100);
        opacitySlider->setValue(50);
        opacitySlider->setSingleStep(5);
        opacitySlider->setPageStep(25);
        opacitySlider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        opacitySlider->setToolTip(u"Cutting plane opacity (0–100%)."_s);
        cl->addWidget(opacitySlider);

        opacityVal = new QLineEdit(u"50 %"_s, card);
        opacityVal->setReadOnly(true);
        opacityVal->setFocusPolicy(Qt::NoFocus);
        opacityVal->setAlignment(Qt::AlignCenter);
        opacityVal->setToolTip(u"Current cutting plane opacity."_s);
        cl->addWidget(opacityVal);
        appendToPage(page3dSettings, hdr, card);
        this->m_cuttingPlaneOpacitySlider = opacitySlider;   // re-hosted by the flat left dock
    }

    // ─── Section: 3D Reference (→ 3D View Settings) ─────────────────────────
    {
        QWidget *card = nullptr;
        auto [hdr, cl] = buildSection(u"3D REFERENCE"_s, &card);
        auto *axesBtn = CubeUiAssembler::makeSidebarButton(u"Show 3D WCS axes"_s);
        axesBtn->setEnabled(true);
        axesBtn->setDefaultAction(this->actionShow3dWcsAxes);
        cl->addWidget(axesBtn);
        appendToPage(page3dSettings, hdr, card);
    }

    // ─── Section: 3D Interaction (→ 3D View Settings) ───────────────────────
    {
        QWidget *card = nullptr;
        auto [hdr, cl] = buildSection(u"3D INTERACTION"_s, &card);
        auto *pickBtn = CubeUiAssembler::makeSidebarButton(u"Pick spectrum on plane click"_s);
        pickBtn->setEnabled(true);
        pickBtn->setDefaultAction(this->actionPickSpectrum3d);
        pickBtn->setToolTip(
                u"Click the cutting plane in the 3D view to extract the spectral profile at "
                u"that (RA, DEC) position into the probe plot."_s);
        cl->addWidget(pickBtn);
        appendToPage(page3dSettings, hdr, card);
    }

    // ─── Section: Slice Animation (→ 2D View Settings) ──────────────────────
    QPushButton *playBtn = nullptr;
    QComboBox   *fpsCombo = nullptr;
    QComboBox   *modeCombo = nullptr;
    {
        QWidget *card = nullptr;
        auto [hdr, cl] = buildSection(u"SLICE ANIMATION"_s, &card);
        playBtn = new QPushButton(u"▶  Play"_s, card);
        playBtn->setCheckable(true);
        playBtn->setChecked(this->actionPlaySlices->isChecked());
        cl->addWidget(playBtn);
        auto *fpsRow = new QHBoxLayout;
        fpsRow->setSpacing(6);
        fpsRow->addWidget(new QLabel(u"Speed"_s, card));
        // Predefined fps values only — matches the View › Animation Speed
        // menu radios and prevents the user typing a weird value the menu
        // can't reflect. Editable=false ensures no free-form entry.
        fpsCombo = new QComboBox(card);
        for (int fps : { 2, 5, 10, 15, 30 }) {
            fpsCombo->addItem(u"%1 fps"_s.arg(fps), fps);
        }
        const int initFpsIdx = fpsCombo->findData(this->animationFps);
        fpsCombo->setCurrentIndex(initFpsIdx >= 0 ? initFpsIdx : fpsCombo->findData(5));
        fpsRow->addWidget(fpsCombo, /*stretch=*/1);
        cl->addLayout(fpsRow);
        auto *modeRow = new QHBoxLayout;
        modeRow->setSpacing(6);
        modeRow->addWidget(new QLabel(u"Mode"_s, card));
        modeCombo = new QComboBox(card);
        modeCombo->addItem(u"Loop"_s,        static_cast<int>(AnimationMode::Loop));
        modeCombo->addItem(u"Bounce"_s,      static_cast<int>(AnimationMode::Bounce));
        modeCombo->addItem(u"Stop at End"_s, static_cast<int>(AnimationMode::Once));
        modeCombo->setCurrentIndex(modeCombo->findData(static_cast<int>(this->animationMode)));
        modeRow->addWidget(modeCombo, /*stretch=*/1);
        cl->addLayout(modeRow);
        appendToPage(page2dSettings, hdr, card);
        // Kept so the flat left dock can re-host them. This card is appended to
        // page2dSettings, which ends up inside a hidden holder — the controls
        // were fully built and wired and reachable from nowhere but the View
        // menu, while the dock's SLICE ANIMATION section held a line of text
        // pointing at the channel scrubber.
        this->m_animPlayBtn = playBtn;
        this->m_animFpsCombo = fpsCombo;
        this->m_animModeCombo = modeCombo;
    }

    // The three checkable toggles (Show cutting plane, Show 3D WCS axes,
    // Pick spectrum on plane click) are bound to their QAction via
    // QToolButton::setDefaultAction() in the section blocks above — Qt
    // takes care of bidirectional state sync, no manual wiring needed.

    // Play button ↔ actionPlaySlices, and label flips ▶/⏸
    const auto refreshPlayLabel = [playBtn](bool playing) {
        playBtn->setText(playing ? u"⏸  Pause"_s : u"▶  Play"_s);
    };
    refreshPlayLabel(playBtn->isChecked());
    QObject::connect(this->actionPlaySlices, &QAction::toggled, playBtn,
                     [playBtn, refreshPlayLabel](bool v) {
                         if (playBtn->isChecked() != v) {
                             const QSignalBlocker block(playBtn);
                             playBtn->setChecked(v);
                         }
                         refreshPlayLabel(v);
                     });
    QObject::connect(playBtn, &QPushButton::toggled, this->actionPlaySlices,
                     [this](bool v) {
                         if (this->actionPlaySlices->isChecked() != v) {
                             this->actionPlaySlices->setChecked(v);
                         }
                     });

    // Opacity slider ↔ cuttingPlaneOpacityGroup.
    QObject::connect(opacitySlider, &QSlider::valueChanged, this,
                     [this, opacityVal](int pct) {
                         opacityVal->setText(u"%1 %"_s.arg(pct));
                         this->setCuttingPlaneOpacity(pct / 100.0);
                         if (this->cuttingPlaneOpacityGroup) {
                             for (auto *a : this->cuttingPlaneOpacityGroup->actions()) {
                                 if (a->data().toInt() == pct) {
                                     const QSignalBlocker block(a);
                                     a->setChecked(true);
                                     break;
                                 }
                             }
                         }
                     });
    QObject::connect(this->cuttingPlaneOpacityGroup, &QActionGroup::triggered, opacitySlider,
                     [opacitySlider](QAction *a) {
                         const int pct = a->data().toInt();
                         if (opacitySlider->value() != pct) {
                             const QSignalBlocker block(opacitySlider);
                             opacitySlider->setValue(pct);
                         }
                     });

    // FPS combo ↔ animationFpsGroup. Only preset values are exposed; the
    // combo's currentData carries the fps int — no free-form entry possible.
    QObject::connect(fpsCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                     [this, fpsCombo](int) {
                         const int v = fpsCombo->currentData().toInt();
                         this->animationFps = std::max(1, v);
                         if (this->sliceAnimationTimer.isActive()) {
                             this->sliceAnimationTimer.start(
                                     std::max(1, 1000 / this->animationFps));
                         }
                         if (this->animationFpsGroup) {
                             for (auto *a : this->animationFpsGroup->actions()) {
                                 if (a->data().toInt() == v) {
                                     const QSignalBlocker block(a);
                                     a->setChecked(true);
                                     return;
                                 }
                             }
                         }
                     });
    QObject::connect(this->animationFpsGroup, &QActionGroup::triggered, fpsCombo,
                     [fpsCombo](QAction *a) {
                         const int v = a->data().toInt();
                         const int idx = fpsCombo->findData(v);
                         if (idx >= 0 && fpsCombo->currentIndex() != idx) {
                             const QSignalBlocker block(fpsCombo);
                             fpsCombo->setCurrentIndex(idx);
                         }
                     });

    // Mode combo ↔ animationModeGroup
    QObject::connect(modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                     [this, modeCombo](int) {
                         const auto m = static_cast<AnimationMode>(
                                 modeCombo->currentData().toInt());
                         this->animationMode = m;
                         this->animationDirection = +1;
                         if (this->animationModeGroup) {
                             for (auto *a : this->animationModeGroup->actions()) {
                                 if (a->data().toInt() == static_cast<int>(m)) {
                                     const QSignalBlocker block(a);
                                     a->setChecked(true);
                                     break;
                                 }
                             }
                         }
                     });
    QObject::connect(this->animationModeGroup, &QActionGroup::triggered, modeCombo,
                     [modeCombo](QAction *a) {
                         const int v = a->data().toInt();
                         const int idx = modeCombo->findData(v);
                         if (idx >= 0 && modeCombo->currentIndex() != idx) {
                             const QSignalBlocker block(modeCombo);
                             modeCombo->setCurrentIndex(idx);
                         }
                     });

    // Design #1d: the cube viewer has NO rail in the central widget. The setting
    // pages built above are migrated into the right-hand Inspector's Properties
    // tab by setupInspector(); the Tools page is superseded by the Inspector's
    // Analysis tab (kept alive but hidden so its QAction-mirror buttons don't
    // become stray top-level windows). Parent them to the window and hide until
    // setupInspector() reparents the ones it hosts.
    // Bug-class fix: never leave a CubeUiAssembler page as a free child of the
    // QMainWindow — a hidden page with no layout still paints its section headers
    // at (0,0), over the left Session Data dock. Park ALL pages inside one hidden
    // holder (a real container with a layout); setupInspector() reparents the
    // ones it shows out of it. Anything left behind stays contained and unpainted.
    auto *holder = new QWidget(this);
    holder->setObjectName(u"hiddenSidebarPageHolder"_s);
    holder->hide();
    auto *holderLayout = new QVBoxLayout(holder);
    holderLayout->setContentsMargins(0, 0, 0, 0);
    for (QWidget *p : { page3dSettings, page2dSettings, pageTools, pageInfoStats })
        holderLayout->addWidget(p);
    this->m_hiddenPageHolder  = holder;
    this->m_inspectorPage3d   = page3dSettings;
    this->m_inspectorPage2d   = page2dSettings;
    this->m_inspectorPageInfo = pageInfoStats;
    this->m_orphanToolsPage   = pageTools;

    // ── Bidirectional sync: rendering mode combo ↔ menu actions ──────────────
    QObject::connect(m_uiAssembler->renderModeCombo(), &SegmentedToggle::currentIndexChanged,
                     this, [this](int idx) {
        const bool wantIsosurface = (idx == 0);
        if (wantIsosurface == ui->actionIsosurface->isChecked())
            return;
        const QSignalBlocker b1(ui->actionIsosurface);
        const QSignalBlocker b2(ui->actionVolume);
        ui->actionIsosurface->setChecked(wantIsosurface);
        ui->actionVolume->setChecked(!wantIsosurface);
        this->updateVolumeModeVisibility(!wantIsosurface);
        this->changeCubeRender();
    });
    QObject::connect(ui->actionIsosurface, &QAction::toggled, this, [this](bool checked) {
        if (auto *c = m_uiAssembler->renderModeCombo(); checked && c && c->currentIndex() != 0) {
            const QSignalBlocker b(c);
            c->setCurrentIndex(0);
        }
        if (checked)
            this->updateVolumeModeVisibility(false);
        this->refreshVolumeColorbar();
    });
    QObject::connect(ui->actionVolume, &QAction::toggled, this, [this](bool checked) {
        if (auto *c = m_uiAssembler->renderModeCombo(); checked && c && c->currentIndex() != 1) {
            const QSignalBlocker b(c);
            c->setCurrentIndex(1);
        }
        if (checked)
            this->updateVolumeModeVisibility(true);
        this->refreshVolumeColorbar();
    });

    // ── Volume mode combo → apply blend mode ──────────────────────────────────
    QObject::connect(m_uiAssembler->volumeModeCombo(), &SegmentedToggle::currentIndexChanged,
                     this, [this](int idx) {
        this->applyVolumeBlendMode(idx);
        const QSignalBlocker b1(this->m_actionComposite);
        const QSignalBlocker b2(this->m_actionMIP);
        const QSignalBlocker b3(this->m_actionMinIP);
        if (this->m_actionComposite) this->m_actionComposite->setChecked(idx == 0);
        if (this->m_actionMIP)       this->m_actionMIP->setChecked(idx == 1);
        if (this->m_actionMinIP)     this->m_actionMinIP->setChecked(idx == 2);
        // Linked views: the sidebar path must broadcast the blend mode too — the
        // menu handler did, but the menu actions above are set under a QSignalBlocker
        // so blendGroup::triggered never fires here (that was the sync gap).
        if (this->m_linkViews && !this->m_applyingLinkedUpdate)
            this->broadcastLinkedBlendMode();
    });

    // ── LUT combo → apply 3D volume color map ────────────────────────────────
    QObject::connect(m_uiAssembler->lutCombo(), &QComboBox::currentTextChanged,
                     this, [this](const QString &name) {
        // "More maps…" is a request, not a map: the combo goes straight back to the
        // active one, so nothing that reads its text ever sees it, and the picker opens
        // on the activation below.
        if (visivo::colourmap::isMoreMaps(name)) {
            visivo::colourmap::show(m_uiAssembler->lutCombo(), this->m_activeColorMapName);
            return;
        }
        this->applyColorMapByName(name);
    });
    QObject::connect(m_uiAssembler->lutCombo(), &QComboBox::textActivated,
                     this, [this](const QString &name) {
        if (visivo::colourmap::isMoreMaps(name))
            this->pickVolumeColorMap();
    });

    // ── Bidirectional sync: 2D mode toggle ↔ actionSlice / actionMomentMap ───
    QObject::connect(m_uiAssembler->combo2dMode(), &SegmentedToggle::currentIndexChanged,
                     this, [this](int idx) {
        const bool wantSlice = (idx == 0);
        if (wantSlice == ui->actionSlice->isChecked())
            return;
        if (wantSlice) {
            const QSignalBlocker b1(ui->actionSlice);
            const QSignalBlocker b2(ui->actionMomentMap);
            ui->actionSlice->setChecked(true);
            ui->actionMomentMap->setChecked(false);
            this->update2dModeVisibility(true);
            this->changeImageRenderer();
        } else {
            this->requestMomentMode();
        }
    });
    QObject::connect(ui->actionSlice, &QAction::toggled, this, [this](bool checked) {
        if (checked) {
            m_uiAssembler->sync2dModeSidebar(true);
            this->update2dModeVisibility(true);
        }
    });
    QObject::connect(ui->actionMomentMap, &QAction::toggled, this, [this](bool checked) {
        if (checked) {
            m_uiAssembler->sync2dModeSidebar(false);
            this->update2dModeVisibility(false);
        }
    });

    // ── Slice LUT combo → apply slice color map ───────────────────────────────
    QObject::connect(m_uiAssembler->sliceLutCombo(), &QComboBox::currentTextChanged,
                     this, [this](const QString &name) {
        this->applySliceLutByName(name);
    });

    // ── Moment LUT combo → apply moment color map ─────────────────────────────
    QObject::connect(m_uiAssembler->momentLutCombo(), &QComboBox::currentTextChanged,
                     this, [this](const QString &name) {
        this->applyMomentLutByName(name);
    });

    // ── Advanced LUT editor buttons ───────────────────────────────────────────
    // 3D volume (inside m_colorMapCard — hidden automatically in Isosurface mode)
    QObject::connect(m_uiAssembler->lutEdit3dButton(), &QToolButton::clicked,
                     this, &vtkWindowCube::showLUTCustomizer3D);
    // 2D slice (inside m_sliceLutCard — hidden automatically in Moment mode)
    QObject::connect(m_uiAssembler->lutEditSliceButton(), &QToolButton::clicked,
                     this, &vtkWindowCube::showLUTCustomizer);
    // 2D moment (inside m_momentLutCard — hidden automatically in Slice mode)
    QObject::connect(m_uiAssembler->lutEditMomentButton(), &QToolButton::clicked,
                     this, &vtkWindowCube::showLUTCustomizer);

    // View menu toggles for the two docks. Both, in a pair: View could hide the
    // right-hand Inspector but said nothing about the left-hand Session Data
    // panel, although WorkspaceChrome has always been able to collapse either
    // (user report). A window with two docks and a menu entry for one of them
    // makes the other look like furniture rather than a panel.
    // Wired in setupInspector(), which runs after the docks exist.
    this->actionShowSessionPanel = new QAction(u"Session Data Panel"_s, this);
    this->actionShowSessionPanel->setCheckable(true);
    this->actionShowSessionPanel->setChecked(true);
    this->actionShowSessionPanel->setToolTip(
            u"Show the left-hand panel: this dataset's views and products, and the "
            u"display controls below them."_s);

    this->actionShowControlsSidebar = new QAction(u"Inspector Panel"_s, this);
    this->actionShowControlsSidebar->setCheckable(true);
    this->actionShowControlsSidebar->setChecked(true);
    this->actionShowControlsSidebar->setToolTip(
            u"Show the right-hand panel: Properties, Analysis tools, Parameters "
            u"(the active tool's settings and a product's provenance) and the "
            u"Copilot."_s);
}

void vtkWindowCube::setupWorkspaceDocks()
{
    // Allow docks to be nested and tabbed for maximum layout flexibility.
    this->setDockNestingEnabled(true);
    this->setDockOptions(QMainWindow::AllowNestedDocks
                         | QMainWindow::AllowTabbedDocks
                         | QMainWindow::AnimatedDocks);

    // Remove the viewer container (vtkCube + vtkImage) from the central layout.
    // The VTK widgets will be reparented into dock widgets below; the pointer
    // values (ui->vtkCube, ui->vtkImage) remain valid and all rendering code
    // continues to work without any changes.
    auto *mainLayout = qobject_cast<QHBoxLayout *>(ui->centralwidget->layout());
    mainLayout->removeWidget(ui->viewerContainer);
    ui->viewerContainer->hide();

    // The central widget now hosts the 3D/2D pane splitter (added below) — it is
    // the CENTRAL widget and must expand to take the residual space, with the
    // Session/Inspector docks flanking it. (Do NOT constrain it to Maximum, or
    // an empty/thin central steals priority from the docks.)
    ui->centralwidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    // Shared dock stylesheet. The title-bar text color tracks the theme so the
    // section labels stay legible whether the app shell is dark or light.
    const QString dockStyle =
            QStringLiteral(
                    "QDockWidget {"
                    "  border: 1px solid rgba(4, 138, 191, 0.22);"
                    "}"
                    "QDockWidget::title {"
                    "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
                    "      stop:0 rgba(4,138,191,0.18), stop:1 rgba(4,138,191,0.06));"
                    "  color: %1;"
                    "  font-size: 10px;"
                    "  font-weight: 600;"
                    "  text-transform: uppercase;"
                    "  padding: 5px 10px;"
                    "  border-bottom: 1px solid rgba(4, 138, 191, 0.20);"
                    "}"
                    "QDockWidget::close-button, QDockWidget::float-button {"
                    "  border: none;"
                    "  background: transparent;"
                    "  subcontrol-position: top right;"
                    "  subcontrol-origin: margin;"
                    "  top: 3px;"
                    "}"
                    "QDockWidget::close-button:hover, QDockWidget::float-button:hover {"
                    "  background: rgba(4, 138, 191, 0.25);"
                    "  border-radius: 3px;"
                    "}")
                    .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant()));

    // ── 3D View pane (goes into the central splitter, not a dock — design #1d)
    // The 3D and 2D views are the CENTRAL widget so QMainWindow gives them the
    // residual space; Session Data / Inspector are the only two docks flanking
    // them. (Views-as-docks + an empty central widget squeezed the viewports.)
    //
    // The 3D pane is a QStackedWidget so the user can flip between the local
    // QVTKOpenGLNativeWidget pipeline and a server-rendered JPEG stream.
    // ui->vtkCube becomes page 0 (Local); page 1 (Remote) is a container holding the
    // RemoteRenderWidget.
    this->m_renderStack = new QStackedWidget(this);

    // Local page (0): ui->vtkCube alone. What rendering has to say (full resolution
    // held back, a switch under way, a stream that stopped) is the chip in the 3-D
    // pane's header, never a banner over or above the data.
    auto *localContainer = new QWidget(this->m_renderStack);
    auto *localLayout = new QVBoxLayout(localContainer);
    localLayout->setContentsMargins(0, 0, 0, 0);
    localLayout->setSpacing(0);
    localLayout->addWidget(ui->vtkCube, 1);

    // Parented to the window until refreshPaneChrome() puts it in a pane header; it
    // stays hidden until then.
    this->m_renderHint = new RenderHintChip(this);
    QObject::connect(this->m_renderHint, &RenderHintChip::offerChosen, this,
                     [this](RenderHintChip::Offer offer) { this->onRenderHintChosen(offer); });

    this->m_renderStack->addWidget(localContainer);   // page 0 — Local

    this->m_remoteRenderContainer = new QWidget(this->m_renderStack);
    auto *remoteLayout = new QVBoxLayout(this->m_remoteRenderContainer);
    remoteLayout->setContentsMargins(0, 0, 0, 0);
    remoteLayout->setSpacing(0);

    this->m_remoteRenderWidget = new RemoteRenderWidget(this->m_remoteRenderContainer);
    remoteLayout->addWidget(this->m_remoteRenderWidget, 1);
    // §5.1b: watch the remote 3D surface so a press on it activates its pane and the
    // activating gesture is swallowed — the same click-to-activate rule the local VTK
    // widgets get (the filter runs before the widget's own mouse handlers).
    this->m_remoteRenderWidget->installEventFilter(this);
    // The channel slider floats over this page too: the backend frames the box above it.
    this->m_remoteRenderWidget->setBottomInset(ChannelOverlay::reservedHeight());

    this->m_renderStack->addWidget(this->m_remoteRenderContainer);  // page 1 — Remote
    this->m_renderStack->setCurrentIndex(0);

    Q_UNUSED(dockStyle);   // dock chrome no longer used for the view panes

    // ── Central pane splitter: 3D (left) + 2D (right) ────────────────────────
    // Reusing ui->centralwidget's layout keeps the views as the CENTRAL widget
    // (residual space) instead of leaving an empty central that competes with
    // the docks.
    this->m_paneSplitter = new QSplitter(Qt::Horizontal, ui->centralwidget);
    this->m_paneSplitter->setObjectName(u"paneSplitter"_s);
    this->m_paneSplitter->setChildrenCollapsible(false);
    // The 3-D view keeps the whole pane; its colour bars stand on an opaque plate over the view,
    // right of the box's framed area and clear of the data (#682, #846). They slide to the pane's
    // edge when a zoom or a pan brings the data up to them (the local view's camera is read
    // after each frame; a streamed or ray-traced page keeps the framed position).
    this->m_barColumn3d = ColourBarColumn::wrapOverlay(this->m_renderStack);
    this->m_renderHost = this->m_barColumn3d->parentWidget();
    // The channel slider spans the view and its strip (see channelOverlay): the
    // bars stand clear of it.
    ColourBarColumn::setBottomReserve(this->m_barColumn3d, ChannelOverlay::reservedHeight());
    // Page 0 of the stack is the local container that holds ui->vtkCube: that is the page whose
    // camera the client knows (the container, not the render widget inside it, is what the
    // stack shows).
    {
        auto cache = std::make_shared<CubeGeom::DataRightCache>();
        this->m_barColumn3d->followCamera(
                this->m_renderStack, this->m_renderStack->widget(0), ui->vtkCube,
                [this, cache](int width, int height) -> std::optional<double> {
                    auto *rw = ui->vtkCube->renderWindow();
                    auto *ren = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
                    return cache->get(ren, width, height);
                });
    }
    // The Remote page: the camera the backend draws with (scheduleRemoteCameraSnapshot), over the
    // cube's box in voxel coordinates: the session's world is the cube's voxels (pixel i centred
    // on i, x < remoteDatasetWidth), independent of any preview the local page shows; the plane
    // pick (handleRemotePlanePick) reads the same camera in the same frame and only afterwards
    // maps the hit to the local display world (cubeToDisplay). Read
    // after a turn, a wheel, a resize and when the stream goes live, not during a drag.
    this->m_barColumn3d->followCamera(
            this->m_renderStack, this->m_remoteRenderContainer, this->m_remoteRenderWidget,
            [this](int, int) -> std::optional<double> {
                if (!this->m_remoteStreamCamera || !this->m_remoteRenderWidget
                    || this->m_remoteStreamCameraSid != this->m_renderSessionId)
                    return std::nullopt;
                const std::array<double, 6> box = { -0.5, this->remoteDatasetWidth - 0.5,
                                                    -0.5, this->remoteDatasetHeight - 0.5,
                                                    -0.5, this->remoteDatasetDepth - 0.5 };
                const QRect frame = this->m_remoteRenderWidget->frameRect();
                return visivo::colourbar::streamedDataRightPx(*this->m_remoteStreamCamera, box, frame.x(),
                                                              frame.width(), frame.height());
            });
    // The ray-traced picture has no camera to read, and a streamed page the backend gave none
    // for is as blind: the bars stand beside the view there, never over data they cannot see.
    this->m_barColumn3d->keepBesideOn(this->m_renderStack, [this](QWidget *page) {
        if (this->m_rtView && page == this->m_rtView.data())
            return true;
        return page == this->m_remoteRenderContainer && !this->m_renderSessionId.isEmpty()
                && this->m_remoteStreamCameraSid == this->m_renderSessionId
                && this->m_remoteStreamHealth.blind();
    });
    QObject::connect(ui->vtkCube, &QOpenGLWidget::frameSwapped, this, [column = QPointer(this->m_barColumn3d)]() {
        if (column)
            column->updateAside();
    });
    // The plate is the ground of the page on screen (visivo::renderbg), not a copy of it.
    this->m_barColumn3d->followPageBackground(this->m_renderStack, [this](QWidget *page) {
        const auto rgb = visivo::renderbg::cube(page == this->m_rtView.data()
                                                        ? visivo::renderbg::Page::Raytraced
                                                        : visivo::renderbg::Page::Local);
        return QColor::fromRgbF(rgb[0], rgb[1], rgb[2]);
    });
    this->m_paneSplitter->addWidget(this->m_renderHost);    // 3D pane
    this->m_paneSplitter->addWidget(ui->vtkImage);          // 2D pane
    this->m_paneSplitter->setStretchFactor(0, 1);
    this->m_paneSplitter->setStretchFactor(1, 1);
    mainLayout->addWidget(this->m_paneSplitter);
    // dockCubeView / dockSliceView intentionally stay null — the views are no
    // longer docks; applyPaneLayout()/resetWorkspaceLayout() drive the splitter.

    // Equalise the two panes once the splitter has a real width.
    QTimer::singleShot(0, this, [this]() {
        if (!this->m_paneSplitter) return;
        const int w = std::max(400, this->m_paneSplitter->width());
        this->m_paneSplitter->setSizes({ w / 2, w / 2 });
    });
}

void vtkWindowCube::resetWorkspaceLayout()
{
    // §3.1: "Reset layout" re-applies the current pane count through the slot model
    // (equalising the splitters) — it no longer pokes individual frames.
    if (!this->m_paneSplitter)
        return;
    this->applyPaneLayout(this->m_paneCount);
    const int w = std::max(400, this->m_paneSplitter->width());
    this->m_paneSplitter->setSizes({ w / 2, w / 2 });
}

void vtkWindowCube::refreshRenderHint()
{
    // Soft recommendation — DO NOT auto-switch. The local preview is already
    // useful and the user might be happy with it; the chip in the 3-D pane header
    // only says that full resolution is held back and offers the way to it. This
    // trades a 150-ms auto-switch (used to feel pushy on medium cubes) for a
    // calmer, opt-in flow that respects whatever the user is already looking at.
    if (!this->m_renderHint)
        return;
    // A switch under way, or a failure, owns the chip until it is cleared.
    if (this->m_remoteSwitchInProgress || this->m_renderHintProblem)
        return;
    // Streaming from the backend: the header's Remote switch already says so.
    if (this->m_effectiveRenderMode == RenderMode::Remote) {
        this->m_renderHint->clearHint();
        return;
    }
    // Raw QSettings, not Settings: this function is called again when the
    // backend's capability arrives, and that constructor launches python3 with
    // 30-second synchronous waits to find an interpreter — twice would be two of
    // them. Default and clamp mirror Settings::getLocalFullThresholdMb.
    CubeRenderHint::Input in;
    in.thresholdMb = [] {
        QSettings raw(vtkWindowCube::settingsIniPath(), QSettings::IniFormat);
        const int v = raw.value(QStringLiteral("Cube/local_full_threshold_mb"), 256).toInt();
        return std::clamp(v, 16, 16384);
    }();
    in.cubeMb = (static_cast<double>(this->remoteDatasetWidth)
                 * static_cast<double>(this->remoteDatasetHeight)
                 * static_cast<double>(this->remoteDatasetDepth)
                 * 4.0) / (1024.0 * 1024.0);
    in.backendTagged = (this->recommendedLoadMode == QLatin1String("preview_only"));
    in.dismissed = vtkWindowCube::remoteRecommendDismissed().contains(this->remoteRecommendKey());
    in.haveBackendUrl = !this->remoteBackendUrl.isEmpty();
    // What the status bar's "Full resolution" / "ROI / subvolume" goes by: a
    // high-resolution image held here (the whole cube or a crop) is not a preview.
    in.fullGridRequested = this->usingHighResCube
            || this->remoteCubeDisplayState == RemoteCubeDisplayState::LoadingFullResolution;
    // What switching buys depends on WHERE the backend is. Not a memory
    // argument: the backend's render session feeds the WHOLE cube to
    // vtkGPUVolumeRayCastMapper exactly as the desktop does
    // (render_session/_scene.py), so it is not out-of-core and on this machine it
    // is the same GPU. With a local backend the honest gain is RESOLUTION, paid
    // for with a per-frame encode; with a remote one the transfer is the point.
    in.localBackend = this->backendIsLocal();
    in.canRenderRemotely = this->m_serverSideRenderingAvailable;
    if (this->m_previewStride > 1)
        in.previewPhrase = CubeLodStatus::samplingPhrase(this->m_previewSource, this->m_previewLevel,
                                                         this->m_previewStride);
    qDebug().noquote() << QStringLiteral(
            "[remote-render] auto-decision cube=%1MB threshold=%2MB "
            "backend_hint=%3 -> recommendRemote=%4")
                                  .arg(in.cubeMb, 0, 'f', 1)
                                  .arg(in.thresholdMb)
                                  .arg(this->recommendedLoadMode)
                                  .arg((in.cubeMb > in.thresholdMb || in.backendTagged) ? "yes" : "no");
    if (CubeRenderHint::wanted(in)) {
        const CubeRenderHint::Hint h = CubeRenderHint::hint(in);
        RenderHintChip::Offers offers = RenderHintChip::OfferHide;
        if (h.offerLoadFull)
            offers |= RenderHintChip::OfferLoadFull;
        if (h.offerRemote)
            offers |= RenderHintChip::OfferRemote;
        this->m_renderHint->setHint(h.text, h.tooltip, offers);
    } else if (this->m_renderHint->hasHint()) {
        // The other direction: a dismissal recorded elsewhere, or a threshold raised
        // between two refreshes, must take an already visible chip away.
        this->m_renderHint->clearHint();
    }
}

void vtkWindowCube::showRenderHint(const QString &text, RenderHintChip::Offers offers)
{
    if (!this->m_renderHint)
        return;
    this->m_renderHintProblem = true;
    // Leaving the queue is what "back to Local" means while a place is held.
    this->m_renderHint->setLocalText(this->m_remoteQueueUiShown ? u"Give up place"_s
                                                                 : u"Switch to Local"_s);
    this->m_renderHint->setHint(text, text, offers);
}

void vtkWindowCube::clearRenderHint()
{
    this->m_renderHintProblem = false;
    if (this->m_renderHint)
        this->m_renderHint->clearHint();
}

void vtkWindowCube::onRenderHintChosen(RenderHintChip::Offer offer)
{
    switch (offer) {
    case RenderHintChip::OfferLoadFull:
        this->clearRenderHint();
        this->startFullResolutionLoad();
        break;
    case RenderHintChip::OfferRemote:
        this->m_renderHintProblem = false;   // a new attempt: it will say how it goes
        this->applyRenderMode(RenderMode::Remote, true);
        break;
    case RenderHintChip::OfferReconnect:
        this->runRemoteReconnectStep(this->m_remoteReconnect.userReconnect());
        break;
    case RenderHintChip::OfferLocal:
        // Back to Local without tearing the session down: switching to Remote
        // again later reuses it without paying the EGL warm-up cost.
        this->applyRenderMode(RenderMode::Local, true);
        break;
    case RenderHintChip::OfferHide:
        this->clearRenderHint();
        // Remembered per dataset. Hiding it for this window only meant the
        // suggestion came back on every single open of the same cube, which is
        // what made it read as nagging (user report).
        vtkWindowCube::dismissRemoteRecommend(this->remoteRecommendKey());
        break;
    case RenderHintChip::OfferNone:
        break;
    }
}

void vtkWindowCube::setupRenderModeUi()
{
    // Status-bar pill — created here so updateRenderModeBadges() can rely
    // on it existing immediately even before the first mode switch.
    this->m_renderModeBadge = new QLabel(u"Render: LOCAL"_s, this);
    this->m_renderModeBadge->setStyleSheet(
            u"QLabel {"
            u"  padding: 1px 8px; margin-right: 6px;"
            u"  border-radius: 9px;"
            u"  background: rgba(120, 120, 120, 0.18);"
            u"  color: palette(window-text);"
            u"  font-size: 10px; font-weight: 600;"
            u"  text-transform: uppercase; letter-spacing: 0.04em;"
            u"}"_s);
    this->statusBar()->addPermanentWidget(this->m_renderModeBadge);

    this->m_renderFpsBadge = new QLabel(QString(), this);
    this->m_renderFpsBadge->setStyleSheet(
            u"QLabel { padding: 1px 6px; color: palette(window-text); }"_s);
    this->m_renderFpsBadge->hide();   // only visible while in Remote mode
    this->statusBar()->addPermanentWidget(this->m_renderFpsBadge);

    // View → Rendering submenu.
    auto *renderMenu = ui->menuView->addMenu(u"Rendering"_s);
    this->m_menuRenderMode = renderMenu;   // regroupViewMenu() puts it back in place
    auto *renderGroup = new QActionGroup(this);
    renderGroup->setExclusive(true);

    this->m_actionRenderAuto = renderMenu->addAction(u"Auto"_s);
    this->m_actionRenderAuto->setCheckable(true);
    this->m_actionRenderAuto->setChecked(true);
    this->m_actionRenderAuto->setToolTip(
            u"Pick Local or Remote based on dataset size and backend support"_s);
    renderGroup->addAction(this->m_actionRenderAuto);

    this->m_actionRenderLocal = renderMenu->addAction(u"Local (CPU/GPU on this machine)"_s);
    this->m_actionRenderLocal->setCheckable(true);
    renderGroup->addAction(this->m_actionRenderLocal);

    this->m_actionRenderRemote = renderMenu->addAction(u"Remote (GPU on backend)"_s);
    this->m_actionRenderRemote->setCheckable(true);
    this->m_actionRenderRemote->setToolTip(
            u"Stream JPEG frames from an EGL-equipped backend over WebSocket"_s);
    renderGroup->addAction(this->m_actionRenderRemote);

    QObject::connect(this->m_actionRenderAuto, &QAction::triggered, this,
                     [this]() { this->applyRenderMode(RenderMode::Auto, true); });
    QObject::connect(this->m_actionRenderLocal, &QAction::triggered, this,
                     [this]() { this->applyRenderMode(RenderMode::Local, true); });
    QObject::connect(this->m_actionRenderRemote, &QAction::triggered, this,
                     [this]() { this->applyRenderMode(RenderMode::Remote, true); });

    // RemoteRenderWidget → status-bar wiring. Safe to connect now even
    // before any session exists; the widget just stays silent.
    if (this->m_remoteRenderWidget) {
        QObject::connect(this->m_remoteRenderWidget,
                         &RemoteRenderWidget::framesPerSecondChanged,
                         this, &vtkWindowCube::onRemoteRenderFpsChanged);
        QObject::connect(this->m_remoteRenderWidget,
                         &RemoteRenderWidget::connectionStateChanged,
                         this, &vtkWindowCube::onRemoteRenderConnectionStateChanged);
        // The session's camera, kept for a session that replaces a lost one.
        QObject::connect(this->m_remoteRenderWidget, &RemoteRenderWidget::viewTurnedByUser,
                         this, &vtkWindowCube::scheduleRemoteCameraSnapshot);
        // The camera the colour bars place themselves by is read once the resize has reached
        // the backend, not at the widget's Resize event (its debounce is as long as the read's).
        QObject::connect(this->m_remoteRenderWidget, &RemoteRenderWidget::resizeSent,
                         this, &vtkWindowCube::scheduleRemoteCameraSnapshot);
        // Pick Spectrum on Plane Click: the picture has no scene of its own.
        QObject::connect(this->m_remoteRenderWidget, &RemoteRenderWidget::viewClicked, this,
                         &vtkWindowCube::handleRemotePlanePick);
    }

    this->refreshRenderHint();

    this->updateRenderModeBadges();
}

void vtkWindowCube::setupCubeRenderer()
{
    vtkNew<vtkRenderer> ren;
    ren->SetBackground(visivo::renderbg::kCube[0], visivo::renderbg::kCube[1], visivo::renderbg::kCube[2]);   // #000004 — scientific colormaps need black (VisivoTheme.h)

    vtkNew<vtkGenericOpenGLRenderWindow> win;
    win->AddRenderer(ren);
    ui->vtkCube->setRenderWindow(win);
    ui->vtkCube->setEnableTouchEventProcessing(false);

    // Isosurface
    this->isosurfaceFilter->SetInputConnection(this->cubeDisplaySource->GetOutputPort());
    this->isosurfaceFilter->SetValue(0, this->lowerBound);
    vtkNew<vtkPolyDataMapper> isosurfaceMapper;
    isosurfaceMapper->SetInputConnection(this->isosurfaceFilter->GetOutputPort());
    isosurfaceMapper->ScalarVisibilityOff();
    this->isosurface->SetMapper(isosurfaceMapper);
    this->isosurface->GetProperty()->SetColor(1., 0.5, 1.);
    // Isosurface visibility managed by scheduleIsosurfaceRecompute / setCubeRenderModeLocally

    // Volume
    const auto cubeImage = vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
    const double cubeRange[2] = { this->currentCubeVisibleRange[0], this->currentCubeVisibleRange[1] };
    vtkNew<vtkLookupTable> lutVolume;
    LutScale::setRange(lutVolume, this->m_volumeScaleMode, cubeRange[0], cubeRange[1]);
    ColorMaps::SetColorMap(lutVolume);
    ColorMaps::SetColorTransferFunction(lutVolume, this->volumeColorTransferFunction);
    this->volumeColorTransferFunction->SetObjectName(lutVolume->GetObjectName());
    // Opacity transfer function. Previous defaults (5% at threshold, 30% at
    // max) made the volume rendering near-invisible — even the brightest
    // peaks topped out at 30% opacity, indistinguishable from background.
    // The new ramp goes:
    //     sentinel / min  → 0.0    (fully transparent: blanks + below-noise)
    //     lowerBound      → 0.12   (faint emission becomes visible)
    //     midpoint        → 0.45   (mid-range structures stand out)
    //     max             → 0.85   (peaks read clearly without saturating)
    // This produces a much more legible default render for HI / molecular
    // cubes whose emission is concentrated in the lower half of the range.
    // Users can still customise via the LUT editor (3D View → Advanced…).
    const double midpoint = 0.5 * (this->lowerBound + cubeRange[1]);
    this->volumeOpacity->RemoveAllPoints();
    this->volumeOpacity->AddPoint(this->currentCubeInvisibleSentinel, 0.0);
    this->volumeOpacity->AddPoint(cubeRange[0],    0.0);
    this->volumeOpacity->AddPoint(this->lowerBound, 0.12);
    this->volumeOpacity->AddPoint(midpoint,         0.45);
    this->volumeOpacity->AddPoint(cubeRange[1],     0.85);
    vtkNew<vtkVolumeProperty> volumeProperty;
    volumeProperty->SetColor(this->volumeColorTransferFunction);
    volumeProperty->SetScalarOpacity(this->volumeOpacity);
    // Linear, but MinIP reads the voxels as they are (visivo::defmask::interpolationFor).
    this->setVolumeInterpolation(volumeProperty, this->m_volumeBlendMode);
    vtkNew<vtkGPUVolumeRayCastMapper> volumeMapper;
    volumeMapper->SetInputConnection(this->cubeDisplaySource->GetOutputPort());
    // The mode chosen so far (Composite unless set before the volume existed,
    // e.g. MIP for a SoFiA-2 label mask, or picked before a rebuild).
    if (this->m_volumeBlendMode == 1)
        volumeMapper->SetBlendModeToMaximumIntensity();
    else if (this->m_volumeBlendMode == 2)
        volumeMapper->SetBlendModeToMinimumIntensity();
    else
        volumeMapper->SetBlendModeToComposite();
    // Lower sample density during interaction so frames stay responsive
    // immediately after a full-resolution swap (when GPU caches are cold).
    volumeMapper->SetAutoAdjustSampleDistances(1);
    volumeMapper->SetUseJittering(1);
    this->volumeMapper = volumeMapper;       // keep reference for blend-mode changes
    this->volume->SetMapper(volumeMapper);
    this->volume->SetProperty(volumeProperty);
    // By default, we show the isosurface

    // Outline
    vtkNew<vtkOutlineFilter> outline;
    outline->SetInputConnection(this->cubeDisplaySource->GetOutputPort());
    vtkNew<vtkPolyDataMapper> outlineMapper;
    outlineMapper->SetInputConnection(outline->GetOutputPort());
    vtkNew<vtkActor> outlineActor;
    outlineActor->SetMapper(outlineMapper);
    ren->AddViewProp(outlineActor);

    // ── Noise-region preview cube (3D) ────────────────────────────────────
    // Semi-transparent amber box inside the volume that mirrors the slice's
    // (x0..x1, y0..y1) rectangle and extrudes it along Z over the user's
    // chosen channel range. Two actors share the same cube source: a
    // filled-face actor at low opacity (translucent fill) and a wireframe
    // actor at higher opacity (crisp edges). Both default to hidden — they
    // get bounds and visibility from setNoiseRegionPreview() while the
    // NoiseRegionBlock is open and through the result dialog's lifetime.
    {
        vtkNew<vtkPolyDataMapper> faceMapper;
        faceMapper->SetInputConnection(this->noisePreviewCubeSource->GetOutputPort());
        faceMapper->ScalarVisibilityOff();
        this->noisePreviewCubeFaceActor->SetMapper(faceMapper);
        this->noisePreviewCubeFaceActor->GetProperty()->SetColor(0.95, 0.65, 0.15);
        this->noisePreviewCubeFaceActor->GetProperty()->SetOpacity(0.18);
        this->noisePreviewCubeFaceActor->GetProperty()->SetRepresentationToSurface();
        this->noisePreviewCubeFaceActor->GetProperty()->LightingOff();
        this->noisePreviewCubeFaceActor->PickableOff();
        this->noisePreviewCubeFaceActor->VisibilityOff();
        ren->AddViewProp(this->noisePreviewCubeFaceActor);

        vtkNew<vtkPolyDataMapper> edgeMapper;
        edgeMapper->SetInputConnection(this->noisePreviewCubeSource->GetOutputPort());
        edgeMapper->ScalarVisibilityOff();
        this->noisePreviewCubeEdgeActor->SetMapper(edgeMapper);
        this->noisePreviewCubeEdgeActor->GetProperty()->SetColor(0.95, 0.65, 0.15);
        this->noisePreviewCubeEdgeActor->GetProperty()->SetOpacity(0.95);
        this->noisePreviewCubeEdgeActor->GetProperty()->SetRepresentationToWireframe();
        this->noisePreviewCubeEdgeActor->GetProperty()->SetLineWidth(2.0);
        this->noisePreviewCubeEdgeActor->GetProperty()->LightingOff();
        this->noisePreviewCubeEdgeActor->PickableOff();
        this->noisePreviewCubeEdgeActor->VisibilityOff();
        ren->AddViewProp(this->noisePreviewCubeEdgeActor);
    }

    {
        // The cutting plane shows the actual 2D slice content textured onto
        // the plane in the 3D view (instead of a plain green fill). The
        // texture pipeline reuses sliceColors → it updates automatically
        // whenever a new slice tile arrives via remoteSliceDisplaySource.
        // vtkPlaneSource emits texture coordinates (origin→(0,0), point1→
        // (1,0), point2→(0,1)) that match the slice image orientation.
        vtkNew<vtkPolyDataMapper> planeMapper;
        planeMapper->SetInputConnection(this->remoteCuttingPlaneSource->GetOutputPort());
        planeMapper->ScalarVisibilityOff();
        this->remoteCuttingPlaneActor->SetMapper(planeMapper);

        // The slice texture is attached AFTER setupSliceRenderer() finishes
        // (see the ctor). Here we only configure the fill: a translucent white
        // surface under whatever the texture shows. The border is a separate
        // actor below, because an edge drawn by THIS actor is modulated by the
        // texture and vanishes on any channel whose data is near the bottom of
        // the colour map.
        this->remoteCuttingPlaneActor->GetProperty()->SetColor(1.0, 1.0, 1.0);
        this->remoteCuttingPlaneActor->GetProperty()->SetOpacity(0.5);
        // No edges on this one: they are modulated by the texture, so on a
        // dark slice they disappear with it, and on a bright one they change
        // colour. remoteCuttingPlaneEdgeActor below draws the border instead,
        // at a constant colour, whatever the channel holds.
        this->remoteCuttingPlaneActor->GetProperty()->EdgeVisibilityOff();
        this->remoteCuttingPlaneActor->GetProperty()->LightingOff();
        this->remoteCuttingPlaneActor->GetProperty()->BackfaceCullingOff();
        this->remoteCuttingPlaneActor->GetProperty()->FrontfaceCullingOff();
        this->remoteCuttingPlaneActor->VisibilityOn();
        ren->AddViewProp(this->remoteCuttingPlaneActor);

        // Border: same geometry, no texture, drawn as a wireframe. This is
        // what makes the plane findable on a channel whose data is empty.
        vtkNew<vtkPolyDataMapper> edgeMapper;
        edgeMapper->SetInputConnection(this->remoteCuttingPlaneSource->GetOutputPort());
        edgeMapper->ScalarVisibilityOff();
        this->remoteCuttingPlaneEdgeActor->SetMapper(edgeMapper);
        auto *edgeProp = this->remoteCuttingPlaneEdgeActor->GetProperty();
        edgeProp->SetRepresentationToWireframe();
        edgeProp->SetColor(1.0, 0.25, 0.25);
        edgeProp->SetLineWidth(2.0);
        edgeProp->LightingOff();
        edgeProp->SetOpacity(1.0);
        this->remoteCuttingPlaneEdgeActor->SetVisibility(
                this->remoteCuttingPlaneActor->GetVisibility());
        // From here on the two are set together, never separately — see
        // setRemoteCuttingPlaneVisible().
        this->remoteCuttingPlaneEdgeActor->PickableOff();
        ren->AddViewProp(this->remoteCuttingPlaneEdgeActor);
        qDebug().noquote()
                << QStringLiteral("[remote-plane] actor added renderer=%1 actor=%2 visible=%3")
                           .arg(reinterpret_cast<quintptr>(ren.GetPointer()), 0, 16)
                           .arg(reinterpret_cast<quintptr>(this->remoteCuttingPlaneActor.GetPointer()),
                                0, 16)
                           .arg(this->remoteCuttingPlaneActor->GetVisibility());
    }

    // Slice overlay in cube renderer not used in backend mode; cutting plane actor serves this role.

    // Axes
    vtkNew<vtkAxesActor> axes;
    this->axesWidget->SetOrientationMarker(axes);
    this->axesWidget->SetInteractor(win->GetInteractor());
    this->axesWidget->SetEnabled(1);
    this->axesWidget->InteractiveOff();

    // ── Loading placeholder text actor ────────────────────────────────────────
    // Shown until the first real volume preview arrives from the backend.
    // Hidden (VisibilityOff) in remotePreviewWatcher::finished.
    {
        auto *prop = this->m_cube3dLoadingActor->GetTextProperty();
        prop->SetFontSize(16);
        double r, g, b;
        ThemeManager::instance().vtkTextColor(r, g, b);
        prop->SetColor(r, g, b);
        prop->SetJustificationToCentered();
        prop->SetVerticalJustificationToCentered();
        prop->BoldOff();
        prop->ShadowOff();
        this->m_cube3dLoadingActor->SetInput("Loading 3D view\xe2\x80\xa6");  // UTF-8 ellipsis
        this->m_cube3dLoadingActor->GetPositionCoordinate()
                ->SetCoordinateSystemToNormalizedViewport();
        this->m_cube3dLoadingActor->SetPosition(0.5, 0.5);
        this->m_cube3dLoadingActor->VisibilityOn();
        ren->AddViewProp(this->m_cube3dLoadingActor);

        QObject::connect(&ThemeManager::instance(), &ThemeManager::themeChanged,
                         this, [this](EffectiveTheme) {
                             double tr, tg, tb;
                             ThemeManager::instance().vtkTextColor(tr, tg, tb);
                             this->m_cube3dLoadingActor->GetTextProperty()->SetColor(tr, tg, tb);
                         });
    }

    ren->ResetCamera();
    win->Render();
    // The box must stay in view when the pane changes shape (eventFilter, QEvent::Resize).
    ui->vtkCube->installEventFilter(this);
    // VTK's built-in "r" calls ResetCamera() on its own, which ignores the channel strip and
    // the pane shape: this runs first and takes the key.
    this->m_cubeResetKeyCommand = vtkSmartPointer<vtkCallbackCommand>::New();
    this->m_cubeResetKeyCommand->SetClientData(this);
    this->m_cubeResetKeyCommand->SetCallback(&vtkWindowCube::cubeCharCallback);
    win->GetInteractor()->AddObserver(vtkCommand::CharEvent, this->m_cubeResetKeyCommand, 10.0f);

    ren->GetActiveCamera()->GetPosition(this->initialCameraPosition);
    ren->GetActiveCamera()->GetFocalPoint(this->initialCameraFocalPoint);
}

void vtkWindowCube::setupSliceRenderer()
{
    this->sliceWcsOverlayInitialized = false;
    vtkNew<vtkRenderer> ren;
    ren->SetBackground(0.0, 0.0, 0.0157);   // #000004 — scientific colormaps need black (VisivoTheme.h)
    ren->GetActiveCamera()->ParallelProjectionOn();

    this->sliceWin->AddRenderer(ren);
    ui->vtkImage->setRenderWindow(this->sliceWin);
    ui->vtkImage->setEnableTouchEventProcessing(false);

    vtkNew<vtkInteractorStyleImage> style;
    this->sliceWin->GetInteractor()->SetInteractorStyle(style);
    this->sliceWin->GetInteractor()->AddObserver(vtkCommand::MouseMoveEvent, this,
                                                 &vtkWindowCube::mouseCallback);
    this->sliceWin->GetInteractor()->AddObserver(vtkCommand::LeftButtonPressEvent, this,
                                                 &vtkWindowCube::toggleProbeFreeze);
    this->sliceWin->GetInteractor()->AddObserver(vtkCommand::LeftButtonReleaseEvent, this,
                                                 &vtkWindowCube::finishRegionInteraction);
    this->sliceWin->GetInteractor()->AddObserver(vtkCommand::RightButtonPressEvent, this,
                                                 &vtkWindowCube::finalizePvInteraction);
    this->sliceWin->GetInteractor()->AddObserver(vtkCommand::LeftButtonDoubleClickEvent, this,
                                                 &vtkWindowCube::finalizePvInteraction);
    // STEP6-P1 / #358: the 2-D slice participates in the Linked-2D camera. It watches the frames,
    // not the interactor: a camera moved by a key (Shift+R) or by code raises no interaction
    // event. Comparing one pose per frame is cheap, and only a change schedules a send.
    this->m_sliceFrameTags.push_back(
            this->sliceWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::onSliceCameraFrame));
    this->coordinate->SetCoordinateSystemToDisplay();
    this->coordinate->SetViewport(ren);

    // Slice — remote backend always provides slice tiles; initialize with a placeholder.
    this->lutSlice->SetTableRange(0., 0.);
    // Blank (NaN) pixels — masked / removed / off-footprint — render TRANSPARENT so
    // they read as empty background, not an opaque white silhouette that looks like
    // leftover data (matters e.g. for a Kinematic-Lasso "Remove" residual cube).
    this->lutSlice->SetNanColor(0., 0., 0., 0.);
    ColorMaps::SetColorMap(this->lutSlice);
    {
        auto *img = vtkImageData::SafeDownCast(this->remoteSliceDisplaySource->GetOutputDataObject(0));
        if (img) {
            this->sliceColors->SetInputData(img);
        } else {
            this->sliceColors->SetInputData(createPlaceholderImageData());
        }
    }
    this->sliceColors->SetLookupTable(this->lutSlice);
    vtkNew<vtkImageSliceMapper> sliceMapper;
    sliceMapper->SetInputConnection(this->sliceColors->GetOutputPort());
    sliceMapper->BorderOn();
    vtkNew<vtkImageSlice> sliceActor;
    sliceActor->SetMapper(sliceMapper);
    sliceActor->GetProperty()->SetInterpolationTypeToNearest();
    // The channel and, over it, the finer detail of the part on screen (issue #381): coplanar,
    // so they are layers of one stack rather than two props fighting for the same depth.
    this->m_sliceDetailColors->SetLookupTable(this->lutSlice);
    this->m_sliceDetailColors->SetInputData(createPlaceholderImageData());
    vtkNew<vtkImageSliceMapper> sliceDetailMapper;
    sliceDetailMapper->SetInputConnection(this->m_sliceDetailColors->GetOutputPort());
    sliceDetailMapper->BorderOn();
    this->m_sliceDetailActor->SetMapper(sliceDetailMapper);
    this->m_sliceDetailActor->GetProperty()->SetInterpolationTypeToNearest();
    this->m_sliceDetailActor->GetProperty()->SetLayerNumber(1);
    this->m_sliceDetailActor->PickableOff();
    this->m_sliceDetailActor->VisibilityOff();
    vtkNew<vtkImageStack> sliceStack;
    sliceStack->AddImage(sliceActor);
    sliceStack->AddImage(this->m_sliceDetailActor);
    sliceStack->SetActiveLayer(0);
    ren->AddViewProp(sliceStack);
    // The fields added to a simulation (issue #525) draw one more image in this
    // stack and hide the slice under it.
    this->m_fieldViews = std::make_unique<SimFieldViews>();
    this->m_fieldViews->base = sliceActor.Get();
    this->m_fieldViews->stack = sliceStack.Get();
    this->watchSliceLutForFields();
    this->m_sliceDetailTimer.setSingleShot(true);
    this->m_sliceDetailTimer.setInterval(300);
    connect(&this->m_sliceDetailTimer, &QTimer::timeout, this, &vtkWindowCube::refreshSliceDetail,
            Qt::UniqueConnection);
    this->m_probeExactTimer.setSingleShot(true);
    this->m_probeExactTimer.setInterval(120);
    connect(&this->m_probeExactTimer, &QTimer::timeout, this,
            &vtkWindowCube::fetchExactProbeValue, Qt::UniqueConnection);

    // Colour bar: the one bar of every view (#682), in the gutter right of the image;
    // layout2dPane() levels it with the image once there is a data area.
    this->m_sliceBar = new LutColourBar(ui->vtkImage, this);
    this->m_sliceBar->setLookupTable(this->lutSlice);
    this->m_sliceBar->setScale([this] { return std::make_pair(m_sliceScaleMode, m_sliceScaleGamma); });
    this->m_sliceBar->setTitle(this->volumeBarTitle());
    // The bar keeps room for the widest label of the whole cube, so it does not change width
    // as the channels play and the slice beside it does not change scale (#841).
    this->m_sliceBar->setLabelHull([this] { return this->volumeDataRange(); });
    this->m_sliceBar->setKeepWidestLabels(true);
    // The cutting plane in the 3-D view is coloured by this table (Isosurface mode shows its
    // bar there): when the slice's colours or range change, that bar follows (#840).
    // The same signal repaints the cutting plane, whose colours are this table's, and
    // keeps its picker under the 3-D Layers on it: one place for every change of the table.
    QObject::connect(this->m_sliceBar, &LutColourBar::refreshed, this, [this]() {
        if (this->m_volumeColorbar)
            this->updateVolumeBar();
        this->onSliceLutChanged();
    });
    this->m_sliceBar->setShown(true);

    // Contours
    this->setupContours(ren);

    // Legend: local AstroUtils-based legend not used in backend mode; remote WCS overlay actors are used instead.
    ren->AddViewProp(this->sliceOverlayXAxis);
    ren->AddViewProp(this->sliceOverlayYAxis);
    ren->AddViewProp(this->sliceOverlayXTitleActor);
    ren->AddViewProp(this->sliceOverlayYTitleActor);
    vtkNew<vtkPolyDataMapper> sliceProbeHorizontalMapper;
    sliceProbeHorizontalMapper->SetInputConnection(this->sliceProbeHorizontalLine->GetOutputPort());
    this->sliceProbeHorizontalActor->SetMapper(sliceProbeHorizontalMapper);
    this->sliceProbeHorizontalActor->GetProperty()->SetColor(1.0, 0.85, 0.1);
    this->sliceProbeHorizontalActor->GetProperty()->SetLineWidth(1.5);
    this->sliceProbeHorizontalActor->VisibilityOff();
    ren->AddActor(this->sliceProbeHorizontalActor);
    vtkNew<vtkPolyDataMapper> sliceProbeVerticalMapper;
    sliceProbeVerticalMapper->SetInputConnection(this->sliceProbeVerticalLine->GetOutputPort());
    this->sliceProbeVerticalActor->SetMapper(sliceProbeVerticalMapper);
    this->sliceProbeVerticalActor->GetProperty()->SetColor(1.0, 0.85, 0.1);
    this->sliceProbeVerticalActor->GetProperty()->SetLineWidth(1.5);
    this->sliceProbeVerticalActor->VisibilityOff();
    ren->AddActor(this->sliceProbeVerticalActor);
    this->catalogueOverlayData->SetPoints(this->catalogueOverlayPoints);
    this->catalogueOverlayData->SetLines(this->catalogueOverlayCells);
    vtkNew<vtkPolyDataMapper> sliceCatalogueOverlayMapper;
    sliceCatalogueOverlayMapper->SetInputData(this->catalogueOverlayData);
    this->sliceCatalogueOverlayActor->SetMapper(sliceCatalogueOverlayMapper);
    this->sliceCatalogueOverlayActor->GetProperty()->SetColor(1.0, 0.45, 0.15);
    this->sliceCatalogueOverlayActor->GetProperty()->SetLineWidth(1.5);
    this->sliceCatalogueOverlayActor->VisibilityOff();
    ren->AddActor(this->sliceCatalogueOverlayActor);
    vtkNew<vtkPolyDataMapper> sliceCatalogueHoverMapper;
    sliceCatalogueHoverMapper->SetInputData(this->catalogueHoverOverlayData);
    this->sliceCatalogueHoverOverlayActor->SetMapper(sliceCatalogueHoverMapper);
    this->sliceCatalogueHoverOverlayActor->GetProperty()->SetColor(1.0, 0.95, 0.45);
    this->sliceCatalogueHoverOverlayActor->GetProperty()->SetLineWidth(2.5);
    this->sliceCatalogueHoverOverlayActor->VisibilityOff();
    ren->AddActor(this->sliceCatalogueHoverOverlayActor);
    vtkNew<vtkPolyDataMapper> sliceCatalogueSelectionMapper;
    sliceCatalogueSelectionMapper->SetInputData(this->catalogueSelectionOverlayData);
    this->sliceCatalogueSelectionOverlayActor->SetMapper(sliceCatalogueSelectionMapper);
    this->sliceCatalogueSelectionOverlayActor->GetProperty()->SetColor(0.15, 0.95, 1.0);
    this->sliceCatalogueSelectionOverlayActor->GetProperty()->SetLineWidth(3.2);
    this->sliceCatalogueSelectionOverlayActor->VisibilityOff();
    ren->AddActor(this->sliceCatalogueSelectionOverlayActor);
    this->slicePvData->SetPoints(this->slicePvPoints);
    this->slicePvData->SetLines(this->slicePvCells);
    vtkNew<vtkPolyDataMapper> slicePvMapper;
    slicePvMapper->SetInputData(this->slicePvData);
    this->slicePvActor->SetMapper(slicePvMapper);
    this->slicePvActor->GetProperty()->SetColor(1.0, 0.4, 0.1);
    this->slicePvActor->GetProperty()->SetLineWidth(2.5);
    this->slicePvActor->VisibilityOff();
    ren->AddActor(this->slicePvActor);
    vtkRenderer *sliceRenderer = ren;
    const auto configurePvBoundaryActor = [sliceRenderer](vtkPoints *points, vtkCellArray *cells,
                                                          vtkPolyData *polyData, vtkActor *actor) {
        polyData->SetPoints(points);
        polyData->SetLines(cells);
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(polyData);
        actor->SetMapper(mapper);
        actor->GetProperty()->SetColor(1.0, 0.72, 0.2);
        actor->GetProperty()->SetLineWidth(1.5);
        actor->GetProperty()->SetOpacity(0.8);
        actor->VisibilityOff();
        sliceRenderer->AddActor(actor);
    };
    configurePvBoundaryActor(this->slicePvUpperPoints, this->slicePvUpperCells,
                             this->slicePvUpperData, this->slicePvUpperActor);
    configurePvBoundaryActor(this->slicePvLowerPoints, this->slicePvLowerCells,
                             this->slicePvLowerData, this->slicePvLowerActor);
    {
        // Vertex handles of an editable PV path: round points, constant screen size.
        this->slicePvHandleData->SetPoints(this->slicePvHandlePoints);
        this->slicePvHandleData->SetVerts(this->slicePvHandleCells);
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(this->slicePvHandleData);
        this->slicePvHandleActor->SetMapper(mapper);
        this->slicePvHandleActor->GetProperty()->SetColor(1.0, 0.85, 0.3);
        this->slicePvHandleActor->GetProperty()->SetPointSize(12.0);
        this->slicePvHandleActor->GetProperty()->RenderPointsAsSpheresOn();
        this->slicePvHandleActor->VisibilityOff();
        sliceRenderer->AddActor(this->slicePvHandleActor);
    }
    const auto configureRegionLineActor = [sliceRenderer](vtkLineSource *line, vtkActor *actor) {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(line->GetOutputPort());
        actor->SetMapper(mapper);
        actor->GetProperty()->SetColor(0.2, 0.9, 1.0);
        actor->GetProperty()->SetLineWidth(2.0);
        actor->VisibilityOff();
        sliceRenderer->AddActor(actor);
    };
    configureRegionLineActor(this->sliceRegionTopLine, this->sliceRegionTopActor);
    configureRegionLineActor(this->sliceRegionBottomLine, this->sliceRegionBottomActor);
    configureRegionLineActor(this->sliceRegionLeftLine, this->sliceRegionLeftActor);
    configureRegionLineActor(this->sliceRegionRightLine, this->sliceRegionRightActor);
    // Noise-region preview rectangle: amber, slightly thicker, drawn over
    // the slice while the NoiseRegionBlock is open. Distinct colour from
    // the active Box region (cyan above) so the two never get confused.
    const auto configureNoisePreviewActor = [sliceRenderer](vtkLineSource *line, vtkActor *actor) {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(line->GetOutputPort());
        actor->SetMapper(mapper);
        actor->GetProperty()->SetColor(0.95, 0.65, 0.15);  // amber
        actor->GetProperty()->SetLineWidth(2.5);
        actor->GetProperty()->SetOpacity(0.9);
        actor->VisibilityOff();
        sliceRenderer->AddActor(actor);
    };
    configureNoisePreviewActor(this->noisePreviewTopLine,    this->noisePreviewTopActor);
    configureNoisePreviewActor(this->noisePreviewBottomLine, this->noisePreviewBottomActor);
    configureNoisePreviewActor(this->noisePreviewLeftLine,   this->noisePreviewLeftActor);
    configureNoisePreviewActor(this->noisePreviewRightLine,  this->noisePreviewRightActor);
    this->sliceRegionCircleSource->SetNumberOfSides(96);
    this->sliceRegionCircleSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> sliceRegionCircleMapper;
    sliceRegionCircleMapper->SetInputConnection(this->sliceRegionCircleSource->GetOutputPort());
    this->sliceRegionCircleActor->SetMapper(sliceRegionCircleMapper);
    this->sliceRegionCircleActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->sliceRegionCircleActor->GetProperty()->SetLineWidth(2.0);
    this->sliceRegionCircleActor->VisibilityOff();
    ren->AddActor(this->sliceRegionCircleActor);
    this->sliceRegionAnnulusOuterSource->SetNumberOfSides(96);
    this->sliceRegionAnnulusOuterSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> sliceRegionAnnulusOuterMapper;
    sliceRegionAnnulusOuterMapper->SetInputConnection(this->sliceRegionAnnulusOuterSource->GetOutputPort());
    this->sliceRegionAnnulusOuterActor->SetMapper(sliceRegionAnnulusOuterMapper);
    this->sliceRegionAnnulusOuterActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->sliceRegionAnnulusOuterActor->GetProperty()->SetLineWidth(2.0);
    this->sliceRegionAnnulusOuterActor->GetProperty()->SetRepresentationToWireframe();
    this->sliceRegionAnnulusOuterActor->VisibilityOff();
    ren->AddActor(this->sliceRegionAnnulusOuterActor);
    this->sliceRegionAnnulusInnerSource->SetNumberOfSides(96);
    this->sliceRegionAnnulusInnerSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> sliceRegionAnnulusInnerMapper;
    sliceRegionAnnulusInnerMapper->SetInputConnection(this->sliceRegionAnnulusInnerSource->GetOutputPort());
    this->sliceRegionAnnulusInnerActor->SetMapper(sliceRegionAnnulusInnerMapper);
    this->sliceRegionAnnulusInnerActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->sliceRegionAnnulusInnerActor->GetProperty()->SetLineWidth(1.5);
    this->sliceRegionAnnulusInnerActor->GetProperty()->SetRepresentationToWireframe();
    this->sliceRegionAnnulusInnerActor->VisibilityOff();
    ren->AddActor(this->sliceRegionAnnulusInnerActor);
    vtkNew<vtkPolyDataMapper> sliceRegionAnnulusFillMapper;
    sliceRegionAnnulusFillMapper->SetInputData(this->sliceRegionAnnulusFillData);
    this->sliceRegionAnnulusFillActor->SetMapper(sliceRegionAnnulusFillMapper);
    this->sliceRegionAnnulusFillActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->sliceRegionAnnulusFillActor->GetProperty()->SetOpacity(0.18);
    this->sliceRegionAnnulusFillActor->GetProperty()->SetRepresentationToSurface();
    this->sliceRegionAnnulusFillActor->VisibilityOff();
    ren->AddActor(this->sliceRegionAnnulusFillActor);
    vtkNew<vtkPolyDataMapper> sliceRegionPolygonMapper;
    sliceRegionPolygonMapper->SetInputData(this->sliceRegionPolygonData);
    this->sliceRegionPolygonActor->SetMapper(sliceRegionPolygonMapper);
    this->sliceRegionPolygonActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->sliceRegionPolygonActor->GetProperty()->SetLineWidth(2.0);
    this->sliceRegionPolygonActor->VisibilityOff();
    ren->AddActor(this->sliceRegionPolygonActor);
    vtkNew<vtkPolyDataMapper> sliceRegionPolygonFillMapper;
    sliceRegionPolygonFillMapper->SetInputData(this->sliceRegionPolygonFillData);
    this->sliceRegionPolygonFillActor->SetMapper(sliceRegionPolygonFillMapper);
    this->sliceRegionPolygonFillActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->sliceRegionPolygonFillActor->GetProperty()->SetOpacity(0.18);
    this->sliceRegionPolygonFillActor->VisibilityOff();
    ren->AddActor(this->sliceRegionPolygonFillActor);
    this->sliceOverlayXAxis->GetTitleTextProperty()->SetFontSize(16);
    this->sliceOverlayXAxis->GetTitleTextProperty()->SetBold(false);
    this->sliceOverlayYAxis->GetTitleTextProperty()->SetFontSize(16);
    this->sliceOverlayYAxis->GetTitleTextProperty()->SetOrientation(90.);
    this->sliceOverlayYAxis->GetTitleTextProperty()->SetBold(false);
    this->sliceOverlayXTitleActor->GetTextProperty()->SetColor(1., 1., 1.);
    this->sliceOverlayXTitleActor->GetTextProperty()->SetFontSize(14);
    this->sliceOverlayXTitleActor->GetTextProperty()->SetJustificationToCentered();
    this->sliceOverlayXTitleActor->GetTextProperty()->SetVerticalJustificationToCentered();
    this->sliceOverlayYTitleActor->GetTextProperty()->SetColor(1., 1., 1.);
    this->sliceOverlayYTitleActor->GetTextProperty()->SetFontSize(14);
    this->sliceOverlayYTitleActor->GetTextProperty()->SetOrientation(90.);
    this->sliceOverlayYTitleActor->GetTextProperty()->SetJustificationToCentered();
    this->sliceOverlayYTitleActor->GetTextProperty()->SetVerticalJustificationToCentered();
    CubeWcs::applyOverlayFont(this->sliceOverlayXTitleActor->GetTextProperty());   // §3.0c #8
    CubeWcs::applyOverlayFont(this->sliceOverlayYTitleActor->GetTextProperty());
    this->ensureOverlayTickActors(ren, this->sliceOverlayXTickActors, this->sliceOverlayYTickActors);
    this->sliceWcsOverlayInitialized = true;
    this->set2dWcsOverlayVisible(this->showWcsAxes);
    // First, so the overlay below is the one drawn after the fit it asks for.
    this->m_sliceFrameTags.push_back(
            this->sliceWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::onSliceViewportFrame));
    this->m_sliceFrameTags.push_back(
            this->sliceWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::updateSliceWcsOverlay));
    // Also before the frame is drawn, for the camera it is drawn with: a zoom or pan is labelled
    // on its own frame, not one frame later (the cache makes the second call free) (#757).
    this->m_sliceFrameTags.push_back(
            this->sliceWin->AddObserver(vtkCommand::StartEvent, this, &vtkWindowCube::updateSliceWcsOverlay));
    this->m_sliceFrameTags.push_back(
            this->sliceWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::updateCatalogueOverlayLabels));

    // ── Loading placeholder text actor ────────────────────────────────────────
    // Shown until the first remote slice tile arrives from the backend.
    // Hidden (VisibilityOff) in applyRemoteSliceResult().
    {
        auto *prop = this->m_slice2dLoadingActor->GetTextProperty();
        prop->SetFontSize(16);
        prop->SetColor(0.72, 0.84, 0.91);   // #B8D6E8 — matches app blue-gray palette
        prop->SetJustificationToCentered();
        prop->SetVerticalJustificationToCentered();
        prop->BoldOff();
        prop->ShadowOff();
        this->m_slice2dLoadingActor->SetInput("Loading 2D view\xe2\x80\xa6");  // UTF-8 ellipsis
        this->m_slice2dLoadingActor->GetPositionCoordinate()
                ->SetCoordinateSystemToNormalizedViewport();
        this->m_slice2dLoadingActor->SetPosition(0.5, 0.5);
        this->m_slice2dLoadingActor->VisibilityOn();
        ren->AddViewProp(this->m_slice2dLoadingActor);
    }

    ren->ResetCamera();                       // keep: establishes a sane camera distance
    this->refitSliceCamera();                 // the initial fit is not a move (#358)
    this->layout2dPaneFor(/*slice=*/true, true); // then letterbox it into the gutter
    this->sliceWin->Render();
}

void vtkWindowCube::setupMomentRenderer()
{
    this->momentWcsOverlayInitialized = false;
    vtkNew<vtkRenderer> ren;
    ren->SetBackground(0.0, 0.0, 0.0157);   // #000004 — scientific colormaps need black (VisivoTheme.h)
    ren->GetActiveCamera()->ParallelProjectionOn();
    this->momentWin->AddRenderer(ren);

    vtkNew<QVTKInteractor> iren;
    this->momentWin->SetInteractor(iren);
    iren->Initialize();
    iren->AddObserver(vtkCommand::MouseMoveEvent, this, &vtkWindowCube::mouseCallback);
    iren->AddObserver(vtkCommand::LeftButtonPressEvent, this, &vtkWindowCube::toggleProbeFreeze);
    iren->AddObserver(vtkCommand::LeftButtonReleaseEvent, this, &vtkWindowCube::finishRegionInteraction);
    iren->AddObserver(vtkCommand::RightButtonPressEvent, this, &vtkWindowCube::finalizePvInteraction);
    iren->AddObserver(vtkCommand::LeftButtonDoubleClickEvent, this, &vtkWindowCube::finalizePvInteraction);
    iren->AddObserver(vtkCommand::LeftButtonDoubleClickEvent, this, &vtkWindowCube::finalizePvInteraction);

    vtkNew<vtkInteractorStyleImage> style;
    iren->SetInteractorStyle(style);

    if (!vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0))) {
        this->momentDisplaySource->SetOutput(createPlaceholderImageData());
    }

    const auto momentImage =
            vtkImageData::SafeDownCast(this->momentDisplaySource->GetOutputDataObject(0));
    if (momentImage) {
        const double *mr = momentImage->GetScalarRange();
        LutScale::setRange(this->lutMoment, this->m_sliceScaleMode, mr[0], mr[1]);
    } else {
        this->lutMoment->SetTableRange(0., 0.);
    }
    // Masked-out (NaN) pixels read as ABSENT, not full-scale: transparent so the
    // #000004 viewport shows through. Opaque white made the ≈3σ-masked frame read
    // as a white sheet — the max end of most scientific colormaps (§3.0b).
    this->lutMoment->SetNanColor(0., 0., 0., 0.);
    ColorMaps::SetColorMap(this->lutMoment);
    if (momentImage) {
        this->momentColors->SetInputData(momentImage);
    } else {
        this->momentColors->SetInputData(createPlaceholderImageData());
    }
    this->momentColors->SetLookupTable(this->lutMoment);
    vtkNew<vtkImageSliceMapper> momentMapper;
    momentMapper->SetInputConnection(this->momentColors->GetOutputPort());
    momentMapper->BorderOn();
    vtkNew<vtkImageSlice> momentActor;
    momentActor->SetMapper(momentMapper);
    momentActor->GetProperty()->SetInterpolationTypeToNearest();
    ren->AddViewProp(momentActor);

    // Colour bar in the gutter right of the map, as the slice's (#682).
    if (m_vtkMoment) {
        this->m_momentBar = new LutColourBar(m_vtkMoment, this);
        this->m_momentBar->setLookupTable(this->lutMoment);
        this->m_momentBar->setScale(
                [this] { return std::make_pair(m_sliceScaleMode, m_sliceScaleGamma); });
        this->m_momentBar->setShown(true);
    }

    // Legend: local AstroUtils-based legend not used in backend mode; remote WCS overlay actors are used instead.
    ren->AddViewProp(this->momentOverlayXAxis);
    ren->AddViewProp(this->momentOverlayYAxis);
    ren->AddViewProp(this->momentOverlayXTitleActor);
    ren->AddViewProp(this->momentOverlayYTitleActor);
    vtkNew<vtkPolyDataMapper> momentProbeHorizontalMapper;
    momentProbeHorizontalMapper->SetInputConnection(this->momentProbeHorizontalLine->GetOutputPort());
    this->momentProbeHorizontalActor->SetMapper(momentProbeHorizontalMapper);
    this->momentProbeHorizontalActor->GetProperty()->SetColor(1.0, 0.85, 0.1);
    this->momentProbeHorizontalActor->GetProperty()->SetLineWidth(1.5);
    this->momentProbeHorizontalActor->VisibilityOff();
    ren->AddActor(this->momentProbeHorizontalActor);
    vtkNew<vtkPolyDataMapper> momentProbeVerticalMapper;
    momentProbeVerticalMapper->SetInputConnection(this->momentProbeVerticalLine->GetOutputPort());
    this->momentProbeVerticalActor->SetMapper(momentProbeVerticalMapper);
    this->momentProbeVerticalActor->GetProperty()->SetColor(1.0, 0.85, 0.1);
    this->momentProbeVerticalActor->GetProperty()->SetLineWidth(1.5);
    this->momentProbeVerticalActor->VisibilityOff();
    ren->AddActor(this->momentProbeVerticalActor);
    vtkNew<vtkPolyDataMapper> momentCatalogueOverlayMapper;
    momentCatalogueOverlayMapper->SetInputData(this->catalogueOverlayData);
    this->momentCatalogueOverlayActor->SetMapper(momentCatalogueOverlayMapper);
    this->momentCatalogueOverlayActor->GetProperty()->SetColor(1.0, 0.45, 0.15);
    this->momentCatalogueOverlayActor->GetProperty()->SetLineWidth(1.5);
    this->momentCatalogueOverlayActor->VisibilityOff();
    ren->AddActor(this->momentCatalogueOverlayActor);
    vtkNew<vtkPolyDataMapper> momentCatalogueHoverMapper;
    momentCatalogueHoverMapper->SetInputData(this->catalogueHoverOverlayData);
    this->momentCatalogueHoverOverlayActor->SetMapper(momentCatalogueHoverMapper);
    this->momentCatalogueHoverOverlayActor->GetProperty()->SetColor(1.0, 0.95, 0.45);
    this->momentCatalogueHoverOverlayActor->GetProperty()->SetLineWidth(2.5);
    this->momentCatalogueHoverOverlayActor->VisibilityOff();
    ren->AddActor(this->momentCatalogueHoverOverlayActor);
    vtkNew<vtkPolyDataMapper> momentCatalogueSelectionMapper;
    momentCatalogueSelectionMapper->SetInputData(this->catalogueSelectionOverlayData);
    this->momentCatalogueSelectionOverlayActor->SetMapper(momentCatalogueSelectionMapper);
    this->momentCatalogueSelectionOverlayActor->GetProperty()->SetColor(0.15, 0.95, 1.0);
    this->momentCatalogueSelectionOverlayActor->GetProperty()->SetLineWidth(3.2);
    this->momentCatalogueSelectionOverlayActor->VisibilityOff();
    ren->AddActor(this->momentCatalogueSelectionOverlayActor);
    this->momentPvData->SetPoints(this->momentPvPoints);
    this->momentPvData->SetLines(this->momentPvCells);
    vtkNew<vtkPolyDataMapper> momentPvMapper;
    momentPvMapper->SetInputData(this->momentPvData);
    this->momentPvActor->SetMapper(momentPvMapper);
    this->momentPvActor->GetProperty()->SetColor(1.0, 0.4, 0.1);
    this->momentPvActor->GetProperty()->SetLineWidth(2.5);
    this->momentPvActor->VisibilityOff();
    ren->AddActor(this->momentPvActor);
    vtkRenderer *momentRenderer = ren;
    const auto configureMomentPvBoundaryActor =
            [momentRenderer](vtkPoints *points, vtkCellArray *cells, vtkPolyData *polyData,
                             vtkActor *actor) {
        polyData->SetPoints(points);
        polyData->SetLines(cells);
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(polyData);
        actor->SetMapper(mapper);
        actor->GetProperty()->SetColor(1.0, 0.72, 0.2);
        actor->GetProperty()->SetLineWidth(1.5);
        actor->GetProperty()->SetOpacity(0.8);
        actor->VisibilityOff();
        momentRenderer->AddActor(actor);
    };
    configureMomentPvBoundaryActor(this->momentPvUpperPoints, this->momentPvUpperCells,
                                   this->momentPvUpperData, this->momentPvUpperActor);
    configureMomentPvBoundaryActor(this->momentPvLowerPoints, this->momentPvLowerCells,
                                   this->momentPvLowerData, this->momentPvLowerActor);
    const auto configureRegionLineActor = [momentRenderer](vtkLineSource *line, vtkActor *actor) {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(line->GetOutputPort());
        actor->SetMapper(mapper);
        actor->GetProperty()->SetColor(0.2, 0.9, 1.0);
        actor->GetProperty()->SetLineWidth(2.0);
        actor->VisibilityOff();
        momentRenderer->AddActor(actor);
    };
    configureRegionLineActor(this->momentRegionTopLine, this->momentRegionTopActor);
    configureRegionLineActor(this->momentRegionBottomLine, this->momentRegionBottomActor);
    configureRegionLineActor(this->momentRegionLeftLine, this->momentRegionLeftActor);
    configureRegionLineActor(this->momentRegionRightLine, this->momentRegionRightActor);
    this->momentRegionCircleSource->SetNumberOfSides(96);
    this->momentRegionCircleSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> momentRegionCircleMapper;
    momentRegionCircleMapper->SetInputConnection(this->momentRegionCircleSource->GetOutputPort());
    this->momentRegionCircleActor->SetMapper(momentRegionCircleMapper);
    this->momentRegionCircleActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->momentRegionCircleActor->GetProperty()->SetLineWidth(2.0);
    this->momentRegionCircleActor->VisibilityOff();
    ren->AddActor(this->momentRegionCircleActor);
    this->momentRegionAnnulusOuterSource->SetNumberOfSides(96);
    this->momentRegionAnnulusOuterSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> momentRegionAnnulusOuterMapper;
    momentRegionAnnulusOuterMapper->SetInputConnection(this->momentRegionAnnulusOuterSource->GetOutputPort());
    this->momentRegionAnnulusOuterActor->SetMapper(momentRegionAnnulusOuterMapper);
    this->momentRegionAnnulusOuterActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->momentRegionAnnulusOuterActor->GetProperty()->SetLineWidth(2.0);
    this->momentRegionAnnulusOuterActor->GetProperty()->SetRepresentationToWireframe();
    this->momentRegionAnnulusOuterActor->VisibilityOff();
    ren->AddActor(this->momentRegionAnnulusOuterActor);
    this->momentRegionAnnulusInnerSource->SetNumberOfSides(96);
    this->momentRegionAnnulusInnerSource->GeneratePolygonOff();
    vtkNew<vtkPolyDataMapper> momentRegionAnnulusInnerMapper;
    momentRegionAnnulusInnerMapper->SetInputConnection(this->momentRegionAnnulusInnerSource->GetOutputPort());
    this->momentRegionAnnulusInnerActor->SetMapper(momentRegionAnnulusInnerMapper);
    this->momentRegionAnnulusInnerActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->momentRegionAnnulusInnerActor->GetProperty()->SetLineWidth(1.5);
    this->momentRegionAnnulusInnerActor->GetProperty()->SetRepresentationToWireframe();
    this->momentRegionAnnulusInnerActor->VisibilityOff();
    ren->AddActor(this->momentRegionAnnulusInnerActor);
    vtkNew<vtkPolyDataMapper> momentRegionAnnulusFillMapper;
    momentRegionAnnulusFillMapper->SetInputData(this->momentRegionAnnulusFillData);
    this->momentRegionAnnulusFillActor->SetMapper(momentRegionAnnulusFillMapper);
    this->momentRegionAnnulusFillActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->momentRegionAnnulusFillActor->GetProperty()->SetOpacity(0.18);
    this->momentRegionAnnulusFillActor->GetProperty()->SetRepresentationToSurface();
    this->momentRegionAnnulusFillActor->VisibilityOff();
    ren->AddActor(this->momentRegionAnnulusFillActor);
    vtkNew<vtkPolyDataMapper> momentRegionPolygonMapper;
    momentRegionPolygonMapper->SetInputData(this->momentRegionPolygonData);
    this->momentRegionPolygonActor->SetMapper(momentRegionPolygonMapper);
    this->momentRegionPolygonActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->momentRegionPolygonActor->GetProperty()->SetLineWidth(2.0);
    this->momentRegionPolygonActor->VisibilityOff();
    ren->AddActor(this->momentRegionPolygonActor);
    vtkNew<vtkPolyDataMapper> momentRegionPolygonFillMapper;
    momentRegionPolygonFillMapper->SetInputData(this->momentRegionPolygonFillData);
    this->momentRegionPolygonFillActor->SetMapper(momentRegionPolygonFillMapper);
    this->momentRegionPolygonFillActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->momentRegionPolygonFillActor->GetProperty()->SetOpacity(0.18);
    this->momentRegionPolygonFillActor->VisibilityOff();
    ren->AddActor(this->momentRegionPolygonFillActor);
    this->momentOverlayXAxis->GetTitleTextProperty()->SetFontSize(16);
    this->momentOverlayXAxis->GetTitleTextProperty()->SetBold(false);
    this->momentOverlayYAxis->GetTitleTextProperty()->SetFontSize(16);
    this->momentOverlayYAxis->GetTitleTextProperty()->SetOrientation(90.);
    this->momentOverlayYAxis->GetTitleTextProperty()->SetBold(false);
    this->momentOverlayXTitleActor->GetTextProperty()->SetColor(1., 1., 1.);
    this->momentOverlayXTitleActor->GetTextProperty()->SetFontSize(14);
    this->momentOverlayXTitleActor->GetTextProperty()->SetJustificationToCentered();
    this->momentOverlayXTitleActor->GetTextProperty()->SetVerticalJustificationToCentered();
    this->momentOverlayYTitleActor->GetTextProperty()->SetColor(1., 1., 1.);
    this->momentOverlayYTitleActor->GetTextProperty()->SetFontSize(14);
    this->momentOverlayYTitleActor->GetTextProperty()->SetOrientation(90.);
    this->momentOverlayYTitleActor->GetTextProperty()->SetJustificationToCentered();
    this->momentOverlayYTitleActor->GetTextProperty()->SetVerticalJustificationToCentered();
    CubeWcs::applyOverlayFont(this->momentOverlayXTitleActor->GetTextProperty());   // §3.0c #8
    CubeWcs::applyOverlayFont(this->momentOverlayYTitleActor->GetTextProperty());
    this->ensureOverlayTickActors(ren, this->momentOverlayXTickActors, this->momentOverlayYTickActors);
    this->momentWcsOverlayInitialized = true;
    this->set2dWcsOverlayVisible(this->showWcsAxes);
    this->m_momentFrameTags.push_back(
            this->momentWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::onMomentViewportFrame));
    this->m_momentFrameTags.push_back(
            this->momentWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::updateMomentWcsOverlay));
    this->m_momentFrameTags.push_back(
            this->momentWin->AddObserver(vtkCommand::StartEvent, this, &vtkWindowCube::updateMomentWcsOverlay));
    // Issue #362: redraw once the camera settles, so the labels just computed are on screen.
    this->m_momentFrameTags.push_back(
            this->momentWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::onMomentCameraFrame));
    this->m_momentFrameTags.push_back(
            this->momentWin->AddObserver(vtkCommand::EndEvent, this, &vtkWindowCube::updateCatalogueOverlayLabels));

    ren->ResetCamera();                        // keep: establishes a sane camera distance
    this->layout2dPaneFor(/*slice=*/false, true); // then letterbox it into the gutter
}

void vtkWindowCube::resetCubeCamera()
{
    auto ren = ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer();
    auto camera = ren->GetActiveCamera();
    camera->SetPosition(this->initialCameraPosition);
    camera->SetFocalPoint(this->initialCameraFocalPoint);
    camera->SetViewUp(0., 1., 0.);
    ren->ResetCamera();
    this->refitCube3dToPane();
}

void vtkWindowCube::cubeCharCallback(vtkObject *caller, unsigned long, void *clientData, void *)
{
    auto *self = static_cast<vtkWindowCube *>(clientData);
    auto *iren = vtkRenderWindowInteractor::SafeDownCast(caller);
    if (!self || !iren)
        return;
    self->m_cubeResetKeyCommand->SetAbortFlag(0);   // a key we did not take is VTK's
    const bool modifier = iren->GetControlKey() || iren->GetAltKey();
    if (!visivo::framing::isCameraResetKey(iren->GetKeyCode(), modifier))
        return;
    self->resetCubeViewKeepingAngle();
    self->m_cubeResetKeyCommand->SetAbortFlag(1);   // VTK's own "r" never sees the key
}

void vtkWindowCube::resetCubeViewKeepingAngle()
{
    auto *win = ui->vtkCube->renderWindow();
    auto *ren = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!ren)
        return;
    ren->ResetCamera();
    this->refitCube3dToPane();
    win->Render();
}

int vtkWindowCube::cube3dBottomInset() const
{
    return (this->channelOverlay && !this->channelOverlay->isHidden()) ? ChannelOverlay::reservedHeight()
                                                                       : 0;
}

void vtkWindowCube::refitCube3dToPane()
{
    auto *win = ui->vtkCube->renderWindow();
    auto *ren = win ? win->GetRenderers()->GetFirstRenderer() : nullptr;
    const int *size = win ? win->GetSize() : nullptr;
    if (!ren || !size || size[0] <= 0 || size[1] <= 0)
        return;
    // ResetCamera has just fitted the whole window, with no strip over it.
    this->m_cube3dShape = { static_cast<double>(size[0]) / size[1], 0.0 };
    CubeGeom::reframeForPaneShape(ren, this->m_cube3dShape, ui->vtkCube->width(),
                                  ui->vtkCube->height(), this->cube3dBottomInset());
}

void vtkWindowCube::setCameraAzimuth(double az)
{
    this->resetCubeCamera();
    ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()->GetActiveCamera()->Azimuth(az);
    ui->vtkCube->renderWindow()->Render();
    this->sendCameraPresetToRemote(az, 0.);
}

void vtkWindowCube::setCameraElevation(double el)
{
    this->resetCubeCamera();
    ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()->GetActiveCamera()->Elevation(
            el);
    ui->vtkCube->renderWindow()->Render();
    this->sendCameraPresetToRemote(0., el);
}

void vtkWindowCube::sendCameraPresetToRemote(double azimuth, double elevation)
{
    // In Remote the view on screen is the backend's, whose camera this
    // window's does not drive (issue #390): the preset is named, and the
    // backend turns its own camera to it. Dropped when the view is local.
    this->sendRemoteRenderStateCommand(visivo::remote::cameraPresetCommand(azimuth, elevation));
    if (this->m_effectiveRenderMode == RenderMode::Remote)
        this->scheduleRemoteCameraSnapshot();
}

void vtkWindowCube::resetCameraFront()
{
    this->setCameraAzimuth(0.);
}

void vtkWindowCube::resetCameraBack()
{
    this->setCameraAzimuth(-180.);
}

void vtkWindowCube::resetCameraTop()
{
    this->setCameraElevation(90.);
}

void vtkWindowCube::resetCameraRight()
{
    this->setCameraAzimuth(90.);
}

void vtkWindowCube::resetCameraBottom()
{
    this->setCameraElevation(-90.);
}

void vtkWindowCube::resetCameraLeft()
{
    this->setCameraAzimuth(-90.);
}
