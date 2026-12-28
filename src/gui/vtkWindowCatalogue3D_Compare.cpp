#include "vtkWindowCatalogue3D.h"

#include "CatalogueSelectionKey.h"
#include "CatalogueSelectionState.h"
#include "PaneLayoutModel.h"
#include "ParticlePaneState.h"
#include "LinkedWindowRegistry.h"
#include "RaytraceSettingsPanel.h"
#include "RaytraceViewport.h"
#include "RemotePointView.h"
#include "SnapshotTimelineSteps.h"
#include "WindowSwap.h"
#include "WorkspaceChrome.h"
#include "app/DatasetName.h"
#include "app/PaneDebug.h"
#include "theme/DockWidgets.h"
#include "ui_vtkWindowCatalogue3D.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDateTime>
#include <QDockWidget>   // WorkspaceChrome.h holds a QPointer to one
#include <QGuiApplication>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QStatusBar>
#include <QTimer>
#include <QUuid>
#include <QtConcurrent>

#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCommand.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

using namespace Qt::StringLiterals;

namespace {

LinkedWindowRegistry<vtkWindowCatalogue3D> &comparisonWindows()
{
    static LinkedWindowRegistry<vtkWindowCatalogue3D> windows;
    return windows;
}

} // namespace

void vtkWindowCatalogue3D::openQuantityComparison()
{
    // From a pane's own controls: the window whose grid it sits in adds the pane.
    if (this->m_paneHost) {
        this->m_paneHost->openQuantityComparison();
        return;
    }
    if (!this->m_pointTable || this->remoteDatasetId.isEmpty())
        return;
    if (this->filterBusy || this->m_sceneBuilding) {
        this->statusBar()->showMessage(
                u"Wait for the current particle load to finish before opening a comparison."_s,
                6000);
        return;
    }
    if (this->m_paneGrid) {
        std::array<bool, visivo::panes::kSlots> taken{};
        for (int i = 0; i < visivo::panes::kSlots; ++i)
            taken[i] = this->m_paneWindows[i] != nullptr;
        if (visivo::panes::slotForNewPane(this->m_paneCount, this->paneStacked(), taken) < 0) {
            const bool hidden = this->m_paneCount < visivo::panes::kSlots;
            this->statusBar()->showMessage(
                    hidden ? u"Four quantities are already open, some hidden by the layout: choose "
                             u"four panes to see them, or close one (its header menu)."_s
                           : u"The layout holds four panes. Close one (its header menu) or pop one "
                             u"out first."_s,
                    8000);
            return;
        }
    }
    // The new pane is made from what the user is looking at: the active pane. Its rows and
    // geometry are what the new pane takes, so it has to be settled itself, not only the host.
    vtkWindowCatalogue3D *source = this->activePaneWindow();
    if (source != this
        && (source->filterBusy || source->m_sceneBuilding || source->m_loadingMore)) {
        this->statusBar()->showMessage(
                u"Wait for the active pane to finish loading before opening a comparison."_s,
                6000);
        return;
    }

    // The first comparison makes the group and links this window to it. Later ones only
    // add a pane: a host pane the user unlinked stays unlinked, with its own camera and
    // filters (#615).
    if (this->m_comparisonGroup.isEmpty()) {
        this->m_comparisonGroup = QUuid::createUuid().toString(QUuid::WithoutBraces);
        this->m_comparisonLinked = true;
        this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());
        this->updateWindowTitle();
    }
    if (source->m_comparisonGroup.isEmpty())
        source->m_comparisonGroup = this->m_comparisonGroup;

    visivo::panedebug::Phase whole(u"window"_s, u"add pane, openQuantityComparison"_s);
    visivo::panedebug::Laps laps(u"window"_s);
    auto *peer = new vtkWindowCatalogue3D(
            this->filepath, this->backendUrl, this->backendToken, this->m_cataloguePaths,
            this->m_label, this->parentWidget(), source);
    peer->setAttribute(Qt::WA_DeleteOnClose);
    laps.lap(u"add pane: new window (constructor)"_s);

    // Prefer the three quantities proposed for the MVP, then other physical
    // scalars. Repeating the action therefore opens density, temperature and
    // entropy when they exist instead of producing several rho views.
    QSet<QString> used;
    const auto group = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : group) {
        if (window && window != peer && window->m_comparisonGroup == this->m_comparisonGroup
            && window->comboMapColor)
            used.insert(window->comboMapColor->currentData().toString());
    }
    QList<visivo::particlepanes::QuantityChoice> choices;
    for (int i = 0; i < peer->comboMapColor->count(); ++i) {
        const QString key = peer->comboMapColor->itemData(i).toString();
        choices.append({ key, key.startsWith(u"raw:"_s)
                                  ? peer->rawHeaders.value(key.mid(4).toInt())
                                  : QString() });
    }
    const int quantity = visivo::particlepanes::nextQuantity(
            choices, used,
            { peer->schema.xFieldName, peer->schema.yFieldName, peer->schema.zFieldName,
              u"vx"_s, u"vy"_s, u"vz"_s });
    if (quantity >= 0)
        peer->comboMapColor->setCurrentIndex(quantity);
    if (this->m_comparisonRepresentationLinked)
        peer->applyComparisonRepresentation(source->comparisonRepresentation());

    // The new view's camera and selection are the group's: it opens on precisely the
    // same region rather than asking the user to align it by hand. (The constructor
    // builds the scene before it can join the group.)
    if (!source->rayCamera().isEmpty())
        peer->applyComparisonRaytraceCamera(source->rayCamera());
    else
        peer->applyComparisonCamera(source->comparisonCameraPose());
    laps.lap(u"add pane: quantity, representation, camera"_s);

    // A pane in this window, not another window: its view goes into the grid and the
    // window itself stays (hidden) as the owner of the pane's controls and link state.
    this->ensurePaneGrid();
    const bool placed = this->addPaneWindow(peer);
    laps.lap(u"add pane: place in the grid"_s);
    if (!placed) {
        // No grid to put it in: a window of its own, linked as it always was.
        peer->setWindowFlag(Qt::Window, true);
        peer->resize(this->size());
        peer->move(this->pos() + QPoint(36, 36));
        peer->show();
        peer->raise();
    }

    // The count and quantity are persistent in every member of the group. This
    // is deliberately stronger than the transient status-bar message below.
    const auto updatedGroup = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : updatedGroup) {
        if (window && window->m_comparisonGroup == this->m_comparisonGroup)
            window->updateComparisonUi();
    }
    if (source->selectedIndex >= 0)
        source->broadcastComparisonSelection(source->selectedIndex);
    laps.lap(u"add pane: link UI refresh"_s);

    this->statusBar()->showMessage(
            placed ? u"Pane added: camera and source selection are linked; colour, range and "
                     u"scale remain independent. The header menu closes, pops out or unlinks it."_s
                   : u"Comparison opened: camera and source selection are linked; colour, range "
                     u"and scale remain independent."_s,
            8000);
}

void vtkWindowCatalogue3D::setupComparisonLink(vtkWindowCatalogue3D *source)
{
    comparisonWindows().add(this);
    if (source) {
        this->m_comparisonGroup = source->m_comparisonGroup;
        this->m_comparisonLinked = true;
        this->m_comparisonRepresentationLinked = source->m_comparisonRepresentationLinked;
    }
    this->updateComparisonUi();

    vtkNew<vtkCallbackCommand> callback;
    callback->SetClientData(this);
    callback->SetCallback([](vtkObject *, unsigned long, void *data, void *) {
        static_cast<vtkWindowCatalogue3D *>(data)->onComparisonCameraFrame();
    });
    this->m_comparisonCameraObserverTag =
            this->renderWindow->AddObserver(vtkCommand::EndEvent, callback);
    this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());

    QObject::connect(this, &vtkWindowCatalogue3D::sourceSelectionChanged, this,
                     &vtkWindowCatalogue3D::broadcastComparisonSelection);
    if (this->comboGeometry)
        QObject::connect(this->comboGeometry, &QComboBox::currentIndexChanged, this,
                         [this]() { this->broadcastComparisonRepresentation(); });
    if (ui->sliderScale)
        QObject::connect(ui->sliderScale, &QSlider::valueChanged, this,
                         [this]() { this->broadcastComparisonRepresentation(); });
    if (this->comboRenderBudget)
        QObject::connect(this->comboRenderBudget, &QComboBox::currentIndexChanged, this,
                         [this]() { this->broadcastComparisonRepresentation(); });
    if (this->m_rtLightCheck)
        QObject::connect(this->m_rtLightCheck, &QCheckBox::toggled, this,
                         [this]() { this->broadcastComparisonRepresentation(); });
}

void vtkWindowCatalogue3D::teardownComparisonLink()
{
    const QString group = this->m_comparisonGroup;
    if (this->m_comparisonCameraObserverTag && this->renderWindow) {
        this->renderWindow->RemoveObserver(this->m_comparisonCameraObserverTag);
        this->m_comparisonCameraObserverTag = 0;
    }
    comparisonWindows().remove(this);
    if (!group.isEmpty()) {
        const auto remaining = comparisonWindows().snapshot();
        int groupSize = 0;
        vtkWindowCatalogue3D *last = nullptr;
        for (const QPointer<vtkWindowCatalogue3D> &window : remaining) {
            if (window && window->m_comparisonGroup == group) {
                ++groupSize;
                last = window;
            }
        }
        // A comparison needs at least two views. Do not leave the last window
        // claiming to be linked to a peer that no longer exists.
        if (groupSize == 1 && last) {
            last->m_comparisonGroup.clear();
            last->m_comparisonLinked = false;
        }
        for (const QPointer<vtkWindowCatalogue3D> &window : remaining) {
            if (window && (window->m_comparisonGroup == group || window == last))
                window->updateComparisonUi();
        }
    }
}

void vtkWindowCatalogue3D::refreshComparisonGroupUi()
{
    if (this->m_comparisonGroup.isEmpty())
        return;
    const auto windows = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
        if (window && window->m_comparisonGroup == this->m_comparisonGroup)
            window->updateComparisonUi();
    }
}

void vtkWindowCatalogue3D::updateComparisonUi()
{
    const bool inGroup = !this->m_comparisonGroup.isEmpty();
    const bool linked = this->m_comparisonLinked && inGroup;
    if (this->m_comparisonCard)
        this->m_comparisonCard->setVisible(inGroup);
    // Panes show the state in their headers and in the toolbar above the grid.
    if (vtkWindowCatalogue3D *host = this->paneHostOrSelf())
        host->refreshPaneHeaders();
    if (!inGroup) {
        this->updateWindowTitle();
        return;
    }

    // The views the layout shows: a 4 -> 2 switch keeps the other two panes, hidden, so the
    // count is of the panes on screen and the hidden ones are said apart (#738).
    int views = 0, hidden = 0;
    const auto windows = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
        if (!window || window->m_comparisonGroup != this->m_comparisonGroup)
            continue;
        // The host's own view can sit in a hidden slot too (a peer kept when shrinking to one).
        const vtkWindowCatalogue3D *host = window->paneHostOrSelf();
        if (!host->paneShown(window))
            ++hidden;
        else
            ++views;
    }
    const QString quantity = this->comboMapColor
            ? this->comboMapColor->currentText()
            : u"Not selected"_s;
    if (this->m_comparisonSummary) {
        this->m_comparisonSummary->setText(
                u"<b>%1</b><br>"
                 "Quantity in this view: <b>%2</b><br>"
                 "<small>Linked: camera and selection%3<br>"
                 "Independent: quantity, colormap, colour range and stretch</small>"_s
                        .arg(visivo::panes::comparisonHeadline(linked, views, hidden))
                        .arg(quantity.toHtmlEscaped())
                        .arg(this->m_comparisonRepresentationLinked
                                     ? u", representation"_s
                                     : u"; rendering is autonomous"_s)
                + (linked && this->drawnOnBackend()
                           // The backend turns this view: its moves are not
                           // seen here, so they cannot be sent (issue #446).
                           ? u"<br><small><b>Drawn on the backend:</b> this view follows the "
                              "group's camera, but turning it here does not move the "
                              "others. Use View ▸ Rendering ▸ Local to lead the group."
                              "</small>"_s
                           : QString()));
    }
    this->updateWindowTitle();
}

vtkWindowCatalogue3D::ComparisonRepresentation
vtkWindowCatalogue3D::comparisonRepresentation() const
{
    ComparisonRepresentation state;
    if (this->comboGeometry)
        state.geometry = this->comboGeometry->currentText();
    if (ui->sliderScale)
        state.sizeSlider = ui->sliderScale->value();
    if (this->comboRenderBudget)
        state.renderBudget = this->comboRenderBudget->currentData().toInt();
    state.raytraced = this->m_rtLightCheck && this->m_rtLightCheck->isChecked();
    if (state.raytraced && this->m_rtPanel) {
        state.projectedMap = this->m_rtPanel->projected();
        state.mapDepth = this->m_rtPanel->depth();
        state.mapKernel = this->m_rtPanel->kernel();
    }
    state.splatWidth = QString::fromLatin1(ParticleSplatDefaults::splatWidthKey(this->m_splatWidth));
    if (this->m_splatNeighbours)
        state.splatNeighbours = this->m_splatNeighbours->value();
    if (this->m_splatPeriodic)
        state.splatPeriodic = this->m_splatPeriodic->isChecked();
    return state;
}

void vtkWindowCatalogue3D::applyComparisonRepresentation(
        const ComparisonRepresentation &state)
{
    const QScopedValueRollback<bool> applying(this->m_applyingComparisonUpdate, true);
    if (this->comboGeometry && !state.geometry.isEmpty()) {
        const int item = this->comboGeometry->findText(state.geometry);
        if (item >= 0)
            this->comboGeometry->setCurrentIndex(item);
    }
    if (ui->sliderScale)
        ui->sliderScale->setValue(state.sizeSlider);
    if (this->comboRenderBudget) {
        const int item = this->comboRenderBudget->findData(state.renderBudget);
        if (item >= 0)
            this->comboRenderBudget->setCurrentIndex(item);
    }
    if (this->m_rtLightCheck)
        this->m_rtLightCheck->setChecked(state.raytraced);
    // A projected map and its depth are the group's (#393), the map first: the hue stays the
    // pane's own.
    if (state.raytraced && this->m_rtPanel) {
        this->m_rtPanel->setProjected(state.projectedMap);
        if (state.projectedMap) {
            this->m_rtPanel->setDepth(state.mapDepth);
            this->m_rtPanel->setKernel(state.mapKernel);
        }
    }
    // The splats' width: N and the periodic box first, so the choice asks the
    // backend once with them. A pane whose table cannot have it (no HSML, not
    // open on the backend) stays uniform: updateSplatWidthControls decides.
    if (this->m_splatNeighbours) {
        const QSignalBlocker block(this->m_splatNeighbours);
        this->m_splatNeighbours->setValue(state.splatNeighbours);
    }
    if (this->m_splatPeriodic) {
        const QSignalBlocker block(this->m_splatPeriodic);
        this->m_splatPeriodic->setChecked(state.splatPeriodic);
    }
    const ParticleSplatDefaults::SplatWidth width =
            ParticleSplatDefaults::splatWidthFromKey(state.splatWidth.toStdString());
    this->setSplatWidth(width);
    this->updateSplatWidthControls();
    // The group's choice is taken as it is sent. A pane that cannot give it
    // (its table is not open on the backend, or has no smoothing length) is
    // drawn uniform; say so, as the choice would otherwise vanish silently.
    if (width != ParticleSplatDefaults::SplatWidth::Uniform && this->m_splatWidth != width
        && this->geometryMode == GeometryMode::Gaussian)
        this->statusBar()->showMessage(
                u"Splat width: this pane draws uniform splats for now. The linked width needs "
                u"its table open on the backend (and a smoothing length for that choice)."_s,
                8000);
}

void vtkWindowCatalogue3D::broadcastComparisonRepresentation()
{
    const auto flags = [](const vtkWindowCatalogue3D *window) {
        return SnapshotTimelineSteps::LinkFlags{ !window->m_comparisonGroup.isEmpty(),
                                                 window->m_comparisonLinked,
                                                 window->m_comparisonRepresentationLinked,
                                                 window->m_applyingComparisonUpdate };
    };
    if (!SnapshotTimelineSteps::representationSends(flags(this)))
        return;
    const ComparisonRepresentation state = this->comparisonRepresentation();
    const auto windows = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
        if (window && window != this && window->m_comparisonGroup == this->m_comparisonGroup
            && SnapshotTimelineSteps::representationReceives(flags(window)))
            window->applyComparisonRepresentation(state);
    }
}

void vtkWindowCatalogue3D::setComparisonLinked(bool linked, vtkWindowCatalogue3D *preferred)
{
    if (this->m_comparisonGroup.isEmpty())
        return;
    if (!linked) {
        this->m_comparisonLinked = false;
        this->m_comparisonCameraTracker.refit(this->comparisonCameraPose());
        this->updateComparisonUi();
        this->statusBar()->showMessage(
                u"View unlinked: camera, selection and representation are now autonomous."_s,
                6000);
        return;
    }

    vtkWindowCatalogue3D *reference = nullptr;
    const auto windows = comparisonWindows().snapshot();
    // A reference the caller chose (several panes rejoining at once must agree on one).
    if (preferred && preferred != this && preferred->m_comparisonLinked
        && preferred->m_comparisonGroup == this->m_comparisonGroup)
        reference = preferred;
    for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
        if (reference)
            break;
        if (window && window != this && window->m_comparisonGroup == this->m_comparisonGroup
            && window->m_comparisonLinked) {
            reference = window;
            break;
        }
    }
    // If every member was unlinked, the first peer becomes the reference so a
    // single click reconnects the comparison instead of waiting for two clicks.
    if (!reference) {
        for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
            if (window && window != this
                && window->m_comparisonGroup == this->m_comparisonGroup) {
                reference = window;
                reference->m_comparisonLinked = true;
                reference->updateComparisonUi();
                break;
            }
        }
    }
    this->m_comparisonLinked = true;
    if (reference) {
        if (this->m_comparisonRepresentationLinked)
            this->applyComparisonRepresentation(reference->comparisonRepresentation());
        if (!reference->rayCamera().isEmpty())
            this->applyComparisonRaytraceCamera(reference->rayCamera());
        else
            this->applyComparisonCamera(reference->comparisonCameraPose());
        // The group's filters too: a pane that was out of step takes the rows the others show.
        if (reference->paneHostOrSelf() == this->paneHostOrSelf()
            && (this->m_paneHost || this->m_paneGrid)
            && !visivo::selection::sameFilters(this->m_appliedFilters.settled(),
                                               reference->m_appliedFilters.settled()))
        {
            // Relinking follows the group whatever this pane asked before.
            this->m_filterRevision = 0;
            this->adoptFilteredRows(reference, reference->m_rowsRevision);
        }
        const CatalogueSelection::Key selected = CatalogueSelection::keyOf(
                reference->entries, reference->schema, reference->selectedIndex);
        const int index = CatalogueSelection::indexOf(this->entries, this->schema, selected);
        const QScopedValueRollback<bool> applying(this->m_applyingComparisonUpdate, true);
        // The group's selection, not the user's: not sent over SAMP again.
        const QScopedValueRollback<bool> samp(this->m_applyingSampSelection, true);
        this->setSelectedSource(index);
    }
    this->m_comparisonCameraTracker.adopt(this->comparisonCameraPose());
    this->updateComparisonUi();
    this->statusBar()->showMessage(
            this->m_comparisonRepresentationLinked
                    ? u"View linked: camera, selection and representation synchronized. "
                       "Quantity and colour mapping remain independent."_s
                    : u"View linked: camera and selection synchronized; rendering remains autonomous."_s,
            8000);
}

void vtkWindowCatalogue3D::setComparisonRepresentationLinked(bool linked)
{
    this->m_comparisonRepresentationLinked = linked;
    if (linked && this->m_comparisonLinked && !this->m_comparisonGroup.isEmpty()) {
        const auto windows = comparisonWindows().snapshot();
        for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
            if (window && window != this && window->m_comparisonLinked
                && window->m_comparisonRepresentationLinked
                && window->m_comparisonGroup == this->m_comparisonGroup) {
                this->applyComparisonRepresentation(window->comparisonRepresentation());
                break;
            }
        }
    }
    this->updateComparisonUi();
    this->statusBar()->showMessage(
            linked
                    ? u"Rendering matched: shape, size, budget and ray-traced light follow the group."_s
                    : u"Rendering autonomous: camera and selection remain linked."_s,
            7000);
}

void vtkWindowCatalogue3D::setupSnapshotTimeline(vtkWindowCatalogue3D *source)
{
    // A catalogue opened from several files is pieces of one output, which a
    // step would have read as a run's outputs.
    if (!this->m_pointTable || this->m_particlesByRule || this->remoteDatasetId.isEmpty()
        || !SnapshotTimelineSteps::timelineApplies(this->m_cataloguePaths.size()))
        return;
    if (source) {
        this->m_snapshotSeries = source->m_snapshotSeries;
        this->updateSnapshotTimelineUi();
        return;
    }
    // A step's window is handed the series it steps along: listing (and
    // reading every output's header) again per step is not needed.
    if (this->m_openedByStep)
        return;

    this->requestSnapshotSeries();
}

namespace {
/// When the series of a group of linked views (or of a window on its own) was
/// last asked about, so that one look is made per interval whichever window asks.
QHash<QString, qint64> &lastSeriesLookMs()
{
    static QHash<QString, qint64> last;
    return last;
}
}   // namespace

void vtkWindowCatalogue3D::requestSnapshotSeries()
{
    lastSeriesLookMs().insert(
            this->m_comparisonGroup.isEmpty()
                    ? QString::number(reinterpret_cast<quintptr>(this)) : this->m_comparisonGroup,
            QDateTime::currentMSecsSinceEpoch());
    if (!this->m_seriesWatcherConnected) {
        this->m_seriesWatcherConnected = true;
        QObject::connect(&this->m_snapshotSeriesWatcher,
                         &QFutureWatcher<BackendPointSeriesResult>::finished, this, [this]() {
            const BackendPointSeriesResult result = this->m_snapshotSeriesWatcher.result();
            const auto windows = comparisonWindows().snapshot();
            for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
                if (!window)
                    continue;
                if (window == this
                    || (!this->m_comparisonGroup.isEmpty()
                        && window->m_comparisonGroup == this->m_comparisonGroup)) {
                    // A failed reply (the window opened by a step asks again)
                    // never hides a timeline that works, in the middle of Play.
                    if (!SnapshotTimelineSteps::acceptsSeriesReply(window->m_snapshotSeries.valid,
                                                                   result.valid))
                        continue;
                    // Asked before a step: the windows the step opened hold
                    // another output, and the reply's position is not theirs.
                    if (result.valid && window->m_snapshotSeries.valid
                        && (window->m_snapshotSwitching
                            || !SnapshotTimelineSteps::replyIsForOpenOutput(
                                    window->m_snapshotSeries.paths,
                                    window->m_snapshotSeries.index, result.paths, result.index)))
                        continue;
                    BackendPointSeriesResult merged = result;
                    // The time on this computer, not the backend's clock.
                    if (merged.valid && !merged.states.isEmpty())
                        merged.polledAt =
                                static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
                    if (merged.valid && window->m_snapshotSeries.valid) {
                        merged.openFailures = SnapshotTimelineSteps::keptOpenFailures(
                                window->m_snapshotSeries.openFailures, merged.paths);
                        merged.available = SnapshotTimelineSteps::mergedAvailability(
                                merged.openFailures, merged.paths, merged.available);
                    }
                    window->m_snapshotSeries = merged;
                    window->updateSnapshotTimelineUi();
                }
            }
        });
    }
    // One look at a time: the reply of the one out is what is waited for.
    if (this->m_snapshotSeriesWatcher.isRunning())
        return;
    const QString url = this->backendUrl;
    const QString token = this->backendToken;
    const QString session = this->remoteSessionId;
    const QString dataset = this->remoteDatasetId;
    this->m_snapshotSeriesWatcher.setFuture(QtConcurrent::run(
            [url, token, session, dataset]() {
                BackendClient client(url, token);
                client.setSessionId(session);
                // With the state of the newest outputs: a run still going
                // writes more of them (issue #601).
                return client.requestPointSeries(dataset, true);
            }));
}

QVector<bool> vtkWindowCatalogue3D::timelineAvailability() const
{
    const BackendPointSeriesResult &series = this->m_snapshotSeries;
    return visivo::snapshot::effectiveAvailability(
            series.available, series.states, static_cast<int>(series.paths.size()));
}

void vtkWindowCatalogue3D::ensureSeriesPolling()
{
    if (this->m_seriesPollTimer)
        return;
    // Wakes often and looks when the interval has passed: a change of the
    // interval, or the window coming back to the front, takes effect at once.
    this->m_seriesPollTimer = new QTimer(this);
    this->m_seriesPollTimer->setInterval(5000);
    QObject::connect(this->m_seriesPollTimer, &QTimer::timeout, this,
                     [this]() { this->pollSnapshotSeries(false); });
    this->m_seriesPollTimer->start();
    QObject::connect(qApp, &QGuiApplication::applicationStateChanged, this,
                     [this](Qt::ApplicationState state) {
                         if (state == Qt::ApplicationActive)
                             this->pollSnapshotSeries(false);
                     });
}

void vtkWindowCatalogue3D::pollSnapshotSeries(bool force)
{
    if (!this->m_snapshotSeries.valid || this->remoteDatasetId.isEmpty()
        || this->m_snapshotSwitching)
        return;
    if (!force) {
        // Only while someone can be looking: a hidden or minimised window, or
        // an application in the background, does not keep the backend's file
        // system busy.
        // A pane is hidden as a window and shown by the window that holds its grid.
        const QWidget *shown = this->m_paneHost.data() ? this->m_paneHost.data() : this;
        if (!shown->isVisible() || shown->isMinimized()
            || QGuiApplication::applicationState() != Qt::ApplicationActive)
            return;
        // One look per group of linked views, whichever of its windows asks first.
        const QString key = this->m_comparisonGroup.isEmpty()
                ? QString::number(reinterpret_cast<quintptr>(this)) : this->m_comparisonGroup;
        if (!SnapshotTimelineSteps::pollDue(QDateTime::currentMSecsSinceEpoch(),
                                            lastSeriesLookMs().value(key, -1),
                                            s_snapshotPollSeconds))
            return;
    }
    this->requestSnapshotSeries();
}

void vtkWindowCatalogue3D::updateSnapshotTimelineUi()
{
    const BackendPointSeriesResult &series = this->m_snapshotSeries;
    // Also for an output with no neighbour yet: the run's next one is what
    // the poll is waiting for.
    if (series.valid && SnapshotTimelineSteps::timelineApplies(this->m_cataloguePaths.size()))
        this->ensureSeriesPolling();
    const bool available = SnapshotTimelineSteps::timelineApplies(this->m_cataloguePaths.size())
            && series.valid && series.paths.size() > 1 && series.index >= 0;
    if (this->m_timelineSection)
        this->m_timelineSection->setVisible(available);
    if (!available)
        return;

    const int index = series.index;
    const int count = static_cast<int>(series.paths.size());
    const int number = series.numbers.value(index);
    QString details = u"Output %1 · %2 of %3"_s
            .arg(number).arg(index + 1).arg(series.count);
    const double time = this->m_snapshotMetadata.value(u"time"_s).toDouble(
            std::numeric_limits<double>::quiet_NaN());
    const double redshift = this->m_snapshotMetadata.value(u"redshift"_s).toDouble(
            std::numeric_limits<double>::quiet_NaN());
    if (std::isfinite(time))
        details += u" · time %1"_s.arg(time, 0, 'g', 5);
    if (std::isfinite(redshift) && redshift >= 0.0)
        details += u" · z %1"_s.arg(redshift, 0, 'g', 5);
    const auto skipped = static_cast<int>(series.available.count(false));
    if (skipped > 0) {
        details += u"\n%1 output(s) without this particle type, or that do not open, are "
                   "skipped."_s.arg(skipped);
    }
    details += u"\nChanging output clears source selection; it does not track particles."_s;
    // A run still going (#601): which of the newest outputs are whole.
    const QVector<bool> openable = this->timelineAvailability();
    int unfinished = 0;
    for (const visivo::snapshot::State &state : series.states)
        if (!state.openable())
            ++unfinished;
    if (!series.states.isEmpty()) {
        details += u"\nLooked for new outputs at %1."_s.arg(
                QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(series.polledAt * 1000.0))
                        .toString(u"HH:mm:ss"_s));
    }
    if (this->m_timelineSummary)
        this->m_timelineSummary->setText(details);
    if (this->m_timelineStates) {
        // The newest outputs and their state, visible only when something is
        // not whole: each unfinished one greyed, with the reason in its text
        // (wrapped to the card) and in its tooltip.
        while (QLayoutItem *old = this->m_timelineStates->layout()->takeAt(0)) {
            delete old->widget();
            delete old;
        }
        if (unfinished > 0) {
            for (int k = 0; k < series.states.size(); ++k) {
                const visivo::snapshot::State &state = series.states.at(k);
                if (state.condition == visivo::snapshot::Condition::Unexamined)
                    continue;
                QString line = u"Output %1 · %2"_s.arg(series.numbers.value(k))
                                       .arg(visivo::snapshot::stateLine(state));
                if (k == index)
                    line += u" · open"_s;
                auto *label = new QLabel(line, this->m_timelineStates);
                // A long unbroken word (a file name) must not widen the card.
                // The policy is set first and keeps height-for-width: replacing
                // it after setWordWrap would drop the flag and clip the text.
                QSizePolicy policy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                policy.setHeightForWidth(true);
                label->setSizePolicy(policy);
                label->setWordWrap(true);
                label->setMinimumWidth(0);
                label->setToolTip(visivo::snapshot::stateLine(state));
                label->setEnabled(state.openable());
                this->m_timelineStates->layout()->addWidget(label);
            }
        }
        this->m_timelineStates->setVisible(unfinished > 0);
    }
    if (this->m_timelineNewest) {
        // Offered, never taken: the user is looking at an output.
        const int newest = visivo::snapshot::newestOffer(series.newestComplete, index,
                                                         series.available, series.states);
        this->m_timelineNewest->setVisible(newest >= 0);
        if (newest >= 0) {
            this->m_timelineNewest->setText(
                    u"Go to newest (%1)"_s.arg(visivo::snapshot::outputLabel(
                            series.paths.value(newest), series.numbers.value(newest))));
            this->m_timelineNewest->setEnabled(!this->m_snapshotSwitching);
        }
    }

    if (this->m_timelineSlider) {
        const QSignalBlocker block(this->m_timelineSlider);
        this->m_timelineSlider->setRange(0, count - 1);
        this->m_timelineSlider->setValue(index);
        this->m_timelineSlider->setEnabled(!this->m_snapshotSwitching);
    }
    if (this->m_timelinePrevious)
        this->m_timelinePrevious->setEnabled(
                !this->m_snapshotSwitching
                && SnapshotTimelineSteps::stepTarget(openable, count, index, -1) >= 0);
    if (this->m_timelineNext)
        this->m_timelineNext->setEnabled(
                !this->m_snapshotSwitching
                && SnapshotTimelineSteps::stepTarget(openable, count, index, 1) >= 0);
    if (this->m_timelinePlay) {
        this->m_timelinePlay->setText(this->m_snapshotPlaying ? u"Pause"_s : u"Play"_s);
        this->m_timelinePlay->setEnabled(!this->m_snapshotSwitching);
    }
}

void vtkWindowCatalogue3D::stepSnapshot(int delta)
{
    if (!this->m_snapshotSeries.valid || this->m_snapshotSwitching)
        return;
    const int target = SnapshotTimelineSteps::stepTarget(
            this->timelineAvailability(), static_cast<int>(this->m_snapshotSeries.paths.size()),
            this->m_snapshotSeries.index, delta);
    if (target < 0) {
        if (this->m_snapshotPlaying)
            this->stopSnapshotPlayback();
        return;
    }
    this->switchSnapshotIndex(target);
}

void vtkWindowCatalogue3D::toggleSnapshotPlayback()
{
    const bool playing = !this->m_snapshotPlaying;
    const auto windows = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
        if (!window)
            continue;
        if (window == this
            || (!this->m_comparisonGroup.isEmpty()
                && window->m_comparisonGroup == this->m_comparisonGroup)) {
            window->m_snapshotPlaying = playing;
            if (window->m_timelineTimer)
                window->m_timelineTimer->stop();
            window->updateSnapshotTimelineUi();
        }
    }
    if (playing && this->m_timelineTimer)
        this->m_timelineTimer->start();
}

void vtkWindowCatalogue3D::stopSnapshotPlayback()
{
    if (this->m_snapshotPlaying)
        this->toggleSnapshotPlayback();
}

bool vtkWindowCatalogue3D::linkedWithPeers() const
{
    if (!this->m_comparisonLinked || this->m_comparisonGroup.isEmpty())
        return false;
    // Closed windows leave the registry in closeEvent: the last one left is
    // no longer in a comparison, whatever its flags still say.
    const auto windows = comparisonWindows().snapshot();
    return std::any_of(windows.cbegin(), windows.cend(),
                       [this](const QPointer<vtkWindowCatalogue3D> &window) {
                           return window && window != this
                                   && window->m_comparisonGroup == this->m_comparisonGroup;
                       });
}

QString vtkWindowCatalogue3D::timelineBusyReason() const
{
    const auto windows = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
        if (!window)
            continue;
        if (window != this
            && (this->m_comparisonGroup.isEmpty()
                || window->m_comparisonGroup != this->m_comparisonGroup))
            continue;
        // A window building its scene refuses to close, and would be left
        // behind by the step; the others would lose what they are loading.
        if (window->m_snapshotSwitching)
            return u"the output being opened is ready"_s;
        if (window->m_sceneBuilding)
            return u"the scene is built"_s;
        if (window->m_awaitingHydration)
            return u"the particles' quantities are loaded"_s;
        if (window->filterBusy || window->m_loadingMore)
            return u"the particles are loaded"_s;
    }
    return {};
}

void vtkWindowCatalogue3D::startAttributeHydration()
{
    if (!this->m_awaitingHydration || this->m_hydratingAttributes)
        return;
    if (this->remoteDatasetId.isEmpty() || this->m_openFailedAtMs >= 0) {
        this->m_awaitingHydration = false;
        this->shareHydratedRows(HydrationShare::StopWaiting);
        return;
    }
    // Another query is answering with every column: its answer ends the wait.
    if (this->filterBusy)
        return;
    if (this->m_sceneBuilding) {
        QTimer::singleShot(200, this, [this]() { this->startAttributeHydration(); });
        return;
    }
    // Ordinary asynchronous filtering with no new filters: the fixed RNG
    // returns the same row indices and the watcher atomically replaces the
    // partial rows once all columns have arrived.
    this->m_hydratingAttributes = true;
    this->queryAppliedFilters();
    if (!this->filterBusy) {
        this->m_hydratingAttributes = false;
        this->m_awaitingHydration = false;
        this->shareHydratedRows(HydrationShare::StopWaiting);
        return;
    }
    if (this->filterStatusLabel)
        this->filterStatusLabel->setText(u"Loading particle attributes in background…"_s);
}

void vtkWindowCatalogue3D::shareHydratedRows(HydrationShare how)
{
    if (this->remoteDatasetId.isEmpty())
        return;
    // Comparison views opened before the columns arrived hold the same rows
    // without them: their quantity drew as one flat colour (issue #446).
    const auto windows = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : windows) {
        if (!window || window == this || !window->m_awaitingHydration
            || window->m_hydratingAttributes
            || window->remoteDatasetId != this->remoteDatasetId)
            continue;
        switch (how) {
        case HydrationShare::Rows:
            window->adoptHydratedRows(*this);
            break;
        case HydrationShare::StopWaiting:
            window->m_awaitingHydration = false;
            break;
        case HydrationShare::LoadOwn: {
            QPointer<vtkWindowCatalogue3D> peer = window;
            QTimer::singleShot(0, peer, [peer]() {
                if (peer)
                    peer->startAttributeHydration();
            });
            break;
        }
        }
    }
}

void vtkWindowCatalogue3D::adoptHydratedRows(const vtkWindowCatalogue3D &source)
{
    // Busy with its own query, whose answer brings every column too.
    if (this->filterBusy)
        return;
    // Its rows are not the source's any more (a page loaded or loading
    // here), or cannot be replaced mid-build: it asks for the columns itself.
    const auto rows = [](const vtkWindowCatalogue3D &w) {
        return w.entries.size() + w.unplacedEntries.size();
    };
    if (this->m_sceneBuilding || this->m_loadingMore || rows(*this) != rows(source)) {
        QTimer::singleShot(0, this, [this]() { this->startAttributeHydration(); });
        return;
    }
    this->replaceRowsFrom(source, SnapshotTimelineSteps::Rebuild::SameRows);
    this->updateComparisonUi();
    this->renderWindow->Render();
}

void vtkWindowCatalogue3D::replaceRowsFrom(const vtkWindowCatalogue3D &source,
                                           SnapshotTimelineSteps::Rebuild how)
{
    const CatalogueSelection::Key selected =
            CatalogueSelection::keyOf(this->entries, this->schema, this->selectedIndex);
    this->entries = source.entries;
    this->unplacedEntries = source.unplacedEntries;
    this->m_currentOffset = source.m_currentOffset;
    this->m_sampleStep = source.m_sampleStep;
    this->m_samplePhase = source.m_samplePhase;
    this->m_sampleLimit = source.m_sampleLimit;
    this->m_totalCount = source.m_totalCount;
    this->m_awaitingHydration = false;   // the source's rows have every column
    // Placed in this view's frame and cosmology, not the source's (the shared rows are
    // copied only when this view's placement differs).
    this->applyFrameToEntries();
    this->reapplyCosmologyAfterReload();

    this->renderer->RemoveAllViewProps();
    this->morphologyNames.clear();
    this->morphologyIndexOf.clear();
    this->labelActors.clear();
    this->shellActors.clear();
    this->mappedPositions.reset();
    this->hoveredIndex = -1;
    this->selectedIndex = CatalogueSelection::indexOf(this->entries, this->schema, selected);
    if (!this->entries.empty()) {
        // For the same rows the camera stays where the step or the user put it.
        this->buildScene(how);
        this->buildLabels();
    }
    this->refreshCatalogueTable();
    this->refreshViewerChrome();
    this->refreshSelectionAfterReplacement();
}

QList<QPointer<vtkWindowCatalogue3D>> vtkWindowCatalogue3D::linkedPaneWindows()
{
    // QPointers: a pane that takes rows builds its scene (events are pumped), and another
    // pane of the list may be closed meanwhile.
    QList<QPointer<vtkWindowCatalogue3D>> out;
    vtkWindowCatalogue3D *host = this->paneHostOrSelf();
    if (!host->m_paneGrid)
        return out;
    std::array<visivo::particlepanes::PaneFilterLink, visivo::panes::kSlots> links{};
    for (int i = 0; i < visivo::panes::kSlots; ++i)
        if (const vtkWindowCatalogue3D *w = host->m_paneWindows[i])
            links[i] = { true, w->m_comparisonLinked, w->remoteDatasetId == this->remoteDatasetId };
    for (int slot : visivo::particlepanes::filterTargets(host->paneSlotOf(this), links))
        out << host->m_paneWindows[slot];
    return out;
}

void vtkWindowCatalogue3D::shareFilteredRows()
{
    for (const QPointer<vtkWindowCatalogue3D> &pane : this->linkedPaneWindows())
        if (pane)
            pane->adoptFilteredRows(this, this->m_rowsRevision);
}

quint64 vtkWindowCatalogue3D::nextFilterRevision()
{
    static quint64 revision = 0;
    return ++revision;
}

void vtkWindowCatalogue3D::adoptFilteredRows(vtkWindowCatalogue3D *source, quint64 revision,
                                             int attempt)
{
    constexpr int kRetryMs = 250;
    constexpr int kMaxAttempts = 240;   // a minute: longer than a large scene takes to build
    if (!source || source == this || this->remoteDatasetId != source->remoteDatasetId)
        return;
    // An older filter than the one this pane already follows: obsolete.
    if (revision < this->m_filterRevision)
        return;
    this->m_filterRevision = revision;
    this->m_filterShareSource = source;   // the latest filter wins over one still waiting
    const bool sourceBusy = source->filterBusy || source->m_sceneBuilding || source->m_loadingMore;
    const bool busy = this->filterBusy || this->m_sceneBuilding || this->m_loadingMore;
    if (sourceBusy || busy) {
        // Not skipped: tried again until both are free (a pane that is loading is not
        // left on the old filter without a word).
        if (attempt >= kMaxAttempts) {
            this->statusBar()->showMessage(
                    u"This pane could not follow the filters of the others: apply them again."_s,
                    10000);
            return;
        }
        QTimer::singleShot(kRetryMs, this,
                           [this, src = QPointer<vtkWindowCatalogue3D>(source), revision,
                            attempt]() {
                               if (!src || this->m_filterShareSource != src
                                   || this->m_filterRevision != revision)
                                   return;
                               // Unlinked, closed or moved out of the grid while it waited:
                               // the filters are no longer this pane's to follow.
                               if (!src->linkedPaneWindows().contains(this)) {
                                   this->m_filterShareSource = nullptr;
                                   return;
                               }
                               this->adoptFilteredRows(src, revision, attempt + 1);
                           });
        return;
    }
    this->m_filterShareSource = nullptr;
    // The source moved on to a newer filter of its own: that one is shared when it
    // answers, these rows are not taken now.
    if (source->m_rowsRevision != revision)
        return;
    this->m_rowsRevision = revision;
    const bool sameFilters = visivo::selection::sameFilters(this->m_appliedFilters.settled(),
                                                              source->m_appliedFilters.settled());
    if (sameFilters && this->entries.sharesWith(source->entries))
        return;   // already looking at those rows

    // The filters are the group's: the list shown here is the one the rows came from, not
    // the source's unapplied edits.
    this->activeFilters = source->m_appliedFilters.settled();
    this->syncFilterList();
    this->m_appliedFilters.adopt(source->m_appliedFilters.settled());
    // Its rows are the source's: the geometry built from them is too.
    this->m_geometryDonor = source;
    this->replaceRowsFrom(*source, SnapshotTimelineSteps::Rebuild::NewRows);
    this->pushRemoteState();   // the filters, on the whole table
    if (!sameFilters)
        emit appliedFiltersChanged(this->m_appliedFilters.filters());
    QTimer::singleShot(0, this, [this]() { this->applyRenderMode(this->m_renderMode); });
    const bool hasMore = this->hasMoreRows();
    if (this->btnLoadAll)
        this->btnLoadAll->setVisible(hasMore);
    if (this->btnLoadMore) {
        this->btnLoadMore->setVisible(hasMore);
        this->btnLoadMore->setText(
                u"Load more (%1 remaining)"_s.arg(this->m_totalCount - this->m_currentOffset));
    }
    this->updateComparisonUi();
    this->renderWindow->Render();
}

void vtkWindowCatalogue3D::switchSnapshotIndex(int requested)
{
    if (!this->m_snapshotSeries.valid || this->m_snapshotSwitching)
        return;
    const int count = static_cast<int>(this->m_snapshotSeries.paths.size());
    // The slider can land on an output that cannot be opened: the nearest
    // that can, in the direction it moved.
    const int index = SnapshotTimelineSteps::sliderTarget(
            this->timelineAvailability(), count, this->m_snapshotSeries.index, requested);
    if (index < 0) {
        this->updateSnapshotTimelineUi();
        return;
    }
    const QString busy = this->timelineBusyReason();
    if (!busy.isEmpty()) {
        // Play tries again on its next tick; a click is told why.
        if (!this->m_snapshotPlaying)
            this->statusBar()->showMessage(
                    u"Wait until %1 before changing output."_s.arg(busy), 5000);
        this->updateSnapshotTimelineUi();
        return;
    }

    struct ViewState {
        QPointer<vtkWindowCatalogue3D> old;
        QString colourBy;
        QString colourName;   ///< the column colourBy names, matched by name
        QString colormap;
        int colourScale{ 0 };
        double gamma{ 2.0 };
        // What the representation panel of a comparison already carries between linked views:
        // shape, size, render budget, the ray-traced light, the splats' width (one place).
        ComparisonRepresentation representation;
        QString sizeBy;     ///< the size column, matched by name like the colour
        QString sizeName;
        bool showAxes{ true };
        bool showBox{ true };
        bool showShells{ false };
        visivo::windowswap::Look look;   ///< where the window was, and whether the user was in it
        bool linked{ true };
        bool representationLinked{ true };
        LinkedCameraSync::Pose camera;
        QJsonObject rayCamera;
        QRect windowGeometry;
        // Where its view sat in a pane grid (#604): the slot (-1: in a window of its own),
        // and for the window that held the grid, the layout and the active pane.
        int paneSlot{ -1 };
        bool paneHost{ false };
        int paneCount{ 1 };
        int paneActive{ 0 };
    };
    QList<ViewState> states;
    const auto registered = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &window : registered) {
        if (!window)
            continue;
        const bool same = window == this
                || (!this->m_comparisonGroup.isEmpty()
                    && window->m_comparisonGroup == this->m_comparisonGroup);
        if (!same)
            continue;
        ViewState state;
        state.old = window;
        state.colourBy = window->comboMapColor
                ? window->comboMapColor->currentData().toString() : QString();
        if (state.colourBy.startsWith(u"raw:"_s))
            state.colourName = window->rawHeaders.value(state.colourBy.mid(4).toInt());
        state.colormap = window->comboColormap
                ? window->comboColormap->currentData().toString() : QString();
        state.colourScale = window->comboColorScale
                ? window->comboColorScale->currentIndex() : 0;
        state.gamma = window->spinColorGamma ? window->spinColorGamma->value() : 2.0;
        state.representation = window->comparisonRepresentation();
        state.sizeBy = window->comboMapSize ? window->comboMapSize->currentData().toString()
                                            : QString();
        if (state.sizeBy.startsWith(u"raw:"_s))
            state.sizeName = window->rawHeaders.value(state.sizeBy.mid(4).toInt());
        state.showAxes = !window->chkShowAxes || window->chkShowAxes->isChecked();
        state.showBox = !window->chkShowBoundingBox || window->chkShowBoundingBox->isChecked();
        state.showShells = window->chkShowShells && window->chkShowShells->isChecked();
        state.look = visivo::windowswap::lookOf(window);
        state.linked = window->m_comparisonLinked;
        state.representationLinked = window->m_comparisonRepresentationLinked;
        state.camera = window->comparisonCameraPose();
        state.rayCamera = window->rayCamera();
        state.windowGeometry = window->geometry();
        if (window->m_paneGrid) {
            state.paneHost = true;
            state.paneSlot = window->paneSlotOf(window);
            state.paneCount = window->m_paneCount;
            state.paneActive = window->m_activePane;
        } else if (window->m_paneHost) {
            state.paneSlot = window->m_paneHost->paneSlotOf(window);
        }
        states.append(state);
    }
    if (states.isEmpty())
        return;

    const bool resumePlayback = std::any_of(
            states.cbegin(), states.cend(), [](const ViewState &state) {
                return state.old && state.old->m_snapshotPlaying;
            });
    // Disabling the cards' buttons moves the focus on, and a column scrolls to wherever it
    // lands: each sidebar stays where the user has it (#1141). All are read first, as a
    // pane's card sits in its host's column.
    QList<std::pair<QScrollBar *, int>> sidebars;
    for (const ViewState &state : std::as_const(states))
        if (state.old->m_workspaceChrome)
            if (const QScrollArea *column = state.old->m_workspaceChrome->sessionColumn())
                sidebars.append({ column->verticalScrollBar(), column->verticalScrollBar()->value() });
    for (ViewState &state : states) {
        state.old->m_snapshotSwitching = true;
        state.old->m_snapshotPlaying = false;
        if (state.old->m_timelineTimer)
            state.old->m_timelineTimer->stop();
        state.old->updateSnapshotTimelineUi();
    }
    for (const auto &[bar, place] : std::as_const(sidebars))
        bar->setValue(place);

    const QString targetPath = this->m_snapshotSeries.paths.at(index);
    BackendPointSeriesResult targetSeries = this->m_snapshotSeries;
    targetSeries.index = index;
    const QString particle = this->m_componentMetadata.value(u"name"_s).toString();
    if (!particle.isEmpty())
        visivo::rememberFieldNames({ { particle, targetPath } });
    const Catalogue3DLabel label{ visivo::datasetDisplayName(targetPath), false };

    vtkWindowCatalogue3D *primary = nullptr;
    {
        // One message for the step below, not a modal box per output.
        const QScopedValueRollback<bool> quiet(s_openingStep, true);
        primary = new vtkWindowCatalogue3D(
                targetPath, this->backendUrl, this->backendToken, {}, label,
                this->parentWidget(), nullptr);
    }
    primary->setAttribute(Qt::WA_DeleteOnClose);
    if (!primary->catalogueOpened()) {
        const QString why = primary->m_openError.isEmpty()
                ? u"it could not be opened"_s
                : primary->m_openError;
        // Opened on the backend and then failed to load: not left held there.
        primary->releaseDataset();
        primary->deleteLater();
        // The run began writing it after the series was looked at (#601): that
        // is no output that cannot be opened, and a later look finds it whole.
        const bool beingWritten = visivo::snapshot::isBeingWrittenMessage(why);
        for (ViewState &state : states) {
            if (!state.old)
                continue;
            BackendPointSeriesResult &series = state.old->m_snapshotSeries;
            // Next, Previous and Play step over it from now on.
            if (!beingWritten) {
                if (series.available.size() != series.paths.size())
                    series.available = QVector<bool>(series.paths.size(), true);
                if (index < series.available.size())
                    series.available[index] = false;
                // This window's own finding: later replies do not undo it.
                if (index < series.paths.size()
                    && !series.openFailures.contains(series.paths.at(index)))
                    series.openFailures.append(series.paths.at(index));
            } else if (index < series.states.size()) {
                series.states[index].condition = visivo::snapshot::Condition::BeingWritten;
                series.states[index].reason = QString();
            }
            state.old->m_snapshotSwitching = false;
            state.old->m_snapshotPlaying = false;
            if (state.old->m_timelineTimer)
                state.old->m_timelineTimer->stop();
            state.old->updateSnapshotTimelineUi();
        }
        // Play stops: retrying every tick put up one error box after another.
        this->statusBar()->showMessage(
                beingWritten
                        ? u"Output %1: %2%3"_s.arg(targetSeries.numbers.value(index))
                                  .arg(why)
                                  .arg(resumePlayback ? u" Playback stopped."_s : QString())
                        : u"Output %1 not opened: %2.%3 It is skipped from now on."_s
                                  .arg(targetSeries.numbers.value(index))
                                  .arg(why)
                                  .arg(resumePlayback ? u" Playback stopped."_s : QString()),
                15000);
        return;
    }

    QStringList missingQuantities;
    const auto restore = [&missingQuantities](vtkWindowCatalogue3D *window,
                                              const ViewState &state) {
        if (window->comboMapColor) {
            // By the column's name: another output may list its columns in
            // another order, and an index would show another quantity.
            const QString key = SnapshotTimelineSteps::quantityKey(
                    state.colourBy, state.colourName, window->rawHeaders);
            const int item = key.isEmpty() ? -1 : window->comboMapColor->findData(key);
            if (item >= 0)
                window->comboMapColor->setCurrentIndex(item);
            else if (!state.colourName.isEmpty() && !missingQuantities.contains(state.colourName))
                missingQuantities.append(state.colourName);
        }
        if (window->comboColormap) {
            const int item = window->comboColormap->findData(state.colormap);
            if (item >= 0)
                window->comboColormap->setCurrentIndex(item);
        }
        if (window->comboColorScale)
            window->comboColorScale->setCurrentIndex(state.colourScale);
        if (window->spinColorGamma)
            window->spinColorGamma->setValue(state.gamma);
        if (window->comboMapSize) {
            // By the column's name, as the colour: another output may list them differently.
            const QString key = SnapshotTimelineSteps::quantityKey(
                    state.sizeBy, state.sizeName, window->rawHeaders);
            const int item = key.isEmpty() ? -1 : window->comboMapSize->findData(key);
            if (item >= 0)
                window->comboMapSize->setCurrentIndex(item);
        }
        // FOLLOW-UP (#453): once m_sliderAutomatic exists, save it in ViewState
        // and put it back after the size slider is set, which marks the size as
        // the user's (a later switch to Points would keep the splats' size).
        window->applyComparisonRepresentation(state.representation);
        // The scene's switches: axes, box, redshift shells.
        const auto setCheck = [](QCheckBox *box, bool on) {
            if (box && box->isChecked() != on)
                box->setChecked(on);
        };
        setCheck(window->chkShowAxes, state.showAxes);
        setCheck(window->chkShowBoundingBox, state.showBox);
        setCheck(window->chkShowShells, state.showShells);
        window->setGeometry(state.windowGeometry);
    };
    // Each window takes its own link flags before its controls, under the
    // applying guard: a new window starts with its source's flags, and an
    // unlinked view's restored shape reached the linked ones (issue #446).
    const auto restoreView = [&restore](vtkWindowCatalogue3D *window, const ViewState &state) {
        SnapshotTimelineSteps::restoreWithOwnFlags(
                window->m_comparisonLinked, window->m_comparisonRepresentationLinked,
                window->m_applyingComparisonUpdate, state.linked, state.representationLinked,
                [&]() { restore(window, state); });
    };

    primary->m_snapshotSeries = targetSeries;
    primary->updateSnapshotTimelineUi();
    restoreView(primary, states.first());
    QList<QPointer<vtkWindowCatalogue3D>> replacements{ primary };
    if (states.size() > 1) {
        primary->m_comparisonGroup = QUuid::createUuid().toString(QUuid::WithoutBraces);
        for (int i = 1; i < states.size(); ++i) {
            // Made from the primary: they share its dataset and take its rows'
            // other columns when its background query brings them.
            auto *peer = new vtkWindowCatalogue3D(
                    targetPath, this->backendUrl, this->backendToken, {}, label,
                    states.at(i).old ? states.at(i).old->parentWidget() : this->parentWidget(),
                    primary);
            peer->setAttribute(Qt::WA_DeleteOnClose);
            peer->m_snapshotSeries = targetSeries;
            restoreView(peer, states.at(i));
            replacements.append(peer);
        }
    }
    // Panes stay panes: the replacement of the window that held the grid takes the
    // replacements of its panes into the slots theirs had.
    QList<int> paneSlots;
    int hostIndex = -1;
    for (int i = 0; i < states.size(); ++i) {
        paneSlots.append(states.at(i).paneSlot);
        if (states.at(i).paneHost)
            hostIndex = i;
    }
    QList<bool> shownByGrid(replacements.size(), false);
    QList<bool> dropped(replacements.size(), false);   // closed: the grid had no slot for it
    if (hostIndex >= 0 && hostIndex < replacements.size() && replacements.at(hostIndex)) {
        replacements.at(hostIndex)->rebuildPanesFor(replacements, paneSlots,
                                                    states.at(hostIndex).paneCount,
                                                    states.at(hostIndex).paneActive);
        for (int i = 0; i < replacements.size(); ++i) {
            if (i == hostIndex || states.at(i).paneSlot < 0 || !replacements.at(i))
                continue;
            // Whether the grid really took it, not whether the old window was a pane: a
            // replacement it had no slot for would stay as a hidden window nobody can reach.
            if (replacements.at(hostIndex)->paneSlotOf(replacements.at(i)) >= 0) {
                shownByGrid[i] = true;
            } else {
                replacements.at(i)->m_snapshotSwitching = false;
                replacements.at(i)->close();
                dropped[i] = true;
            }
        }
    }
    QList<bool> revealed(replacements.size(), false);   // shown by the swap, which closes the old
    for (int i = 0; i < replacements.size(); ++i) {
        const QPointer<vtkWindowCatalogue3D> &window = replacements.at(i);
        if (!window || dropped.at(i))
            continue;
        window->m_snapshotSwitching = false;
        const ViewState &state = states.at(i);
        // The camera the view showed: the ray-traced one when it had it (it
        // sets the VTK camera too), so the view is not drawn twice.
        if (!state.rayCamera.isEmpty())
            window->applyComparisonRaytraceCamera(state.rayCamera);
        else
            window->applyComparisonCamera(state.camera);
        window->updateComparisonUi();
        window->updateSnapshotTimelineUi();
        if (shownByGrid.at(i))
            continue;   // a pane: its view is in the host's grid, the window stays hidden
        // The sidebar where the user has it in the window being replaced (#1141).
        if (state.old && state.old->m_workspaceChrome && window->m_workspaceChrome)
            visivo::dock::carryColumnScroll(state.old->m_workspaceChrome->sessionColumn(),
                                            window->m_workspaceChrome->sessionColumn());
        // In the old window's place: its zoomed state, screen, z-order and keyboard; the old
        // window is hidden and closed in the same turn, with no system animation (WindowSwap.h).
        visivo::windowswap::reveal(window, state.old.data(), state.look);
        revealed[i] = true;   // the swap retires the old window itself (later, from full screen)
    }
    QString message = u"Snapshot changed for every linked view. Source selection was cleared; "
                       "no cross-snapshot particle identity was assumed."_s;
    if (!missingQuantities.isEmpty())
        message += u" Not in this output: %1."_s.arg(missingQuantities.join(u", "_s));
    primary->statusBar()->showMessage(message, 10000);

    for (int i = 0; i < states.size(); ++i) {
        // A window the swap showed in place of its old one has it closed by the swap.
        if (states.at(i).old && !(i < revealed.size() && revealed.at(i)))
            states[i].old->close();
    }
    if (resumePlayback
        && SnapshotTimelineSteps::stepTarget(
                   visivo::snapshot::effectiveAvailability(
                           targetSeries.available, targetSeries.states,
                           static_cast<int>(targetSeries.paths.size())),
                   static_cast<int>(targetSeries.paths.size()), index, 1)
                >= 0) {
        primary->m_snapshotPlaying = true;
        primary->updateSnapshotTimelineUi();
        if (primary->m_timelineTimer)
            primary->m_timelineTimer->start();
    }
}

LinkedCameraSync::Pose vtkWindowCatalogue3D::comparisonCameraPose() const
{
    LinkedCameraSync::Pose pose;
    vtkCamera *camera = this->renderer->GetActiveCamera();
    const double *position = camera->GetPosition();
    const double *focal = camera->GetFocalPoint();
    const double *up = camera->GetViewUp();
    for (int i = 0; i < 3; ++i) {
        pose.position[i] = position[i];
        pose.focalPoint[i] = focal[i];
        pose.viewUp[i] = up[i];
    }
    pose.viewAngle = camera->GetViewAngle();
    pose.parallelScale = camera->GetParallelScale();
    return pose;
}

void vtkWindowCatalogue3D::onComparisonCameraFrame()
{
    const LinkedCameraSync::Pose pose = this->comparisonCameraPose();
    if (!this->m_comparisonLinked || this->m_comparisonGroup.isEmpty()) {
        this->m_comparisonCameraTracker.refit(pose);
        return;
    }
    if (!this->m_comparisonCameraTracker.frame(pose, this->m_applyingComparisonUpdate))
        return;

    // Coalesce the burst of EndEvents produced by a drag. The tracker makes
    // this one send carry the latest pose and prevents peer echo.
    QTimer::singleShot(0, this, [this]() {
        if (!this->m_comparisonCameraTracker.takePending() || !this->m_comparisonLinked)
            return;
        const LinkedCameraSync::Pose latest = this->comparisonCameraPose();
        this->m_comparisonCameraTracker.adopt(latest);
        const auto peers = comparisonWindows().snapshot();
        for (const QPointer<vtkWindowCatalogue3D> &peer : peers) {
            if (peer && peer != this && peer->m_comparisonLinked
                && peer->m_comparisonGroup == this->m_comparisonGroup)
                peer->applyComparisonCamera(latest);
        }
    });
}

void vtkWindowCatalogue3D::applyComparisonCamera(const LinkedCameraSync::Pose &pose)
{
    if (!pose.finite())
        return;
    const QScopedValueRollback<bool> applying(this->m_applyingComparisonUpdate, true);
    vtkCamera *camera = this->renderer->GetActiveCamera();
    camera->SetPosition(pose.position.data());
    camera->SetFocalPoint(pose.focalPoint.data());
    camera->SetViewUp(pose.viewUp.data());
    camera->SetViewAngle(pose.viewAngle);
    if (pose.parallelScale > 0.0)
        camera->SetParallelScale(pose.parallelScale);
    this->renderer->ResetCameraClippingRange();
    this->m_comparisonCameraTracker.adopt(pose);
    this->renderWindow->Render();
    // A ray-traced or backend-drawn view shows its own camera, not this one.
    this->followCameraInShownView(this->localCameraJson());
}

void vtkWindowCatalogue3D::broadcastComparisonSelection(int index)
{
    if (!this->m_comparisonLinked || this->m_comparisonGroup.isEmpty()
        || this->m_applyingComparisonUpdate)
        return;
    const CatalogueSelection::Key key =
            CatalogueSelection::keyOf(this->entries, this->schema, index);
    const auto peers = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &peer : peers) {
        if (!peer || peer == this || !peer->m_comparisonLinked
            || peer->m_comparisonGroup != this->m_comparisonGroup)
            continue;
        const int peerIndex = index < 0
                ? -1
                : CatalogueSelection::indexOf(peer->entries, peer->schema, key);
        const QScopedValueRollback<bool> applying(peer->m_applyingComparisonUpdate, true);
        const QScopedValueRollback<bool> samp(peer->m_applyingSampSelection, true);
        peer->setSelectedSource(peerIndex);
    }
}

void vtkWindowCatalogue3D::broadcastComparisonRaytraceCamera(const QJsonObject &camera)
{
    if (!this->m_comparisonLinked || this->m_comparisonGroup.isEmpty()
        || this->m_applyingComparisonUpdate || camera.isEmpty())
        return;
    const auto peers = comparisonWindows().snapshot();
    for (const QPointer<vtkWindowCatalogue3D> &peer : peers) {
        if (peer && peer != this && peer->m_comparisonLinked
            && peer->m_comparisonGroup == this->m_comparisonGroup)
            peer->applyComparisonRaytraceCamera(camera);
    }
}

void vtkWindowCatalogue3D::applyComparisonRaytraceCamera(const QJsonObject &camera)
{
    if (camera.isEmpty())
        return;
    const auto value = [&camera](const QString &name, int component) {
        return camera.value(name).toArray().at(component).toDouble();
    };
    const QScopedValueRollback<bool> applying(this->m_applyingComparisonUpdate, true);
    vtkCamera *vtkCamera = this->renderer->GetActiveCamera();
    vtkCamera->SetPosition(value(u"position"_s, 0), value(u"position"_s, 1),
                           value(u"position"_s, 2));
    vtkCamera->SetFocalPoint(value(u"focal_point"_s, 0), value(u"focal_point"_s, 1),
                            value(u"focal_point"_s, 2));
    vtkCamera->SetViewUp(value(u"view_up"_s, 0), value(u"view_up"_s, 1),
                        value(u"view_up"_s, 2));
    if (camera.contains(u"view_angle"_s))
        vtkCamera->SetViewAngle(camera.value(u"view_angle"_s).toDouble(30.0));
    if (camera.contains(u"parallel"_s))
        vtkCamera->SetParallelProjection(camera.value(u"parallel"_s).toBool() ? 1 : 0);
    if (camera.value(u"parallel_scale"_s).toDouble() > 0.0)
        vtkCamera->SetParallelScale(camera.value(u"parallel_scale"_s).toDouble());
    this->renderer->ResetCameraClippingRange();
    this->m_comparisonCameraTracker.adopt(this->comparisonCameraPose());
    if (this->m_rtView)
        this->m_rtView->setCamera(camera);
    if (this->m_layersView && this->geometryMode == GeometryMode::Components)
        this->m_layersView->setCamera(camera);
    this->renderWindow->Render();
    // A peer drawn on the backend turns there (the ray-traced or components
    // view, when it is the one shown, already has the camera).
    if (this->m_remoteView && !this->shownRayView())
        this->followCameraInShownView(camera);
}

// -- The maps of one object (#393) ---------------------------------------------------------

QString vtkWindowCatalogue3D::quantityColumn() const
{
    if (!this->comboMapColor)
        return {};
    const QString key = this->comboMapColor->currentData().toString();
    return key.startsWith(u"raw:"_s) ? this->rawHeaders.value(key.mid(4).toInt()) : QString();
}

QStringList vtkWindowCatalogue3D::mapQuantityColumns() const
{
    if (!this->m_rtPanel || !this->m_rtPanel->projected())
        return {};
    // The panes of the grid this one is in, in slot order, each drawing a projected map; a
    // window of its own has just its quantity.
    QStringList out;
    const auto add = [&out](const vtkWindowCatalogue3D *window) {
        const QString column = window->quantityColumn();
        if (!column.isEmpty() && !out.contains(column, Qt::CaseInsensitive)
            && window->m_rtPanel && window->m_rtPanel->projected())
            out << column;
    };
    const vtkWindowCatalogue3D *host = this->paneHostOrSelf();
    for (const QPointer<vtkWindowCatalogue3D> &window : host->m_paneWindows)
        if (window)
            add(window);
    if (out.isEmpty())
        add(this);
    return out;
}

QString vtkWindowCatalogue3D::objectMapsLabel() const
{
    QString label = this->shownName();
    const Catalogue3DEntry *entry = nullptr;
    if (const vtkWindowCatalogue3D *subfind = this->subfindWindowInSession(&entry))
        label += u", "_s + subfind->centreChoiceOf(*entry).label;
    return label;
}

QString vtkWindowCatalogue3D::objectMapsFraming() const
{
    // Said only while the view is the one Object maps framed: after a zoom or a pan the
    // saved maps are of another region (their box and size are read from the camera itself).
    const vtkWindowCatalogue3D *host = this->paneHostOrSelf();
    if (host->m_objectMapsFraming.isEmpty() || !this->m_rtView)
        return {};
    const auto framed = visivo::framing::cameraFromJson(host->m_objectMapsCamera);
    const auto now = visivo::framing::cameraFromJson(this->m_rtView->camera());
    if (!framed || !now)
        return {};
    const double tolerance = 1e-3 * framed->parallelScale;
    const double dx = framed->focal[0] - now->focal[0], dy = framed->focal[1] - now->focal[1],
                 dz = framed->focal[2] - now->focal[2];
    const bool same = std::abs(framed->parallelScale - now->parallelScale) <= tolerance
            && std::sqrt(dx * dx + dy * dy + dz * dz) <= tolerance;
    return same ? host->m_objectMapsFraming : QString();
}

void vtkWindowCatalogue3D::requestObjectCentre(
        const QJsonObject &request, std::function<void(const QJsonObject &, const QString &)> done)
{
    // The deepest potential of the whole component, read by the backend from its files.
    if (this->m_objectCentreReply)
        this->m_objectCentreReply->abort();
    QUrl url(this->backendUrl);
    url.setPath(u"/v1/particle_maps/centre"_s);
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, this->backendUrl,
                                       BackendClient(this->backendUrl, this->backendToken).token(),
                                       this->remoteSessionId);
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    auto *nam = this->findChild<QNetworkAccessManager *>(u"objectCentreNam"_s);
    if (!nam) {
        nam = new QNetworkAccessManager(this);
        nam->setObjectName(u"objectCentreNam"_s);
    }
    QNetworkReply *reply = nam->post(req, QJsonDocument(request).toJson(QJsonDocument::Compact));
    this->m_objectCentreReply = reply;
    QPointer<vtkWindowCatalogue3D> self(this);
    connect(reply, &QNetworkReply::finished, this, [self, reply, done]() {
        reply->deleteLater();
        if (!self)
            return;
        if (self->m_objectCentreReply == reply)
            self->m_objectCentreReply.clear();
        if (reply->error() == QNetworkReply::OperationCanceledError)
            return;   // a newer run asked
        const QByteArray body = reply->readAll();
        if (reply->error() != QNetworkReply::NoError) {
            done({}, QJsonDocument::fromJson(body).object().value(u"detail"_s).toString(
                             reply->errorString()));
            return;
        }
        done(QJsonDocument::fromJson(body).object(), QString());
    });
}

void vtkWindowCatalogue3D::configureObjectMaps(
        const QList<QPointer<vtkWindowCatalogue3D>> &trio, vtkWindowCatalogue3D *reference)
{
    namespace pp = visivo::particlepanes;
    // The object: the SubFind group or subhalo selected in the session (centre and radius,
    // as a double-click frames it), else what the group's view already looks at.
    std::optional<std::array<double, 3>> position;
    double radius = 0.0;
    QString radiusField;
    QString target;
    bool centreOfMass = false;
    const Catalogue3DEntry *entry = nullptr;
    // One generation for the whole run: the camera's answer and the centre's both check it, so
    // an earlier run's late reply neither starts a search nor reframes the panes.
    const quint64 run = ++this->m_objectMapsRun;
    if (this->m_objectCentreReply)
        this->m_objectCentreReply->abort();
    if (const vtkWindowCatalogue3D *subfind = this->subfindWindowInSession(&entry)) {
        const visivo::profiles::CentreChoice centre = subfind->centreChoiceOf(*entry);
        if (centre.hasTargetPosition())
            position = centre.targetPosition;
        radius = subfind->framingRadius(subfind->selectedIndex, &radiusField);
        target = centre.label;
        centreOfMass = subfind->m_componentMetadata.value(u"centre_is_centre_of_mass"_s).toBool();
    }
    // The size: the object's own radius when its catalogue has one, else a physical box (a
    // legacy FoF group has none, and the group as a whole is tens of Mpc across).
    const double kpc = pp::kpcPerUnit(this->m_componentMetadata);
    const pp::ObjectFrame frame = pp::objectFrame(
            radius, radiusField, kpc,
            this->m_objectMapsBoxSpin ? this->m_objectMapsBoxSpin->value()
                                      : pp::kDefaultObjectBoxKpc);
    // A legacy FoF catalogue states a centre of mass only, which a lopsided cluster has far
    // from its core: the deepest potential near it is the centre (a SubFind catalogue's own).
    const QJsonObject search = position && centreOfMass
            ? pp::objectCentreRequest(this->remoteDatasetId, *position, kpc)
            : QJsonObject();
    vtkWindowCatalogue3D *source = reference ? reference : trio.first().data();
    QPointer<vtkWindowCatalogue3D> self(this);
    source->viewCamera([self, run, trio, position, frame, target, search, kpc](
                               const QJsonObject &camera, const QString &error) {
        if (!self || self->m_objectMapsRun != run)
            return;
        const std::optional<visivo::framing::Camera> view =
                visivo::framing::cameraFromJson(camera);
        if (!view) {
            self->statusBar()->showMessage(
                    u"Object maps: the view's camera is not known yet%1"_s.arg(
                            error.isEmpty() ? QString() : u" (%1)"_s.arg(error)),
                    8000);
            return;
        }
        // One camera, depth and size for the three maps: they are of the same region.
        const auto frameOn = [self, run, trio, view = *view, frame, target](
                                     const std::optional<std::array<double, 3>> &centre,
                                     const QString &centreNote, const QString &shortNote) {
            if (!self || self->m_objectMapsRun != run)
                return;   // a newer run began while the centre was searched for
            const visivo::framing::Camera framed =
                    pp::objectMapCamera(view, centre, frame.halfHeight);
            const QJsonObject json = visivo::framing::cameraToJson(framed);
            const double depth = pp::defaultMapDepth(framed.parallelScale);
            self->m_objectMapsCamera = json;
            self->m_objectMapsFraming = u"framed on %1%2"_s.arg(
                    frame.text, centreNote.isEmpty() ? QString() : u"; "_s + centreNote);
            int made = 0;
            for (const QPointer<vtkWindowCatalogue3D> &pane : trio) {
                if (!pane)
                    continue;
                // The camera first: the ray-traced view, when it opens, takes the pane's
                // camera. A camera fetch already on its way (a pane already ray-traced) must
                // not land on top of this framing.
                ++pane->m_rtCameraRequest;
                pane->applyComparisonRaytraceCamera(json);
                pane->m_rtCameraOverride = json;
                if (pane->m_rtLightCheck)
                    pane->m_rtLightCheck->setChecked(true);
                pane->m_rtCameraOverride = QJsonObject();   // unused if it was on already
                if (!pane->m_rtPanel)
                    continue;
                pane->m_rtPanel->applyObjectMap(
                        pp::mapKindFor(pane->quantityColumn()) == pp::MapKind::SurfaceDensity,
                        depth);
                if (pane->m_rtView)
                    pane->m_rtView->refresh();
                ++made;
            }
            // The status bar shares its row with permanent widgets, so the line is short and
            // the whole account (what the box is, where it is centred and why) is the tooltip.
            const QString size = frame.boxKpc > 0.0
                    ? u"%1 kpc"_s.arg(QLocale().toString(frame.boxKpc, 'g', 4))
                    : u"depth %1"_s.arg(QLocale().toString(depth, 'g', 4));
            QString around = !shortNote.isEmpty() ? shortNote
                    : !target.isEmpty()          ? target
                                                 : u"what the view showed"_s;
            QString text = made == trio.size()
                    ? u"Object maps: %1 around %2"_s.arg(size, around)
                    : u"Object maps: %1 of 3 panes could draw a map (the table is not open on "
                      u"the backend in the others)."_s.arg(made);
            QString full = u"Three projected maps on one framing, %1 (%2)."_s.arg(
                    frame.boxKpc > 0.0 ? size + u" across and deep"_s : size, frame.text);
            if (made > 0 && !centreNote.isEmpty())
                full += u" Centred: %1."_s.arg(centreNote);
            else if (made > 0 && !target.isEmpty())
                full += u" Centred on %1."_s.arg(target);
            else if (made > 0)
                full += u" Centred on what the view showed: select a SubFind group or subhalo "
                        u"and run it again to centre on that object."_s;
            self->statusBar()->setToolTip(full);
            self->statusBar()->showMessage(text, 14000);
        };
        if (search.isEmpty()) {
            frameOn(position, QString(), QString());
            return;
        }
        self->statusBar()->showMessage(
                u"Object maps: looking for the deepest potential near %1…"_s.arg(target), 30000);
        self->requestObjectCentre(search, [frameOn, position, kpc](const QJsonObject &answer,
                                                                    const QString &error) {
            const std::optional<std::array<double, 3>> found = pp::objectCentreFrom(answer);
            if (!found || !position) {
                // Not found: the catalogue's centre, and the maps say so.
                const QString why = !error.isEmpty() ? error
                                                     : answer.value(u"reason"_s).toString();
                frameOn(position,
                        u"the catalogue's centre of mass (no potential minimum found%1)"_s.arg(
                                why.isEmpty() ? QString() : u": "_s + why),
                        u"the catalogue's centre (no potential minimum found)"_s);
                return;
            }
            double away = 0.0;
            for (std::size_t i = 0; i < 3; ++i)
                away += std::pow(((*found)[i] - (*position)[i]) * kpc, 2.0);
            const QString distance = QLocale().toString(std::sqrt(away), 'g', 3);
            frameOn(found, u"the deepest gas potential within %1 kpc of the catalogue's centre "
                           u"of mass (%2 kpc from it)"_s
                                   .arg(QLocale().toString(pp::kObjectCentreSearchKpc, 'g', 4),
                                        distance),
                    u"the deepest gas potential (%1 kpc from the FoF centre)"_s.arg(distance));
        });
    });
}
