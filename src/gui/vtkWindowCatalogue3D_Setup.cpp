#include "FilterEditorBlocks.h"
#include "ViewResetKey.h"
#include "SessionDataTree.h"
#include "SnapshotTimelineCard.h"
#include "app/PaneDebug.h"
#include "app/ProductRegistry.h"
#include "app/SessionRemoval.h"
#include <QMenu>
#include "vtkWindowCatalogue3D.h"
#include "RenderBackground.h"
#include "theme/DockWidgets.h"
#include "BackendLocality.h"
#include "CatalogueFormat.h"
#include "app/DatasetName.h"
#include "ColormapIcon.h"
#include "ui_vtkWindowCatalogue3D.h"

#include "LutScale.h"
#include "ColorMaps.h"
#include "LUTCustomizerDialog.h"
#include "app/DiagnosticsManager.h"
#include "DiagnosticsWindow.h"
#include "Catalogue3DTableModel.h"
#include "Catalogue3DParser.h"
#include "CataloguePlacement.h"
#include "ParticleLightReport.h"
#include "SubfindTargetFraming.h"
#include "theme/VisivoTheme.h"
#include "WorkspaceChrome.h"
#include "InspectorPanel.h"
#include "CosmologyCalculatorDialog.h"
#include <QToolButton>
#include <QTableWidget>

// ── VTK ──────────────────────────────────────────────────────────────────────
#include <QVTKOpenGLNativeWidget.h>
#include <vtkActor.h>
#include <vtkAppendPolyData.h>
#include <vtkAxesActor.h>
#include <vtkBillboardTextActor3D.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCubeSource.h>
#include <vtkCubeAxesActor.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkGlyph3D.h>
#include <vtkIntArray.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkLookupTable.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkSphereSource.h>
#include <vtkTextProperty.h>

// ── Qt ───────────────────────────────────────────────────────────────────────
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QKeySequence>
#include <QMetaObject>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QSpinBox>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QTableView>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include "AssistantPanel.h"
#include "CopilotActionRouter.h"
#include <QtConcurrent>

#include <optional>

/// Returns true when @p errorText looks like a backend session-expiry error.
// ── std ───────────────────────────────────────────────────────────────────────
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "CatalogueWcsUtil.h"

using namespace Qt::StringLiterals;

static QString particleUnitsSummary(const QJsonObject &units)
{
    QStringList values;
    for (auto it = units.constBegin(); it != units.constEnd(); ++it)
        values << u"%1: %2"_s.arg(it.key(), it.value().toString());
    return values.join(u"; "_s);
}

static QString particlePhysicalSummary(const QJsonObject &physical)
{
    QStringList values;
    for (auto it = physical.constBegin(); it != physical.constEnd(); ++it) {
        const QJsonObject conversion = it.value().toObject();
        if (conversion.isEmpty())
            continue;
        values << u"%1: ×%2 → %3"_s.arg(
                it.key(),
                QString::number(conversion.value(u"factor"_s).toDouble(), 'g', 6),
                conversion.value(u"unit"_s).toString());
    }
    return values.join(u"; "_s);
}

// ── Setup ──
// Extracted verbatim from vtkWindowCatalogue3D.cpp.

void vtkWindowCatalogue3D::buildControlPages()
{
    // The pages are built here and MOUNTED LATER, in setupWorkspaceDocks(): the
    // docks are installed once the catalogue has been read, because the window's
    // Session Data row and the Inspector's properties describe what was loaded.
    // Until then each page is a hidden child of the window.
    auto *mainLayout = qobject_cast<QHBoxLayout *>(ui->centralwidget->layout());
    mainLayout->removeWidget(ui->sidebarContainer);
    ui->sidebarContainer->hide();

    // Shared card styles (same palette as cube viewer).
    const QString hdrStyle    = VisivoTheme::sidebarHeaderStyleSheet();
    const QString cardStyle   = VisivoTheme::sidebarCardStyleSheet();
    const QString subHdrStyle = VisivoTheme::sidebarSubHeaderStyleSheet();

    // ── Visualization page ────────────────────────────────────────────────────
    // Built programmatically so we own the layout cleanly.  ui->pageViz (from
    // the .ui file) is left in the hidden sidebarContainer and not used.
    {
        auto *pageViz    = new QWidget;
        auto *pageLayout = new QVBoxLayout(pageViz);
        // The sections bring their own margins and headers, the same
        // CollapsibleSection the cube window's left dock and the Inspector use
        // (#684): the dock's title says what the page is.
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(0);
        using visivo::dock::CollapsibleSection;
        using visivo::dock::makeKeyValueRow;
        const auto addSection = [pageViz, pageLayout](const QString &title) {
            auto *section = new CollapsibleSection(title, true, false, pageViz);
            pageLayout->addWidget(section);
            return section;
        };
        // One label-column row, as in every other section of both docks.
        const auto addRow = [](CollapsibleSection *section, const QString &key, QWidget *control) {
            section->contentLayout()->addWidget(makeKeyValueRow(key, control));
        };

        // A comparison used to be visible only as a suffix in the window title.
        // Keep its meaning beside the controls the user is actually changing. The
        // way to add a quantity is a tool (Tools > Quantities), not a button here.
        auto *comparison = addSection(u"COMPARISON"_s);
        this->m_comparisonCard = comparison;
        this->m_comparisonSummary = new QLabel(comparison);
        this->m_comparisonSummary->setWordWrap(true);
        this->m_comparisonSummary->setTextFormat(Qt::RichText);
        comparison->contentLayout()->addWidget(this->m_comparisonSummary);
        comparison->hide();

        // The controls every snapshot timeline has are one widget, hosted by the cube
        // window too (#586); what follows is this window's own.
        auto *timelineSection = addSection(u"SNAPSHOT TIMELINE"_s);
        this->m_timelineSection = timelineSection;
        auto *timeline = new SnapshotTimelineCard(
                QString(),
                u"Open another output of this simulation. Linked quantity views move together; "
                 "source selections are cleared because identity across outputs is not assumed."_s,
                QString(), QString());
        timeline->body()->setContentsMargins(0, 0, 0, 0);
        timelineSection->contentLayout()->addWidget(timeline);
        this->m_timelineCard = timeline;
        auto *timelineLayout = timeline->body();
        this->m_timelineSummary = timeline->summary();
        this->m_timelineSlider = timeline->slider();
        this->m_timelinePrevious = timeline->previous();
        this->m_timelinePlay = timeline->play();
        this->m_timelineNext = timeline->next();
        // A simulation still running writes new outputs (#601): the card says
        // which are whole and offers the newest one, never going there by itself.
        this->m_timelineNewest = new QPushButton(this->m_timelineCard);
        this->m_timelineNewest->setToolTip(
                u"Open the newest output that is whole. The timeline never moves on by itself "
                 "when a new output appears."_s);
        this->m_timelineNewest->hide();
        timelineLayout->addWidget(this->m_timelineNewest);
        // One wrapped label per output, not a list: a state line ("being written
        // (files 2/3): 2 of 3 files written; missing ...") is longer than the
        // sidebar, and a list scrolled sideways to read it.
        this->m_timelineStates = new QWidget(this->m_timelineCard);
        auto *statesLayout = new QVBoxLayout(this->m_timelineStates);
        statesLayout->setContentsMargins(0, 0, 0, 0);
        statesLayout->setSpacing(4);
        this->m_timelineStates->hide();
        timelineLayout->addWidget(this->m_timelineStates);
        // The sentence on its own line: with the spin box and the button beside
        // it the row was wider than the sidebar.
        auto *pollLabel = new QLabel(u"Look for new outputs every"_s, this->m_timelineCard);
        pollLabel->setWordWrap(true);
        timelineLayout->addWidget(pollLabel);
        auto *pollRow = new QHBoxLayout;
        this->m_timelinePollSeconds = new QSpinBox(this->m_timelineCard);
        this->m_timelinePollSeconds->setRange(0, 3600);
        this->m_timelinePollSeconds->setSuffix(u" s"_s);
        this->m_timelinePollSeconds->setSpecialValueText(u"never"_s);
        this->m_timelinePollSeconds->setValue(s_snapshotPollSeconds);
        this->m_timelinePollSeconds->setToolTip(
                u"How often the backend is asked whether the run has written a new output and "
                 "whether the newest ones are complete. Only while this window is in front."_s);
        auto *pollNow = new QPushButton(u"Look now"_s, this->m_timelineCard);
        pollRow->addWidget(this->m_timelinePollSeconds);
        pollRow->addWidget(pollNow);
        pollRow->addStretch(1);
        timelineLayout->addLayout(pollRow);
        QObject::connect(this->m_timelinePollSeconds, &QSpinBox::valueChanged, this,
                         [](int seconds) { s_snapshotPollSeconds = seconds; });
        QObject::connect(pollNow, &QPushButton::clicked, this,
                         [this]() { this->pollSnapshotSeries(true); });
        QObject::connect(this->m_timelineNewest, &QPushButton::clicked, this, [this]() {
            const BackendPointSeriesResult &series = this->m_snapshotSeries;
            const int target = visivo::snapshot::newestOffer(
                    series.newestComplete, series.index, series.available, series.states);
            if (target >= 0)
                this->switchSnapshotIndex(target);
        });
        this->m_timelineTimer = new QTimer(this->m_timelineCard);
        this->m_timelineTimer->setInterval(1500);
        QObject::connect(this->m_timelinePrevious, &QPushButton::clicked, this,
                         [this]() { this->stepSnapshot(-1); });
        QObject::connect(this->m_timelineNext, &QPushButton::clicked, this,
                         [this]() { this->stepSnapshot(1); });
        QObject::connect(this->m_timelinePlay, &QPushButton::clicked, this,
                         &vtkWindowCatalogue3D::toggleSnapshotPlayback);
        QObject::connect(this->m_timelineSlider, &QSlider::valueChanged, this,
                         &vtkWindowCatalogue3D::switchSnapshotIndex);
        QObject::connect(this->m_timelineTimer, &QTimer::timeout, this,
                         [this]() { this->stepSnapshot(1); });
        timelineSection->hide();

        // The loading controls sit above the sections, padded as their rows are.
        auto *loadBox = new QWidget(pageViz);
        auto *loadBoxLayout = new QVBoxLayout(loadBox);
        loadBoxLayout->setContentsMargins(10, 0, 10, 0);
        loadBoxLayout->setSpacing(4);
        pageLayout->addWidget(loadBox);

        // Query and scene preparation can take time before the source count changes.
        this->m_loadIndicator = new QWidget(loadBox);
        auto *loadLayout = new QVBoxLayout(this->m_loadIndicator);
        loadLayout->setContentsMargins(0, 0, 0, 0);
        loadLayout->setSpacing(4);
        this->m_loadMessage = new QLabel(this->m_loadIndicator);
        this->m_loadMessage->setWordWrap(true);
        loadLayout->addWidget(this->m_loadMessage);
        auto *loadProgress = new QProgressBar(this->m_loadIndicator);
        loadProgress->setRange(0, 0);   // No byte/row progress is available yet.
        loadProgress->setTextVisible(false);
        loadLayout->addWidget(loadProgress);
        this->m_loadIndicator->hide();
        loadBoxLayout->addWidget(this->m_loadIndicator);

        // Loading belongs to the scene, independently of whether filters are open.
        this->btnLoadMore = new QPushButton(u"Load more…"_s, loadBox);
        this->btnLoadMore->setVisible(false);
        this->btnLoadMore->setToolTip(
                u"Add another random sample from the full catalogue, without duplicating "
                u"sources already loaded."_s);
        loadBoxLayout->addWidget(this->btnLoadMore);
        QObject::connect(this->btnLoadMore, &QPushButton::clicked,
                         this, &vtkWindowCatalogue3D::loadMoreEntries);

        this->btnLoadAll = new QPushButton(u"Load all"_s, loadBox);
        this->btnLoadAll->setVisible(false);
        this->btnLoadAll->setToolTip(
                u"Load every remaining source at once (no paging). May use significant "
                u"memory for very large catalogues."_s);
        loadBoxLayout->addWidget(this->btnLoadAll);
        QObject::connect(this->btnLoadAll, &QPushButton::clicked,
                         this, &vtkWindowCatalogue3D::loadAllEntries);

        // ── Source Representation card ────────────────────────────────────────
        auto *reprCard   = addSection(u"SOURCE REPRESENTATION"_s);
        auto *reprLayout = reprCard->contentLayout();

        this->comboGeometry = new QComboBox(reprCard);
        this->comboGeometry->addItems({ u"Ellipsoid"_s, u"Sphere"_s, u"Point"_s, u"Cross"_s,
                                        u"Gaussian splats"_s });
        this->comboGeometry->setItemData(
                4, u"Emissive Gaussian splats: dense regions add up to bright, sparse ones stay "
                   u"faint but visible (a simulation's particles)"_s,
                Qt::ToolTipRole);
        addRow(reprCard, u"Shape"_s, this->comboGeometry);
        // Ray-traced light is a way of drawing the table, not a shape: a check
        // of its own, named and placed as in the cube viewer (under the
        // drawing controls, its settings opening below).
        this->m_rtLightCheck = new QCheckBox(u"Ray-traced light"_s, reprCard);
        this->m_rtLightCheck->setToolTip(
                u"Each particle a cloud of light of its own size, every row of the table, "
                u"drawn on this machine's GPU: a 3-D render or a projected density map, its "
                u"settings below. The shape is kept for when it is turned off."_s);
        reprLayout->addWidget(this->m_rtLightCheck);
        // Several components of a snapshot in one picture (#394): shown when the
        // snapshot has them, once it is open.
        this->m_componentsCheck = new QCheckBox(u"Several components"_s, reprCard);
        this->m_componentsCheck->setToolTip(
                u"The snapshot's particle types (gas, dark matter, stars, black holes) in one "
                u"picture, each with its own colour map, brightness and visibility. Composed "
                u"on the backend; the shape is kept for when it is turned off."_s);
        this->m_componentsCheck->hide();
        reprLayout->addWidget(this->m_componentsCheck);
        reprLayout->addWidget(ui->chkLabels);
        reprLayout->addWidget(ui->chkMorphColors);
        this->m_reprCard = reprCard;
        this->m_vizPageLayout = pageLayout;

        // ── Axis Mapping card ─────────────────────────────────────────────────
        auto *axisCard = addSection(u"AXIS MAPPING"_s);

        this->comboMapX = new QComboBox(axisCard);
        this->comboMapY = new QComboBox(axisCard);
        this->comboMapZ = new QComboBox(axisCard);
        addRow(axisCard, u"X"_s, this->comboMapX);
        addRow(axisCard, u"Y"_s, this->comboMapY);
        addRow(axisCard, u"Z"_s, this->comboMapZ);

        // ── Visual Encoding card ──────────────────────────────────────────────
        auto *encCard = addSection(u"VISUAL ENCODING"_s);

        // Size combo doubles as comboSizeMode (same widget, two member aliases).
        this->comboSizeMode = new QComboBox(encCard);
        this->comboMapSize  = this->comboSizeMode;
        this->comboMapColor = new QComboBox(encCard);
        this->comboMapColor->setToolTip(
                u"Choose the data quantity encoded by colour. This changes the values being "
                 "visualized; Colormap below changes only their palette."_s);
        // The generated ramp this viewer always had, or a named map (the ones
        // the image and cube viewers offer).
        this->comboColormap = new QComboBox(encCard);
        this->comboColormap->setToolTip(
                u"Choose the colour palette. This does not change the physical quantity."_s);
        // Named maps only, so that the LUT editor shows and keeps the one in
        // use; Rainbow, this viewer's ramp, first. MinMax is a range mode.
        // Each with its gradient, as the image viewer's list shows them.
        // A short swatch: the name must fit beside it in the sidebar's column.
        this->comboColormap->setIconSize(QSize(28, 10));
        this->comboColormap->addItem(makeColormapIcon("Rainbow"), u"Rainbow"_s, u"Rainbow"_s);
        for (const std::string &name : ColorMaps::GetColorMapNames()) {
            if (name != "Rainbow" && name != "MinMax")
                this->comboColormap->addItem(makeColormapIcon(name),
                                             QString::fromStdString(name),
                                             QString::fromStdString(name));
        }
        this->comboColorScale = new QComboBox(encCard);
        for (const char *label : LutScale::modeLabels()) {
            this->comboColorScale->addItem(QString::fromUtf8(label));
        }
        this->spinColorGamma = new QDoubleSpinBox(encCard);
        this->spinColorGamma->setRange(0.1, 10.0);
        this->spinColorGamma->setSingleStep(0.1);
        this->spinColorGamma->setDecimals(2);
        this->spinColorGamma->setValue(2.0);
        this->spinColorGamma->setToolTip(u"Exponent γ for the Power stretch (t^γ)."_s);
        this->spinColorGamma->setEnabled(false);  // enabled only in Power mode
        addRow(encCard, u"Size"_s,  this->comboSizeMode);
        addRow(encCard, u"Colour by"_s, this->comboMapColor);
        // The colour map, and Edit: its scale and Min..Max, in the LUT editor
        // the cube viewer uses (the scale is chosen there, not in this panel).
        // The map on a row of its own: its gradient and its name both show.
        addRow(encCard, u"Colormap"_s, this->comboColormap);
        auto *editLut = new QPushButton(u"Range and scale…"_s, encCard);
        // May shrink with the column: a button's text is not a minimum width.
        editLut->setMinimumWidth(60);
        editLut->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        editLut->setToolTip(u"Colour range, scale (Linear, Log, Sqrt, Square, Power) and "
                            u"colour map, over the histogram of the colour column"_s);
        QObject::connect(editLut, &QPushButton::clicked, this, [this]() { this->showLutEditor(); });
        addRow(encCard, QString(), editLut);
        addRow(encCard, u"Color scale"_s, this->comboColorScale);
        addRow(encCard, u"Power γ"_s, this->spinColorGamma);
        // Kept as the state the editor sets; not shown.
        visivo::dock::setRowVisible(this->comboColorScale, false);
        visivo::dock::setRowVisible(this->spinColorGamma, false);
        addRow(encCard, u"Scale"_s, ui->sliderScale);

        // The splats' width (issue #603): one for all, or per particle as the
        // ray-traced view sizes its Gaussians; the slider scales either.
        this->m_splatWidthCombo = new QComboBox(encCard);
        this->m_splatWidthCombo->addItem(u"Uniform"_s, u"uniform"_s);
        this->m_splatWidthCombo->addItem(u"Smoothing length"_s, u"smoothing_length"_s);
        this->m_splatWidthCombo->addItem(u"From neighbours"_s, u"neighbours"_s);
        // The form may shrink a combo box down to its minimum size hint, which
        // for the default size policy holds no text at all: "From neighbours"
        // came out clipped. Ask for room for the longest choice (the style adds
        // its padding and the arrow).
        this->m_splatWidthCombo->setSizeAdjustPolicy(
                QComboBox::AdjustToMinimumContentsLengthWithIcon);
        this->m_splatWidthCombo->setMinimumContentsLength(17);
        // The sidebar relaxes every combo to four characters; this one keeps
        // its length (WorkspaceChrome::addSessionLayers).
        this->m_splatWidthCombo->setProperty("visivoKeepContentsLength", true);
        // A choice the table cannot give is disabled; the popup shows it dimmed.
        VisivoTheme::dimDisabledComboItems(this->m_splatWidthCombo);
        this->m_splatWidthCombo->setToolTip(
                u"How wide each splat is. All three are a visual smoothing (a Gaussian drawn for "
                u"the eye): the brightness is not a measurement.\n"
                u"Uniform: visual smoothing, one width for all (the mean spacing).\n"
                u"Smoothing length: visual smoothing with an adaptive width, the table's own "
                u"HSML, as the ray-traced view sizes its particles.\n"
                u"From neighbours: adaptive width, half the distance to the N-th nearest "
                u"particle (wrapped round a periodic box), as the ray-traced view.\n"
                u"The size slider scales the widths; at 100 they are the ray-traced view's. "
                u"For an SPH reconstruction (kernel, physical units) use a projected map with "
                u"Size = HSML in the ray-traced view."_s);
        // The label sits above the combo, which takes the whole width of the
        // sidebar: beside its label "Smoothing length" and "From neighbours"
        // did not fit and lost their last letter.
        this->m_splatWidthRow = new QWidget(encCard);
        {
            auto *col = new QVBoxLayout(this->m_splatWidthRow);
            col->setContentsMargins(0, 0, 0, 0);
            col->setSpacing(2);
            col->addWidget(new QLabel(u"Splat width"_s, this->m_splatWidthRow));
            col->addWidget(this->m_splatWidthCombo);
        }
        encCard->contentLayout()->addWidget(this->m_splatWidthRow);
        // N and the periodic box each get a row of the form, as the other
        // controls: side by side they did not fit the sidebar, and the spin
        // box lost its arrows. The themed spin box pads 10 px a side and keeps
        // 18 px for the arrows, so it has a width of its own.
        this->m_splatNeighbours = new QSpinBox(encCard);
        this->m_splatNeighbours->setRange(1, 512);
        this->m_splatNeighbours->setValue(ParticleSplatDefaults::kDefaultNeighbours);
        this->m_splatNeighbours->setMinimumWidth(84);
        this->m_splatNeighbours->setToolTip(u"Each splat's width is half the distance to its "
                                            u"N-th nearest particle, as in the ray-traced view."_s);
        this->m_splatPeriodic = new QCheckBox(u"Periodic box"_s, encCard);
        this->m_splatPeriodic->setChecked(true);
        this->m_splatPeriodic->setToolTip(
                u"Particles near a face of the simulation box find their neighbours across it "
                u"(the box's own period). Off: the faces are edges, and the particles there get "
                u"wider splats."_s);
        addRow(encCard, u"Neighbours"_s, this->m_splatNeighbours);
        addRow(encCard, QString(), this->m_splatPeriodic);
        visivo::dock::setRowVisible(this->m_splatWidthRow, false);   // splats only
        visivo::dock::setRowVisible(this->m_splatNeighbours, false);
        visivo::dock::setRowVisible(this->m_splatPeriodic, false);
        QObject::connect(this->m_splatWidthCombo, &QComboBox::currentIndexChanged, this, [this](int) {
            this->setSplatWidth(ParticleSplatDefaults::splatWidthFromKey(
                    this->m_splatWidthCombo->currentData().toString().toStdString()));
            this->broadcastComparisonRepresentation();
        });
        const auto detailChanged = [this]() {
            this->m_splatLengthsAsked.clear();
            if (this->geometryMode == GeometryMode::Gaussian && !this->entries.empty()) {
                this->updateGaussianSplats();
                this->renderWindow->Render();
            }
            this->pushRemoteState();
            this->broadcastComparisonRepresentation();
        };
        // Without keyboard tracking valueChanged comes from the arrows, Enter or leaving
        // the box, not from every digit typed (each would ask the backend).
        this->m_splatNeighbours->setKeyboardTracking(false);
        QObject::connect(this->m_splatNeighbours, &QSpinBox::valueChanged, this,
                         [detailChanged](int) { detailChanged(); });
        QObject::connect(this->m_splatPeriodic, &QCheckBox::toggled, this, detailChanged);

        // Render budget (GPU point LOD): cap how many points the mappers draw so
        // glyph modes stay smooth on million-point catalogues. Picking/stats use
        // the full data. userData holds the point cap (0 = unlimited).
        this->comboRenderBudget = new QComboBox(encCard);
        this->comboRenderBudget->addItem(u"500k"_s, 500000);
        this->comboRenderBudget->addItem(u"1M"_s, 1000000);
        this->comboRenderBudget->addItem(u"2M"_s, 2000000);
        this->comboRenderBudget->addItem(u"5M"_s, 5000000);
        this->comboRenderBudget->addItem(u"Unlimited"_s, 0);
        this->comboRenderBudget->setCurrentIndex(1);   // 1M default (matches m_renderBudget)
        this->comboRenderBudget->setToolTip(
                u"Maximum points drawn on the GPU. Above this a density-preserving "
                u"random subsample is shown; picking and stats still use every source."_s);
        addRow(encCard, u"Render budget"_s, this->comboRenderBudget);

        QObject::connect(this->comboColorScale, &QComboBox::currentIndexChanged, this,
                         [this](int) { this->updateColorMapping(); });
        QObject::connect(this->comboColormap, &QComboBox::currentIndexChanged, this, [this](int) {
            this->updateColorMapping();
            this->renderWindow->Render();
        });
        QObject::connect(this->spinColorGamma, &QDoubleSpinBox::valueChanged, this,
                         [this](double) { this->updateColorMapping(); });
        QObject::connect(this->comboRenderBudget, &QComboBox::currentIndexChanged, this,
                         [this](int) {
                             if (!this->comboRenderBudget)
                                 return;
                             this->m_renderBudget =
                                     this->comboRenderBudget->currentData().toInt();
                             if (this->entries.empty())
                                 return;
                             this->applyRenderBudget();
                             if (this->geometryMode == GeometryMode::Gaussian)
                                 this->updateGaussianSplats();
                             this->renderWindow->Render();
                             if (this->filterStatusLabel)
                                 this->filterStatusLabel->setText(
                                         this->renderBudgetStatusText());
                         });
        // ── Scene card ────────────────────────────────────────────────────────
        auto *sceneCard   = addSection(u"SCENE"_s);
        auto *sceneLayout = sceneCard->contentLayout();

        this->chkShowAxes        = new QCheckBox(u"Show axes"_s,          sceneCard);
        this->chkShowBoundingBox = new QCheckBox(u"Show bounding box"_s,  sceneCard);
        this->chkShowShells      = new QCheckBox(u"Show redshift shells"_s, sceneCard);
        this->chkShowAxes->setChecked(true);
        sceneLayout->addWidget(this->chkShowAxes);
        sceneLayout->addWidget(this->chkShowBoundingBox);
        sceneLayout->addWidget(this->chkShowShells);

        this->comboFrame = new QComboBox(sceneCard);
        this->comboFrame->addItems(
                { u"FK5 / J2000"_s, u"Galactic (l, b)"_s, u"Supergalactic (SGL, SGB)"_s });
        this->comboFrame->setToolTip(
                u"Coordinate frame for 3D scene positions.\n"
                u"FK5 / J2000: standard equatorial (RA, Dec).\n"
                u"Galactic (l, b): galactic longitude and latitude.\n"
                u"Supergalactic (SGL, SGB): de Vaucouleurs frame of the local "
                u"supercluster plane (the natural frame for cosmic-flow figures)."_s);
        this->comboCosmology = new QComboBox(sceneCard);
        this->comboCosmology->addItems(visivo::cosmology::presetNames());
        // The custom model is the one set in the calculator ("Use in 3-D
        // Catalogues"), so there is one definition of it, not one per window.
        this->comboCosmology->addItem(visivo::cosmology::customName());
        this->comboCosmology->setToolTip(
                u"Cosmology model for redshift → comoving distance.\n"
                u"Planck18 is integrated here (it matches astropy's to 0.06 %); the other\n"
                u"presets are computed on the backend with astropy.\n"
                u"Custom: the \u039bCDM set in Tools \u25b8 Cosmology Calculator, also computed\n"
                u"on the backend. The ray-traced and server-side views know the presets only."_s);

        // R-14: real-space (comoving) vs redshift-space (naive cz/H0) placement.
        this->comboDistanceMode = new QComboBox(sceneCard);
        this->comboDistanceMode->addItems(
                { u"Real-space (comoving)"_s, u"Redshift-space (cz/H₀)"_s });
        this->comboDistanceMode->setToolTip(
                u"How a source's radial distance is derived from its redshift.\n"
                u"Real-space: measured / model comoving distance (default).\n"
                u"Redshift-space: naive Hubble distance cz/H₀ from redshift alone.\n"
                u"When a source also has an INDEPENDENT real-space distance, the\n"
                u"shift between the two modes is its line-of-sight peculiar velocity\n"
                u"(redshift-space distortion). For redshift-only sources the shift\n"
                u"is just cz/H₀ − comoving D_C(z), not a peculiar velocity."_s);

        addRow(sceneCard, u"Frame"_s, this->comboFrame);
        this->m_sceneCard = sceneCard;

        // ── Cosmology card ────────────────────────────────────────────────────
        // The model and the distance convention decide WHERE every source is,
        // not how it looks, so they are not scene decoration and no longer sit
        // under "Scene" between the axes and the bounding box. They also say
        // what they did: the model changed and 300 positions moved, which the
        // status line at the bottom of a different page used to report.
        // The calculator and the list of unplaced sources are tools (Tools >
        // Cosmology); the model and the distance convention stay here, with what
        // they did.
        auto *cosmoCard = addSection(u"COSMOLOGY"_s);
        auto *cosmoLayout = cosmoCard->contentLayout();

        addRow(cosmoCard, u"Model"_s, this->comboCosmology);
        addRow(cosmoCard, u"Distance"_s, this->comboDistanceMode);

        this->m_cosmologyStatus = new QLabel(cosmoCard);
        this->m_cosmologyStatus->setWordWrap(true);
        this->m_cosmologyStatus->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
        cosmoLayout->addWidget(this->m_cosmologyStatus);
        // Placed, unplaced and uncertain sources (issue #265), and the list of
        // those that have no distance and are not drawn.
        this->m_placementStatus = new QLabel(cosmoCard);
        this->m_placementStatus->setWordWrap(true);
        this->m_placementStatus->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
        this->m_placementStatus->setToolTip(
                u"A source with no usable distance value and a redshift that is ≤ 0, zero (not "
                u"measured) or missing has no distance: it is left out of the scene.\n"
                u"A catalogue with no redshift and no distance column at all is shown on the "
                u"celestial sphere instead.\n"
                u"Below cz = 1000 km/s a distance from the redshift is uncertain by 30 % "
                u"or more: peculiar velocities are about 300 km/s."_s);
        cosmoLayout->addWidget(this->m_placementStatus);
        this->m_cosmoCard = cosmoCard;

        pageLayout->addStretch(1);
        this->m_pageViz = pageViz;
        pageViz->setParent(this);
        pageViz->hide();
    }

    // ── Source Info page (from UI file) ───────────────────────────────────────
    ui->groupInfo->setStyleSheet(cardStyle);
    ui->labelInfoHdr->setStyleSheet(hdrStyle);

    // ── Filters page ─────────────────────────────────────────────────────────
    // Widgets assigned to members here; signal/slot connections wired later
    // in the constructor body after the schema is known.
    {
        // The filters' parameters, in the Inspector's Analysis tab: a section
        // like the others of both docks (#684), opened by Tools > Filter Rows.
        auto *pageFilters = new visivo::dock::CollapsibleSection(u"FILTERS"_s, true, false);
        auto *filtersCardLayout = pageFilters->contentLayout();
        auto *filtersCard = pageFilters;

        this->filterList = new QListWidget(filtersCard);
        this->filterList->setSelectionMode(QAbstractItemView::SingleSelection);
        this->filterList->setToolTip(
                u"Active filters combined with AND. Double-click a row to edit it."_s);
        filtersCardLayout->addWidget(this->filterList);

        this->filterStatusLabel = new QLabel(filtersCard);
        this->filterStatusLabel->setWordWrap(true);
        this->filterStatusLabel->setStyleSheet(
                QStringLiteral("QLabel { color: %1; font-size: 9px; }")
                        .arg(QLatin1StringView(VisivoTheme::kOnSurfaceVariant())));
        filtersCardLayout->addWidget(this->filterStatusLabel);

        // The filter buttons, under the list they act on.
        auto *actionsCard = pageFilters;
        auto *actionsCardLayout = filtersCardLayout;

        this->btnFilterAdd      = new QPushButton(u"Add field filter…"_s, actionsCard);
        this->btnFilterAddSpatial = new QPushButton(u"Select 3-D region…"_s, actionsCard);
        this->btnFilterAddSpatial->setToolTip(
                u"Create a named box or spherical selection over the full dataset."_s);
        this->btnFilterRemove   = new QPushButton(u"Remove"_s,    actionsCard);
        this->btnFilterClearAll = new QPushButton(u"Clear All"_s, actionsCard);
        this->btnFilterApply    = new QPushButton(u"Apply"_s,     actionsCard);
        actionsCardLayout->addWidget(this->btnFilterAdd);
        actionsCardLayout->addWidget(this->btnFilterAddSpatial);
        actionsCardLayout->addWidget(this->btnFilterRemove);
        actionsCardLayout->addWidget(this->btnFilterClearAll);
        actionsCardLayout->addWidget(this->btnFilterApply);

        // Add and Edit open their fields here, under the list (issue #818), not in a dialog.
        this->m_fieldFilterEditor = new FieldFilterEditor(actionsCard);
        this->m_regionFilterEditor = new RegionFilterEditor(actionsCard);
        this->m_fieldFilterEditor->hide();
        this->m_regionFilterEditor->hide();
        actionsCardLayout->addWidget(this->m_fieldFilterEditor);
        actionsCardLayout->addWidget(this->m_regionFilterEditor);

        this->m_pageFilters = pageFilters;
        pageFilters->setParent(this);
        pageFilters->hide();
    }

    // ── Scientific copilot page ───────────────────────────────────────────────
    // Grounded Q&A over the loaded catalogue (catalogue_summary + cosmology_distance
    // tools) plus reversible camera control. The dataset id is set later, once the
    // catalogue open request returns (see the open handlers in the .cpp).
    // The copilot is the Inspector's own tab now (installCopilot creates it), so
    // nothing is built here — see setupWorkspaceDocks().

    // View menu: the same two entries as the image and cube viewers, naming the
    // docks rather than a "Controls Sidebar" that exists nowhere else.
    auto *actionSession = new QAction(u"Session Data Panel"_s, this);
    actionSession->setCheckable(true);
    actionSession->setChecked(true);
    this->actionShowControlsSidebar = new QAction(u"Inspector Panel"_s, this);
    this->actionShowControlsSidebar->setCheckable(true);
    this->actionShowControlsSidebar->setChecked(true);
    QAction *before = ui->menuView->actions().isEmpty() ? nullptr
                                                        : ui->menuView->actions().first();
    ui->menuView->insertAction(before, actionSession);
    ui->menuView->insertAction(before, this->actionShowControlsSidebar);
    ui->menuView->insertSeparator(before);
    QObject::connect(actionSession, &QAction::toggled, this, [this](bool checked) {
        if (this->m_workspaceChrome)
            this->m_workspaceChrome->setSessionCollapsed(!checked);
    });
    QObject::connect(this->actionShowControlsSidebar, &QAction::toggled, this,
                     [this](bool checked) {
                         if (this->m_workspaceChrome)
                             this->m_workspaceChrome->setInspectorCollapsed(!checked);
                     });
    this->m_actionSessionPanel = actionSession;
}

void vtkWindowCatalogue3D::setupRenderer()
{
    // Attach render window to the Qt VTK widget.
    ui->vtk->setRenderWindow(renderWindow.Get());
    ui->vtk->setEnableTouchEventProcessing(false);
    // The scene must stay in view when the pane changes shape (eventFilter, QEvent::Resize).
    ui->vtk->installEventFilter(this);
    visivo::addResetKeyView(ui->vtk, /*main=*/true);
    qInfo() << "[catalogue3d] widget type:" << ui->vtk->metaObject()->className()
            << "touch-processing disabled to match vtkWindowCube";

    renderer->SetBackground(visivo::renderbg::kParticleLocal[0], visivo::renderbg::kParticleLocal[1],
                            visivo::renderbg::kParticleLocal[2]);
    renderWindow->AddRenderer(renderer);

    // Trackball camera – standard 3D navigation, matching the cube viewer approach:
    // use the stock VTK style and keep catalogue logic in separate observers.
    auto style = vtkSmartPointer<vtkInteractorStyleTrackballCamera>::New();
    ui->vtk->interactor()->SetInteractorStyle(style);
    qInfo() << "[catalogue3d] installed interactor style:" << style->GetClassName();

    // Orientation axes widget (bottom-left corner, non-interactive).
    vtkNew<vtkAxesActor> axesActor;
    axesWidget->SetOrientationMarker(axesActor);
    axesWidget->SetInteractor(ui->vtk->interactor());
    axesWidget->SetViewport(0.0, 0.0, 0.14, 0.14);
    axesWidget->EnabledOn();
    axesWidget->InteractiveOff();

    // ── Mouse observers ───────────────────────────────────────────────────────
    auto cb = vtkSmartPointer<vtkCallbackCommand>::New();
    cb->SetCallback([](vtkObject *, unsigned long eid, void *clientData, void *) {
        static_cast<vtkWindowCatalogue3D *>(clientData)->onMouseEvent(eid);
    });
    cb->SetClientData(this);
    // Passive: called whatever has the interactor's focus. The trackball style
    // grabs focus on a button press (to rotate), and an ordinary observer then
    // never saw the release, so a single click never selected anything; only
    // a double-click, whose second press the style does not grab, did.
    cb->PassiveObserverOn();

    auto *inter = ui->vtk->interactor();
    inter->AddObserver(vtkCommand::MouseMoveEvent,         cb);
    inter->AddObserver(vtkCommand::LeftButtonPressEvent,   cb);
    inter->AddObserver(vtkCommand::LeftButtonReleaseEvent, cb);
    inter->AddObserver(vtkCommand::LeftButtonDoubleClickEvent, cb);
    // Before each render, the box axis the camera looks along is left out
    // (hideEdgeOnAxes), and the hover and selection markers are re-sized for the
    // camera, so they keep a few pixels on screen through zoom and rotation.
    // Setting the same radius again does not modify the source: a render with
    // no camera change re-executes nothing.
    auto markerCb = vtkSmartPointer<vtkCallbackCommand>::New();
    markerCb->SetCallback([](vtkObject *, unsigned long, void *clientData, void *) {
        auto *self = static_cast<vtkWindowCatalogue3D *>(clientData);
        self->refreshHighlightSizes();
        self->hideEdgeOnAxes();
    });
    markerCb->SetClientData(this);
    // Removed in the destructor: the renderer is a member, but a render during
    // the window's destruction must not reach a half-destroyed window.
    this->m_markerObserverTag = this->renderer->AddObserver(vtkCommand::StartEvent, markerCb);

    qInfo() << "[catalogue3d] observer registration complete;"
            << "hover observer is separate from camera interaction";
}

void vtkWindowCatalogue3D::ensureCatalogueDock()
{
    if (this->catalogueDock) {
        return;
    }
    this->catalogueDock = new QDockWidget(u"Catalogue"_s, this);
    this->catalogueDock->setObjectName(u"Catalogue3DDock"_s);
    auto *dockWidget = new QWidget(this->catalogueDock);
    auto *dockLayout = new QVBoxLayout(dockWidget);
    dockLayout->setContentsMargins(4, 4, 4, 4);
    dockLayout->setSpacing(0);

    // Table only — mappings live in the Visualization sidebar page;
    // selected-source details live in the Source Info sidebar page.
    this->catalogueTableView = new QTableView(dockWidget);
    this->catalogueTableModel = new Catalogue3DTableModel(this->catalogueDock);
    this->catalogueTableView->setModel(this->catalogueTableModel);
    this->catalogueTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    // Several rows can be selected (Shift, Cmd/Ctrl, Select All) and sent
    // over SAMP as a subset; the current row is still the selected source.
    this->catalogueTableView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    this->catalogueTableView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    this->catalogueTableView->setAlternatingRowColors(true);
    this->catalogueTableView->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    this->catalogueTableView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    // The table's own row numbers (Catalogue3DTableModel::headerData), the
    // ones SAMP row messages and the status line use.
    this->catalogueTableView->verticalHeader()->setVisible(true);
    this->catalogueTableView->horizontalHeader()->setStretchLastSection(false);
    this->catalogueTableView->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    // The table is not sortable on purpose: a row's number is the row's place in the
    // table the file or the backend holds, and the selection, the filters, the SAMP row
    // messages and the status line all name rows by it. Sorting would move rows away from
    // those numbers, and a sampled remote table holds only some of the rows to sort.
    // A click on a header says so instead of doing nothing (#642).
    {
        const QString why =
                u"The table keeps the order of the data: a row number is the row's place in "
                u"it, and the selection, filters and SAMP messages use it, so it cannot be "
                u"sorted by a column."_s;
        QHeaderView *header = this->catalogueTableView->horizontalHeader();
        header->setSectionsClickable(true);
        header->setToolTip(why);
        QObject::connect(header, &QHeaderView::sectionClicked, this,
                         [this, why]() { this->statusBar()->showMessage(why, 8000); });
    }
    dockLayout->addWidget(this->catalogueTableView, 1);

    // Why the table is empty, when a first query failed (issue #723).
    this->m_tableNotice = new QWidget(dockWidget);
    auto *noticeLayout = new QHBoxLayout(this->m_tableNotice);
    noticeLayout->setContentsMargins(0, 0, 0, 4);
    this->m_tableNoticeText = new QLabel(this->m_tableNotice);
    this->m_tableNoticeText->setWordWrap(true);
    this->m_tableNoticeText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->m_tableRetry = new QPushButton(u"Retry"_s, this->m_tableNotice);
    this->m_tableRetry->setToolTip(u"Ask the backend for the first rows again."_s);
    noticeLayout->addWidget(this->m_tableNoticeText, 1);
    noticeLayout->addWidget(this->m_tableRetry, 0, Qt::AlignTop);
    dockLayout->insertWidget(0, this->m_tableNotice);
    this->m_tableNotice->hide();
    QObject::connect(this->m_tableRetry, &QPushButton::clicked, this, [this]() {
        if (this->filterBusy)
            return;
        this->m_tableNoticeText->setText(u"Asking the backend for the first rows again…"_s);
        this->queryAppliedFilters();
    });
    if (this->m_firstQueryFailed)
        this->showTableNotice(this->m_openError);
    // What came in and what did not (issue #864): above the table, where the rows are.
    this->m_loadNoteLabel = new QLabel(dockWidget);
    this->m_loadNoteLabel->setWordWrap(true);
    this->m_loadNoteLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->m_loadNoteLabel->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    dockLayout->insertWidget(0, this->m_loadNoteLabel);
    this->refreshLoadNote();

    this->catalogueDock->setWidget(dockWidget);
    this->addDockWidget(Qt::BottomDockWidgetArea, this->catalogueDock);
    QObject::connect(this->catalogueDock, &QDockWidget::visibilityChanged, this,
                     [this](bool visible) {
                         if (!visible || !this->m_catalogueTableStale)
                             return;
                         this->refreshCatalogueTable();
                         this->syncTableSelection(this->selectedIndex);
                     });
    QObject::connect(this, &vtkWindowCatalogue3D::sourceSelectionChanged, this,
                     &vtkWindowCatalogue3D::syncTableSelection);
    QObject::connect(this->catalogueTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                     this, [this](const QModelIndex &current) {
        if (this->syncingTableSelection) {
            return;
        }
        // The user's own click in the table: its selection (several rows,
        // with Shift or Cmd/Ctrl) stays as they made it.
        this->tableDrivenSelection = true;
        this->setSelectedSource(current.isValid() ? current.row() : -1);
        this->tableDrivenSelection = false;
    });
    // Cmd/Ctrl-click on the selected source's row deselects it without moving
    // the current row: it is no longer the selected source then.
    QObject::connect(this->catalogueTableView->selectionModel(), &QItemSelectionModel::selectionChanged,
                     this, [this](const QItemSelection &, const QItemSelection &deselected) {
        if (this->syncingTableSelection || this->selectedIndex < 0)
            return;
        bool lost = false;
        for (const QItemSelectionRange &range : deselected) {
            if (range.top() <= this->selectedIndex && this->selectedIndex <= range.bottom())
                lost = true;
        }
        if (!lost || this->catalogueTableView->selectionModel()->isRowSelected(this->selectedIndex))
            return;
        this->tableDrivenSelection = true;
        this->setSelectedSource(-1);
        this->tableDrivenSelection = false;
    });
    QObject::connect(this->catalogueTableView, &QTableView::doubleClicked, this,
                     [this](const QModelIndex &index) {
        if (index.isValid()) {
            this->setSelectedSource(index.row());
            this->centerOnSource(index.row());
        }
    });
    QObject::connect(this->comboMapX, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!this->comboMapX || this->updatingMappingControls) {
            return;
        }
        this->mapXKey = this->comboMapX->currentData().toString();
        this->updatePointPositions();
        this->renderWindow->Render();
    });
    QObject::connect(this->comboMapY, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!this->comboMapY || this->updatingMappingControls) {
            return;
        }
        this->mapYKey = this->comboMapY->currentData().toString();
        this->updatePointPositions();
        this->renderWindow->Render();
    });
    QObject::connect(this->comboMapZ, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!this->comboMapZ || this->updatingMappingControls) {
            return;
        }
        this->mapZKey = this->comboMapZ->currentData().toString();
        this->updatePointPositions();
        this->renderWindow->Render();
    });
    QObject::connect(this->comboMapColor, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!this->comboMapColor || this->updatingMappingControls) {
            return;
        }
        this->mapColorKey = this->comboMapColor->currentData().toString();
        // The user's own choice ends the wait for a better default (#563).
        if (!this->m_choosingDefaultColour)
            this->m_defaultColourPending = false;
        // The range and the scale were for the previous column: a new column
        // opens on its own range, and a table of points chooses Log again.
        this->m_colorUserRange[0] = this->m_colorUserRange[1] = 0.0;
        this->clearRemoteColourRange();
        if (this->comboColorScale) {
            const QSignalBlocker block(this->comboColorScale);
            this->comboColorScale->setCurrentIndex(static_cast<int>(LutScale::Mode::Linear));
        }
        this->m_defaultScaleChosen = false;
        this->updateColorMapping();
        this->updateWindowTitle();
        this->updateComparisonUi();
        this->renderWindow->Render();
        // An open editor shows the new column (its histogram and range), or
        // its next Apply would set the old range on it.
        if (this->m_lutEditor && this->m_lutEditor->isVisible()) {
            if (this->mapColorKey == u"builtin:morphology"_s)
                this->m_lutEditor->hide();
            else
                this->showLutEditor();
        }
    });
}

void vtkWindowCatalogue3D::showTableNotice(const QString &text)
{
    if (!this->m_tableNotice)
        return;   // the dock is made after the first query: it shows this then
    this->m_tableNoticeText->setText(
            u"No rows are loaded: %1\nThe table has %2 rows on the backend. Retry asks for "
            u"the first rows again."_s
                    .arg(text.trimmed(),
                         QLocale().toString(std::max<qint64>(this->m_tableRows, 0))));
    this->m_tableNotice->show();
}

void vtkWindowCatalogue3D::hideTableNotice()
{
    if (this->m_tableNotice)
        this->m_tableNotice->hide();
}

QString vtkWindowCatalogue3D::loadNoteText() const
{
    QStringList lines = this->m_openNotes;
    qint64 left = 0;
    QStringList reasons;
    for (auto it = this->m_skippedByReason.cbegin(); it != this->m_skippedByReason.cend(); ++it) {
        left += it.value();
        reasons << u"%1 %2 %3"_s.arg(it.value()).arg(it.value() == 1 ? u"row"_s : u"rows"_s,
                                                     it.key());
    }
    if (left > 0)
        lines << u"%1 of the rows read are left out: %2."_s.arg(left).arg(reasons.join(u"; "_s));
    return lines.join(u'\n');
}

void vtkWindowCatalogue3D::refreshLoadNote()
{
    const QString text = this->loadNoteText();
    if (this->m_loadNoteLabel) {
        this->m_loadNoteLabel->setText(text);
        this->m_loadNoteLabel->setVisible(!text.isEmpty());
    }
    ui->labelStatus->setToolTip(text);
}

void vtkWindowCatalogue3D::refreshCatalogueTable()
{
    if (!this->catalogueTableModel) {
        return;
    }
    // A pane's table sits in a window that is not shown (its host lists the rows): filling
    // it, and sizing its columns, was most of what a pane cost to make. It is done when its
    // dock is first shown (ensureCatalogueDock).
    if (this->m_madeAsPeer && this->catalogueDock && !this->catalogueDock->isVisible()) {
        this->m_catalogueTableStale = true;
        return;
    }
    this->m_catalogueTableStale = false;
    visivo::panedebug::Laps laps(this->m_debugName);
    this->catalogueTableModel->setCatalogue(&this->entries, &this->schema);
    laps.lap(u"table: model reset"_s);
    if (this->catalogueTableView) {
        this->catalogueTableView->resizeColumnsToContents();
        laps.lap(u"table: column widths"_s);
    }
}

void vtkWindowCatalogue3D::detectVelocityColumns()
{
    this->m_velocityColIdx[0] = this->m_velocityColIdx[1] = this->m_velocityColIdx[2] = -1;
    for (int i = 0; i < this->rawHeaders.size(); ++i) {
        const QString h = this->rawHeaders.at(i).trimmed().toLower();
        if (h == u"vx"_s)
            this->m_velocityColIdx[0] = i;
        else if (h == u"vy"_s)
            this->m_velocityColIdx[1] = i;
        else if (h == u"vz"_s)
            this->m_velocityColIdx[2] = i;
    }
}

void vtkWindowCatalogue3D::populateMappingControls()
{
    if (!this->comboMapX || !this->comboMapY || !this->comboMapZ || !this->comboMapSize
        || !this->comboMapColor) {
        return;
    }

    this->numericRawFieldIndices.clear();
    for (int column = 0; column < static_cast<int>(this->schema.fields.size()); ++column) {
        const QString type = this->schema.fields[static_cast<std::size_t>(column)].type.toLower();
        if (type == QStringLiteral("float") || type == QStringLiteral("int")) {
            this->numericRawFieldIndices.push_back(column);
        }
    }

    this->updatingMappingControls = true;
    const auto fillAxisCombo = [this](QComboBox *combo, const QString &currentKey, const QString &defaultKey) {
        combo->clear();
        // A cartesian table's positions are its own columns, not computed.
        const auto label = [this](const QString &axis, const QString &column) {
            return this->m_cartesian && !column.isEmpty()
                    ? u"%1 (position)"_s.arg(column)
                    : u"Computed Cartesian %1"_s.arg(axis);
        };
        combo->addItem(label(u"X"_s, this->schema.xFieldName), QStringLiteral("computed:x"));
        combo->addItem(label(u"Y"_s, this->schema.yFieldName), QStringLiteral("computed:y"));
        combo->addItem(label(u"Z"_s, this->schema.zFieldName), QStringLiteral("computed:z"));
        for (const int index : this->numericRawFieldIndices) {
            combo->addItem(QStringLiteral("raw:%1").arg(this->rawHeaders.value(index)),
                           QStringLiteral("raw:%1").arg(index));
        }
        int comboIndex = combo->findData(currentKey);
        if (comboIndex < 0) {
            comboIndex = combo->findData(defaultKey);
        }
        combo->setCurrentIndex(std::max(0, comboIndex));
    };
    fillAxisCombo(this->comboMapX, this->mapXKey, QStringLiteral("computed:x"));
    fillAxisCombo(this->comboMapY, this->mapYKey, QStringLiteral("computed:y"));
    fillAxisCombo(this->comboMapZ, this->mapZKey, QStringLiteral("computed:z"));

    const QJsonObject radiusDefinitions =
            this->m_componentMetadata.value(u"radius_definitions"_s).toObject();
    this->comboMapSize->clear();
    this->comboMapSize->addItem(u"Fixed"_s, QStringLiteral("builtin:fixed"));
    this->comboMapSize->addItem(u"Major axis"_s, QStringLiteral("builtin:major"));
    this->comboMapSize->addItem(u"LLS"_s, QStringLiteral("builtin:lls"));
    this->comboMapSize->addItem(u"Flux"_s, QStringLiteral("builtin:flux"));
    for (const int index : this->numericRawFieldIndices) {
        const QString header = this->rawHeaders.value(index);
        // A SubFind radius (R_vir, R500, R2500) is defined against the mean
        // background density, not the critical one most catalogues use: said
        // next to the choice, in the backend's words.
        const QString definition = radiusDefinitions.value(header.toLower()).toString();
        this->comboMapSize->addItem(
                QStringLiteral("raw:%1").arg(visivo::framing::radiusWithDefinition(header,
                                                                                   definition)),
                QStringLiteral("raw:%1").arg(index));
        if (!definition.isEmpty())
            this->comboMapSize->setItemData(
                    this->comboMapSize->count() - 1,
                    u"SubFind radius %1."_s.arg(
                            visivo::framing::radiusWithDefinition(header, definition)),
                    Qt::ToolTipRole);
    }
    int sizeIndex = this->comboMapSize->findData(this->mapSizeKey);
    this->comboMapSize->setCurrentIndex(sizeIndex >= 0 ? sizeIndex : 0);

    // Keep velocity-column indices consistent with the current columns.
    this->detectVelocityColumns();
    const bool hasVelocity = this->m_velocityColIdx[0] >= 0 && this->m_velocityColIdx[1] >= 0
            && this->m_velocityColIdx[2] >= 0;

    // The "Arrows (velocity)" shape is only meaningful with vx/vy/vz — add/remove
    // it to match (it is the 5th item, index 4, handled in updateGeometryMode()).
    if (this->comboGeometry) {
        const QString arrowsLabel = u"Arrows (velocity)"_s;
        const int arrowsIdx = this->comboGeometry->findText(arrowsLabel);
        if (hasVelocity && arrowsIdx < 0) {
            this->comboGeometry->addItem(arrowsLabel);
        } else if (!hasVelocity && arrowsIdx >= 0) {
            const bool wasCurrent = this->comboGeometry->currentIndex() == arrowsIdx;
            {
                QSignalBlocker blk(this->comboGeometry);
                if (wasCurrent)
                    this->comboGeometry->setCurrentIndex(0);
                this->comboGeometry->removeItem(arrowsIdx);
            }
            // The mode from the shape now shown (item 0 is Point on a point
            // table, not Ellipsoid), and through the one place that knows
            // about Ray-traced light: setting the mode here left a ray-traced
            // view up under a mode that said otherwise.
            if (wasCurrent)
                this->updateGeometryMode();
        }
    }

    this->comboMapColor->clear();
    this->comboMapColor->addItem(u"Morphology color"_s, QStringLiteral("builtin:morphology"));
    if (hasVelocity)   // peculiar-velocity magnitude √(vx²+vy²+vz²)
        this->comboMapColor->addItem(u"Speed |v|"_s, QStringLiteral("builtin:speed"));
    for (const int index : this->numericRawFieldIndices) {
        this->comboMapColor->addItem(QStringLiteral("raw:%1").arg(this->rawHeaders.value(index)),
                                     QStringLiteral("raw:%1").arg(index));
    }
    int colorIndex = this->comboMapColor->findData(this->mapColorKey);
    this->comboMapColor->setCurrentIndex(colorIndex >= 0 ? colorIndex : 0);
    this->updatingMappingControls = false;
    // The columns are known now: the Compare quantities preset can say whether it runs.
    this->refreshComparePresetAction();
}

// ── Shared viewer chrome ─────────────────────────────────────────────────────
//
// The image and cube viewers open with a command bar across the top — the file's
// path, a tag naming what the file IS, the ⌘K search, the live backend chip —
// and a status rail along the bottom. This window had none of it: the only clue
// to which catalogue was on screen was the title bar, and the only sign that the
// backend was alive was that things happened when you clicked. It is the same
// kind of window; it gets the same chrome.

void vtkWindowCatalogue3D::setupViewerChrome()
{
    VisivoTheme::ViewerToolbarSpec spec;
    spec.filePath = this->filepath;
    spec.displayName = this->m_label.displayName;
    spec.primaryTag = this->m_pointTable
            ? QStringLiteral("%1 · %L2 rows").arg(this->particleTag()).arg(this->m_tableRows)
            : QStringLiteral("CAT · %1 sources").arg(this->entries.size());
    // A concatenated catalogue is several files behaving as one, which is worth
    // saying here: the path pill can only show the first of them.
    // Where the table is held: "remote" alone read as where it is drawn, next to
    // the rendering badge (Local · sample …), and was shown on this machine's own
    // backend too.
    const QString held = visivo::backendIsLocal(this->backendUrl)
            ? QStringLiteral("local backend")
            : QStringLiteral("remote backend");
    spec.secondaryTag = this->m_cataloguePaths.size() > 1
            ? QStringLiteral("%1 files · %2").arg(this->m_cataloguePaths.size()).arg(held)
            : held;

    VisivoTheme::ViewerToolbarWidgets widgets;
    this->m_workspaceChrome = WorkspaceChrome::installCommandBar(
            this, spec, this->backendUrl, this->backendToken, this->remoteSessionId, &widgets);
    if (!this->m_workspaceChrome)
        return;

    this->m_kindTag = widgets.primaryTag;
    if (widgets.primaryTag) {
        widgets.primaryTag->setToolTip(u"Columns in this catalogue, and which of "
                                       u"them are its coordinates."_s);
        QObject::connect(widgets.primaryTag, &QToolButton::clicked, this,
                         [this]() { this->showCatalogueFieldsDialog(); });
    }
    this->m_workspaceChrome->installStatusRail();
    this->setupWorkspaceDocks();
    this->m_workspaceChrome->start();

    // Say what the positions on screen ARE before the user touches anything: a
    // panel that only speaks once something changes leaves the first — and most
    // common — state unexplained.
    this->refreshViewerChrome();
}

void vtkWindowCatalogue3D::setupWorkspaceDocks()
{
    // Session Data on the left, Inspector on the right — the same two docks, in
    // the same places, with the same collapse-to-a-rail behaviour as the image
    // and cube viewers. This window used to carry a control rail of its own
    // design instead, so moving between a cube and a catalogue meant learning
    // the window again.
    WorkspaceChrome *chrome = this->m_workspaceChrome;
    if (!chrome)
        return;

    chrome->installSessionDock(this->filepath, this->shownName(),
                               this->m_pointTable && !this->m_particlesByRule
                                       ? this->particleTag().toLower()
                                       : u"catalogue"_s,
                               this->m_ownerScope);
    // What the panes show is listed under the dataset (a quantity row focuses its pane).
    QObject::connect(chrome, &WorkspaceChrome::sessionRowActivated, this,
                     &vtkWindowCatalogue3D::onSessionRowActivated);
    QObject::connect(chrome, &WorkspaceChrome::sessionRowSelected, this,
                     &vtkWindowCatalogue3D::onSessionRowActivated);
    QObject::connect(chrome, &WorkspaceChrome::sessionPaneBadgeActivated, this,
                     [this](int number) { this->setActivePane(number - 1); });
    // (#580) Delete and "Remove from Session" on a quantity row close its pane; the
    // particles and the SubFind catalogue rows refuse with a reason.
    if (SessionDataTree *tree = chrome->sessionTree()) {
        visivo::removal::Handler handler;
        handler.refuse = [this](const AnalysisProduct &p) { return this->paneRemovalRefusal(p); };
        handler.remove = [this](const QStringList &ids) { this->removePaneProducts(ids); };
        tree->setRemovalHandler(std::move(handler));
        QObject::connect(chrome, &WorkspaceChrome::sessionRowContextMenu, this,
                         [tree](const QString &, const QString &productId, const QPoint &at) {
                             if (productId.isEmpty())
                                 return;
                             QMenu menu;
                             tree->appendRemoveAction(&menu, productId);
                             if (!menu.isEmpty())
                                 menu.exec(at);
                         });
    }
    // A pane's own combo is connected by its host (addPaneWindow): only a window that is not
    // a pane updates the rows here, so a change is not listed twice.
    if (this->comboMapColor)
        QObject::connect(this->comboMapColor, &QComboBox::currentIndexChanged, this, [this]() {
            if (!this->m_paneHost)
                this->refreshPaneProducts();
        });
    this->refreshPaneProducts();
    // Design #1d: what is drawn and how it is drawn lives in the LEFT column,
    // under the dataset it belongs to.
    if (this->m_pageViz) {
        this->m_pageViz->show();
        chrome->addSessionLayers(this->m_pageViz);
    }

    InspectorPanel *panel = chrome->installInspectorDock();
    if (!panel)
        return;
    // Built row by row rather than with setProperties(), because two of them
    // have to be updated later and re-running setProperties() clears the page —
    // taking the Source Info section mounted below it with it.
    // Styled by the Inspector itself, so a row this window updates later looks
    // and behaves exactly like the ones it owns — elided to the column, with the
    // whole value in the tooltip.
    const auto valueLabel = [](const QString &text) {
        auto *label = new QLabel;
        InspectorPanel::applyValueStyle(label, text);
        return label;
    };
    panel->clearProperties();
    panel->addPropertyRow(u"Dataset"_s, this->shownName());
    const bool subfind = this->m_componentMetadata.value(u"catalogue_kind"_s).toString()
            == u"subfind"_s;
    panel->addPropertyRow(u"Type"_s, subfind ? u"SUBFIND CATALOGUE"_s : u"CATALOGUE"_s);
    this->m_propSources = valueLabel(QString::number(this->entries.size()));
    panel->addPropertyRow(u"Sources"_s, this->m_propSources);
    panel->addPropertyRow(u"Columns"_s, QString::number(this->schema.fields.size()));
    if (!this->m_componentMetadata.isEmpty()) {
        panel->addPropertyRow(subfind ? u"Objects"_s : u"Particle type"_s,
                              this->m_componentMetadata.value(u"name"_s).toString());
        if (subfind)
            panel->addPropertyRow(u"Interaction"_s,
                                  u"Select to inspect; double-click to frame its radius"_s);
        const QString stored = particleUnitsSummary(
                this->m_componentMetadata.value(u"units"_s).toObject());
        if (!stored.isEmpty())
            panel->addPropertyRow(u"Stored units"_s, stored);
        const QString physical = particlePhysicalSummary(
                this->m_componentMetadata.value(u"physical"_s).toObject());
        if (!physical.isEmpty())
            panel->addPropertyRow(u"Conversion"_s, physical);
    }
    // A legacy FoF catalogue's positions were moved into its snapshot's frame
    // (#640): the lead on the row, the backend's whole sentence on hover.
    const QString frameNote = visivo::positionFrameNote(this->m_snapshotMetadata);
    if (!frameNote.isEmpty()) {
        QLabel *frame = valueLabel(visivo::positionFrameSummary(frameNote));
        frame->setToolTip(VisivoTheme::wrappingToolTip(
                u"Positions: %1"_s.arg(frameNote)));
        panel->addPropertyRow(u"Positions"_s, frame);
    }
    if (this->m_label.temporaryCopy) {
        // The staged copy's hashed name says nothing, and the file goes away
        // with the backend's clean-up: say what it is, the path on hover.
        QLabel *path = valueLabel(u"temporary copy, received over SAMP"_s);
        path->setToolTip(VisivoTheme::wrappingToolTip(this->filepath));
        panel->addPropertyRow(u"Path"_s, path);
    } else {
        panel->addPropertyRow(u"Path"_s, this->filepath);
    }
    this->m_propSession = valueLabel(this->remoteSessionId);
    panel->addPropertyRow(u"Session"_s, this->m_propSession);
    panel->addPropertyRow(u"Backend"_s, this->backendUrl);
    // The selected source's details sit under those properties: both answer
    // "what am I looking at", which is what the Properties tab is for.
    if (ui->pageInfo)
        panel->addPropertiesSection(ui->pageInfo);
    // Filtering is an analysis of the catalogue, not a view setting.
    if (this->m_pageFilters) {
        this->m_pageFilters->show();
        panel->addAnalysisSection(this->m_pageFilters);
    }
    // The tools, from the one table that also feeds the Tools menu (#684).
    this->mountToolsInInspector(panel);

    // The copilot becomes the Inspector's own tab, as in the other viewers.
    if (!this->backendUrl.isEmpty()) {
        this->m_copilot = chrome->installCopilot(this->backendUrl, this->backendToken,
                                                 this->remoteDatasetId);
        if (this->m_copilot) {
            this->m_copilot->setSuggestions({
                    u"What columns does this catalogue have?"_s,
                    u"What's the redshift range?"_s,
                    u"Comoving distance at redshift 0.1?"_s });
            // By this window's own key: comparison views share the dataset id,
            // and the last one registered took every view's actions (#446).
            this->m_copilot->setActionTarget(this->m_copilotRouteKey);
            // The rows this window shows: the copilot's catalogue_summary describes them.
            const QPointer<vtkWindowCatalogue3D> self(this);
            this->m_copilot->setSelectionSource([self]() {
                return self ? BackendClient::tabularFiltersJson(self->m_appliedFilters.filters())
                            : QJsonArray();
            });
            CopilotActionRouter::instance()->registerTarget(
                    this->remoteDatasetId, this,
                    [this](const QList<QJsonObject> &acts) { this->applyCopilotActions(acts); },
                    [this]() { this->undoCopilotActions(); }, this->m_copilotRouteKey);
        }
    }

    // Seed the two checkmarks from the docks' ACTUAL state: the Inspector opens
    // as a rail by design (§4.1.4), so an action that starts checked means the
    // first click asks for a collapse that has already happened and nothing
    // moves — which is exactly what it did.
    if (this->m_actionSessionPanel) {
        QSignalBlocker block(this->m_actionSessionPanel);
        this->m_actionSessionPanel->setChecked(!chrome->sessionCollapsed());
    }
    if (this->actionShowControlsSidebar) {
        QSignalBlocker block(this->actionShowControlsSidebar);
        this->actionShowControlsSidebar->setChecked(!chrome->inspectorCollapsed());
    }

    // Keep the View-menu checkmarks in step with a collapse done by clicking the
    // dock's own chevron.
    QObject::connect(chrome, &WorkspaceChrome::dockCollapseChanged, this, [this]() {
        if (!this->m_workspaceChrome)
            return;
        if (this->m_actionSessionPanel) {
            QSignalBlocker block(this->m_actionSessionPanel);
            this->m_actionSessionPanel->setChecked(!this->m_workspaceChrome->sessionCollapsed());
        }
        if (this->actionShowControlsSidebar) {
            QSignalBlocker block(this->actionShowControlsSidebar);
            this->actionShowControlsSidebar->setChecked(
                    !this->m_workspaceChrome->inspectorCollapsed());
        }
    });
}

void vtkWindowCatalogue3D::updateWindowTitle()
{
    const QString name = this->shownName();
    if (this->m_pointTable) {
        const QString quantity = !this->m_comparisonGroup.isEmpty() && this->comboMapColor
                ? u" · %1 · %2"_s.arg(
                          this->comboMapColor->currentText().remove(u"raw:"_s),
                          this->m_comparisonLinked ? u"LINKED"_s : u"UNLINKED"_s)
                : QString();
        this->setWindowTitle(
                u"3D Points, %1%2  (%L3 rows)"_s.arg(name, quantity).arg(this->m_tableRows));
        return;
    }
    const int loaded = static_cast<int>(this->entries.size());
    this->setWindowTitle(this->m_totalCount > loaded
                                 ? u"3D Catalogue, %1  (%2 of %3 sources)"_s.arg(name)
                                           .arg(loaded)
                                           .arg(this->m_totalCount)
                                 : u"3D Catalogue, %1  (%2 sources)"_s.arg(name).arg(loaded));
}

QString vtkWindowCatalogue3D::shownName() const
{
    // A snapshot's particle type (#31): "snap_010.0 · gas"; a file: its name.
    return this->m_label.displayName.isEmpty() ? visivo::datasetDisplayName(this->filepath)
                                               : this->m_label.displayName;
}

QString vtkWindowCatalogue3D::particleTag() const
{
    // The format of a simulation's particles, for the command bar: VBT,
    // GADGET, or a table's own (IPAC, CSV) when its rows are particles.
    return visivo::particleFormatLabel(this->m_tableFormat, this->filepath);
}

void vtkWindowCatalogue3D::updateLoadMoreButtons()
{
    const bool hasMore = this->hasMoreRows();
    if (this->btnLoadAll) {
        const bool canLoadAll = this->canLoadAllLocally();
        this->btnLoadAll->setVisible(hasMore);
        this->btnLoadAll->setEnabled(canLoadAll);
        this->btnLoadAll->setText(canLoadAll ? u"Load all"_s : u"Load all (too large)"_s);
        this->btnLoadAll->setToolTip(
                canLoadAll
                        ? u"Load every remaining source at once (no paging). May use "
                          u"significant memory for large catalogues."_s
                        : u"A complete local copy would use excessive memory. The full "
                          u"dataset remains available to backend queries; use Load more "
                          u"to refine the representative sample."_s);
    }
    if (this->btnLoadMore) {
        this->btnLoadMore->setVisible(hasMore);
        this->btnLoadMore->setEnabled(true);
        this->btnLoadMore->setText(QStringLiteral("Load more (%1 remaining)")
                                           .arg(this->m_totalCount - this->m_currentOffset));
    }
}

bool vtkWindowCatalogue3D::canLoadAllLocally() const
{
    return visivo::pointtable::fitsLocally(std::max<qint64>(0, this->rowsToShow()),
                                           std::max<qint64>(1, this->schema.headers.size()));
}

void vtkWindowCatalogue3D::refreshViewerChrome()
{
    // The title counts what is loaded too, and follows a filter or a page.
    this->updateWindowTitle();
    const int count = static_cast<int>(this->entries.size());
    if (this->m_kindTag)
        this->m_kindTag->setText(this->m_pointTable
                                         ? u"%1 · %L2 rows"_s.arg(this->particleTag())
                                                   .arg(this->m_tableRows)
                                         : u"CAT · %1 sources"_s.arg(count));
    // The Inspector counts the same sources as the command bar, and names the
    // session the window is actually talking to — which changes when an expired
    // one is recovered.
    if (this->m_propSources)
        InspectorPanel::applyValueStyle(this->m_propSources, QString::number(count));
    if (this->m_propSession)
        InspectorPanel::applyValueStyle(this->m_propSession, this->remoteSessionId);
    if (this->m_workspaceChrome)
        this->m_workspaceChrome->setSessionId(this->remoteSessionId);
    this->refreshPlacementStatus();

    if (!this->m_cosmologyStatus)
        return;
    // What the line must not do is claim a cosmology that had no part in the
    // positions. A Cartesian catalogue carries its own X/Y/Z; the redshift-space
    // mode uses cz/H₀ with the model's H₀ only; and a catalogue with its own
    // distance column uses THAT in preference to any conversion, which is why
    // the column is named rather than implied.
    if (this->schema.isCartesian()) {
        this->m_cosmologyStatus->setText(
                u"Positions are the catalogue's own X/Y/Z — no redshift conversion."_s);
        return;
    }
    // The wording follows entryDistance()'s own order of precedence:
    // redshift-space (with a usable z) → the catalogue's distance column → the
    // selected model's distance for the redshift → no distance (not placed).
    // Saying anything simpler would be saying something false for some rows.
    const QString distanceField = Catalogue3DParser::detail::detectedDistanceField(this->schema);
    if (distanceField.isEmpty()
        && Catalogue3DParser::detail::detectedRedshiftField(this->schema).isEmpty()) {
        // Positions only: the celestial sphere, which no model or mode changes.
        this->m_cosmologyStatus->setText(
                u"No redshift or distance column · %1 sources on the celestial sphere · the "
                u"model and the distance mode are not used"_s.arg(count));
        return;
    }
    // The model the rows were PLACED with, not the one the selector shows: while
    // a request is out the two differ, and the line describes the scene.
    const QString model =
            this->m_appliedCosmologyModel.isEmpty() ? u"Planck18"_s : this->m_appliedCosmologyModel;
    const QString modelName = model == visivo::cosmology::customName()
            ? visivo::cosmology::describe(this->m_appliedCustomCosmology)
            : model;
    if (this->schema.distanceMode == CatalogueDistanceMode::RedshiftSpace) {
        this->m_cosmologyStatus->setText(
                u"Redshift-space cz/H₀ · H₀ = %1 (%2) · %3 sources · a source without a "
                u"usable redshift keeps its catalogue distance"_s
                        .arg(this->schema.hubbleH0, 0, 'f', 2)
                        .arg(modelName)
                        .arg(count));
        return;
    }
    const bool backendComputed = model != u"Planck18"_s;
    const QString source = backendComputed ? modelName : u"Planck18 (local)"_s;
    QString line = u"%1 · %2 sources"_s.arg(source).arg(count);
    // A measured distance wins under every model (issue #265): the model only
    // places the sources that have a redshift alone.
    if (!distanceField.isEmpty())
        line += u" · \"%1\" is used where a source has one"_s.arg(distanceField);
    this->m_cosmologyStatus->setText(line);
}

void vtkWindowCatalogue3D::refreshPlacementStatus()
{
    // A VBT and a Cartesian catalogue are placed by their own columns.
    const bool sky = !this->m_pointTable && !this->schema.isCartesian();
    const auto counts = CataloguePlacement::count(this->entries, this->unplacedEntries, this->schema);
    if (this->m_placementStatus) {
        this->m_placementStatus->setVisible(sky);
        this->m_placementStatus->setText(sky ? CataloguePlacement::statusText(counts) : QString());
    }
    const bool any = sky && counts.unplaced > 0;
    // The list is Tools > Unplaced Sources: its count and its enabled state are
    // the tool gate's.
    this->m_unplacedCount = any ? counts.unplaced : 0;
    this->refreshToolStates();
    // An open table follows a filter or another page: closed when there is
    // nothing left to list, rebuilt when the rows changed.
    if (this->m_unplacedDialog) {
        if (!any)
            this->m_unplacedDialog->close();
        else if (this->unplacedRowKey() != this->m_unplacedDialogKey)
            this->showUnplacedSources();
    }
}

std::vector<qint64> vtkWindowCatalogue3D::unplacedRowKey() const
{
    // Which rows the table lists (their rows in the file, else their ids).
    std::vector<qint64> key;
    key.reserve(this->unplacedEntries.size());
    for (const auto &e : this->unplacedEntries)
        key.push_back(e.sourceRow >= 0 ? e.sourceRow : -1 - e.id);
    return key;
}

void vtkWindowCatalogue3D::showUnplacedSources()
{
    QPoint where;
    if (this->m_unplacedDialog) {
        where = this->m_unplacedDialog->pos();   // a rebuilt table stays where it was
        this->m_unplacedDialog->close();         // rebuilt on the rows loaded now
    }
    this->m_unplacedDialogKey = this->unplacedRowKey();
    const auto rows = CataloguePlacement::unplacedRows(this->unplacedEntries, this->schema);
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::NonModal);
    dlg->setWindowTitle(u"Unplaced Sources"_s);
    auto *layout = new QVBoxLayout(dlg);
    auto *intro = new QLabel(
            u"%L1 sources have no distance and are left out of the 3-D scene: no usable "
            u"distance value, and a redshift that is ≤ 0, zero (not measured) or missing. A default "
            u"distance would invent a position."_s.arg(rows.size()),
            dlg);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *table = new QTableWidget(static_cast<int>(rows.size()), 5, dlg);
    table->setHorizontalHeaderLabels(
            { u"Name"_s, u"RA"_s, u"Dec"_s, u"cz [km/s]"_s, u"Reason"_s });
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->verticalHeader()->setVisible(false);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto &r = rows[static_cast<std::size_t>(i)];
        auto number = [](double v, int decimals) {
            auto *item = new QTableWidgetItem;
            if (std::isfinite(v))
                item->setData(Qt::DisplayRole, QString::number(v, 'f', decimals));
            else
                item->setText(u"—"_s);
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            return item;
        };
        table->setItem(i, 0, new QTableWidgetItem(r.name));
        table->setItem(i, 1, number(r.raDeg, 5));
        table->setItem(i, 2, number(r.decDeg, 5));
        table->setItem(i, 3, number(r.czKms, 0));
        table->setItem(i, 4, new QTableWidgetItem(r.reason));
    }
    table->resizeColumnsToContents();
    table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(table, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dlg);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::close);
    layout->addWidget(buttons);
    dlg->resize(620, 420);
    if (!where.isNull())
        dlg->move(where);
    this->m_unplacedDialog = dlg;
    dlg->show();
}

void vtkWindowCatalogue3D::showCatalogueFieldsDialog()
{
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::NonModal);
    dlg->setWindowTitle(u"Catalogue Fields - %1"_s.arg(this->shownName()));
    dlg->resize(560, 460);

    auto *layout = new QVBoxLayout(dlg);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);

    auto *header = new QLabel(u"Catalogue Fields"_s, dlg);
    header->setStyleSheet(VisivoTheme::sidebarHeaderStyleSheet());
    layout->addWidget(header);

    // Which column is which coordinate is the thing that decides where every
    // source is drawn, so it is stated first and by name — a catalogue whose
    // l/b were read as RA/Dec looks perfectly plausible and is 90° wrong.
    const auto coordinateLine = [this]() -> QString {
        if (!this->schema.raFieldName.isEmpty() || !this->schema.decFieldName.isEmpty())
            return u"Sky: %1 / %2"_s.arg(this->schema.raFieldName, this->schema.decFieldName);
        if (this->schema.isGalactic())
            return u"Galactic: %1 / %2"_s.arg(this->schema.glonFieldName,
                                              this->schema.glatFieldName);
        if (!this->schema.xFieldName.isEmpty())
            return u"Cartesian: %1 / %2 / %3"_s.arg(this->schema.xFieldName,
                                                    this->schema.yFieldName,
                                                    this->schema.zFieldName);
        return u"No coordinate columns were recognised."_s;
    };

    auto *summary = new QLabel(
            u"%1\n%2 sources · %3 columns"_s.arg(coordinateLine())
                    .arg(this->entries.size())
                    .arg(this->schema.fields.size()),
            dlg);
    summary->setStyleSheet(VisivoTheme::infoValueStyleSheet());
    layout->addWidget(summary);

    auto *table = new QTableWidget(static_cast<int>(this->schema.fields.size()), 2, dlg);
    table->setHorizontalHeaderLabels({ u"Column"_s, u"Type"_s });
    table->verticalHeader()->setVisible(false);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 320);
    for (int row = 0; row < static_cast<int>(this->schema.fields.size()); ++row) {
        table->setItem(row, 0, new QTableWidgetItem(this->schema.fields[row].name));
        table->setItem(row, 1, new QTableWidgetItem(this->schema.fields[row].type));
    }
    layout->addWidget(table, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dlg);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    layout->addWidget(buttons);
    dlg->show();
}
