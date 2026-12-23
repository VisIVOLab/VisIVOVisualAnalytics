// One PV diagram per cut — partial class of vtkWindowCube (issue #1028).
//
// The window used to keep a single PV diagram: every new cut replaced the old one, and the
// path stayed on the maps as long as the diagram existed. Now each cut is a PV product of its
// own (its widget, its path, its options, kept in m_pvEntries), and ONE of them is current:
// the one being drawn over or edited, or the one last selected in Session Data or activated in
// a pane. pvDiagramWidget / m_pvProductId name it, and the working copies of its path and
// options (pvPolylineVertices, pvWidthPixels, m_pvSmooth, ...) are its own; they are saved
// into its entry when another PV takes over. The path of a PV is on the maps only while that
// PV is selected or its pane is active (visivo::slicetool::pvPathLook); the right-click option
// "Show path on all maps" is the explicit exception.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "Pane2DView.h"
#include "PvController.h"
#include "PvDiagramWidget.h"
#include "PvPathGeometry.h"
#include "SliceToolRules.h"
#include "WorkspaceChrome.h"

#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkLookupTable.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>

#include <QAction>
#include <QDockWidget>   // WorkspaceChrome::inspectorDock() is inline in its header
#include <QScopedValueRollback>
#include <QStatusBar>

using namespace Qt::StringLiterals;

PvDiagramWidget *vtkWindowCube::pvWidgetFor(const QString &productId) const
{
    if (productId.isEmpty())
        return nullptr;
    const auto it = m_pvEntries.constFind(productId);
    return it == m_pvEntries.constEnd() ? nullptr : it->widget.data();
}

QString vtkWindowCube::activePanePvId() const
{
    if (m_activePane < 0 || m_activePane > 3)
        return {};
    const PaneView &v = m_slots[m_activePane].view;
    if (v.kind != ViewId::Product || !pvWidgetFor(v.productId) || !m_slots[m_activePane].frame
        || !m_slots[m_activePane].frame->isVisible())
        return {};
    return v.productId;
}

bool vtkWindowCube::anyPvPaneVisible() const
{
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == ViewId::Product && pvWidgetFor(m_slots[i].view.productId)
            && m_slots[i].frame && m_slots[i].frame->isVisible())
            return true;
    return false;
}

bool vtkWindowCube::pvDiagramOpen() const
{
    return !m_pvProductId.isEmpty() && this->pvDiagramWidget;
}

bool vtkWindowCube::pvPathInProgress() const
{
    // Being drawn or edited, or its first diagram is on the way: the user is working on it.
    return this->pvModeActive
            || (this->pvValid && this->pvController && this->pvController->isBusy());
}

int vtkWindowCube::pvPaneSlot(const QString &productId) const
{
    if (productId.isEmpty() || !pvWidgetFor(productId))
        return -1;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view == PaneView{ ViewId::Product, productId } && m_slots[i].frame
            && m_slots[i].frame->isVisible())
            return i;
    return -1;
}

bool vtkWindowCube::pvPathOnAllMaps(const QString &productId) const
{
    const auto it = m_pvEntries.constFind(productId);
    return it != m_pvEntries.constEnd() && it->onAllMaps;
}

void vtkWindowCube::setPvPathOnAllMaps(const QString &productId, bool on)
{
    const auto it = m_pvEntries.find(productId);
    if (it == m_pvEntries.end() || it->onAllMaps == on)
        return;
    it->onAllMaps = on;
    this->refreshPvOverlay();
    if (this->sliceWin)
        this->sliceWin->Render();
}

void vtkWindowCube::stashCurrentPv()
{
    const auto it = m_pvEntries.find(m_pvProductId);
    if (it == m_pvEntries.end())
        return;
    it->vertices = this->pvPolylineVertices;
    it->width = this->pvWidthPixels;
    it->smooth = this->m_pvSmooth;
    it->rangeByValue = this->m_pvRangeByValue;
    it->rangeFrom = this->m_pvRangeFrom;
    it->rangeTo = this->m_pvRangeTo;
    it->shownVertices = this->m_pvShownVertices;
    it->shownWidth = this->m_pvShownWidth;
    it->surface = this->m_pvPathSurface;
}

void vtkWindowCube::syncPvEditButtons()
{
    // Edit path is lit on the diagram being edited and nowhere else.
    for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend(); ++it)
        if (it->widget)
            it->widget->setPathEditing(this->pvModeActive && it.key() == m_pvProductId);
}

bool vtkWindowCube::dropPvWorkInFlight()
{
    // Whatever was being computed (or queued, or about to be asked for after a drag) was for the
    // PV that is leaving: stop it, and say whether the diagram is behind its path.
    const bool pending = (this->pvController && this->pvController->isBusy())
            || (this->m_pvLiveTimer && this->m_pvLiveTimer->isActive());
    if (this->m_pvLiveTimer)
        this->m_pvLiveTimer->stop();
    if (this->pvController)
        this->pvController->cancel();
    return pending;
}

bool vtkWindowCube::makePvCurrent(const QString &productId)
{
    if (!pvWidgetFor(productId))
        return false;
    if (productId == m_pvProductId)
        return true;
    // Drawing or editing something else is over: the tool goes off first, which also drops a
    // path that was half drawn (it never became a PV).
    // (Not "the PV just worked on is now selected": the user is moving to another one.)
    this->m_pvResumedEditing = false;
    if (this->actionExtractPvDiagram && this->actionExtractPvDiagram->isChecked())
        this->actionExtractPvDiagram->setChecked(false);
    const bool behind = this->dropPvWorkInFlight();
    this->stashCurrentPv();
    if (behind) {
        const auto old = m_pvEntries.find(m_pvProductId);
        if (old != m_pvEntries.end())
            old->dirty = true;   // cut again when it is current once more
    }
    PvEntry e = m_pvEntries.value(productId);
    this->pvPolylineVertices = e.vertices;
    this->pvWidthPixels = e.width;
    this->m_pvSmooth = e.smooth;
    this->m_pvRangeByValue = e.rangeByValue;
    this->m_pvRangeFrom = e.rangeFrom;
    this->m_pvRangeTo = e.rangeTo;
    this->m_pvShownVertices = e.shownVertices;
    this->m_pvShownWidth = e.shownWidth;
    this->m_pvPathSurface = e.surface;
    this->pvValid = e.vertices.size() >= 2;
    this->pvDragging = false;
    this->pvCursorValid = false;
    this->m_pvEdit = PvEdit::None;
    this->m_pvResumedEditing = false;
    this->m_pvProductId = productId;
    this->pvDiagramWidget = e.widget;
    ++this->m_pvEpoch;   // an answer still on its way was for the other PV
    if (e.dirty) {
        // Its path was edited (or the axis unit changed) after its diagram was last cut.
        m_pvEntries[productId].dirty = false;
        this->schedulePvLiveUpdate(0);
    }
    this->syncPvEditButtons();
    this->refreshContourTargets();
    this->syncPvDisplayControls();
    this->refreshPvOverlay();
    if (this->sliceWin)
        this->sliceWin->Render();
    return true;
}

void vtkWindowCube::detachCurrentPv()
{
    const bool behind = this->dropPvWorkInFlight();
    this->stashCurrentPv();
    if (behind) {
        const auto old = m_pvEntries.find(m_pvProductId);
        if (old != m_pvEntries.end())
            old->dirty = true;
    }
    this->m_pvProductId.clear();
    this->pvDiagramWidget = nullptr;
    ++this->m_pvEpoch;
    this->m_pvResumedEditing = false;
    this->m_pvArmForEdit = false;
    // The path, the surface and the overlay of the one that was current: the maps are clean
    // until the new path is drawn. Width, smoothing and range stay as the starting values.
    this->pvValid = false;
    this->clearPv();
    this->clearPersistentStatusMessage();   // "Computing PV diagram..." was for the old one
    this->syncPvEditButtons();
    this->refreshContourTargets();
    this->syncPvDisplayControls();
}

void vtkWindowCube::selectPvRow(const QString &productId)
{
    // Select the row without moving any pane (the tree's selection signal is passive).
    m_sessionSelectedProduct = productId;
    // The focus may stay on the map the path was drawn on: the next refresh of the panes
    // would take the highlight back to that map's row (syncSessionTreeToActivePane).
    m_pvRowPane = m_activePane;
    m_pvRowPaneView = (m_activePane >= 0 && m_activePane < 4) ? m_slots[m_activePane].view
                                                               : PaneView{};
    if (this->m_workspaceChrome)
        this->m_workspaceChrome->selectSessionProduct(productId);
}

void vtkWindowCube::onSessionProductSelected(const QString &productId)
{
    // The row of a PV makes it the current one: its path comes to the map it was drawn on.
    // (First: arming away from the PV being edited must not move the highlight back to it.)
    if (!productId.isEmpty() && pvWidgetFor(productId) && productId != m_pvProductId)
        this->makePvCurrent(productId);
    m_sessionSelectedProduct = productId;
    this->refreshPvViewState();
}

void vtkWindowCube::refreshPvViewState()
{
    // The PV pane in front changed since the last look (a pane activated, or a view put into the
    // active pane): that PV is current. A refresh for any other reason (a result's chrome
    // refresh, a row selected while its diagram is parked) leaves the current PV alone.
    const QString activeNow = this->activePanePvId();
    const bool activeMoved = activeNow != m_pvLastActivePane;
    m_pvLastActivePane = activeNow;
    // The path follows what is selected and what is active: redo the maps when either moved.
    if (m_syncingPv)
        return;
    const QScopedValueRollback<bool> guard(m_syncingPv, true);
    const QString active = activeNow;
    // Another PV's pane became the one worked in: that PV is current now. Not while a path is
    // being drawn or edited: the tool keeps what it works on.
    if (activeMoved && !active.isEmpty() && active != m_pvProductId && !this->pvPathInProgress()) {
        this->makePvCurrent(active);
        m_pvViewSignature = QStringLiteral("%1|%2|%3").arg(
                m_pvProductId, m_sessionSelectedProduct, active);
        return;
    }
    const QString signature = QStringLiteral("%1|%2|%3|%4").arg(
            m_pvProductId, m_sessionSelectedProduct, active, this->pvPathInProgress() ? u"1"_s : u"0"_s);
    if (signature == m_pvViewSignature)
        return;
    m_pvViewSignature = signature;
    this->refreshPvOverlay();
    if (this->sliceWin)
        this->sliceWin->Render();
}

void vtkWindowCube::startPvExtraction(const std::vector<std::array<double, 2>> &vertices,
                                      int widthPixels, bool interactive,
                                      const std::vector<std::array<double, 2>> &controlVertices)
{
    if (!this->pvController)
        return;
    m_pvRequestEpoch = m_pvEpoch;
    this->pvController->startExtraction(vertices, widthPixels, interactive, controlVertices);
}

PvDiagramWidget *vtkWindowCube::createPvDiagram(const QString &id, int number)
{
    auto *pv = new PvDiagramWidget(this);
    PvEntry entry;
    entry.widget = pv;
    entry.number = number;
    m_pvEntries.insert(id, entry);
    this->m_pvProductId = id;
    this->pvDiagramWidget = pv;
    pv->applyPlotTheme(this->m_darkPlots);
    // #5: host the widget IN a pane, not as a floating window — clear the
    // Qt::Window flag + WA_DeleteOnClose the ctor set (mirrors ensureSlotSpectrumView
    // for ProfileWidget), and click-to-activate the hosting pane (§5.1).
    pv->setWindowFlags(Qt::Widget);
    pv->setAttribute(Qt::WA_DeleteOnClose, false);
    pv->installEventFilter(this);
    // Qt event filters are NOT recursive: a click lands on the child QCustomPlot
    // (the PV body), not the widget itself, so filter the descendants too or
    // a non-active PV pane's body would not click-to-activate. The
    // eventFilter's isAncestorOf() check then confirms which slot owns the click.
    const auto pvKids = pv->findChildren<QWidget *>();
    for (QWidget *kid : pvKids)
        kid->installEventFilter(this);

    // Every control of a diagram acts on ITS cut: the diagram becomes current first (a click
    // in it usually activated its pane already; a control reached by keyboard did not).
    // Path controls inline in the diagram: every change recomputes.
    QObject::connect(pv, &PvDiagramWidget::widthChanged, this, [this, id](int width) {
        if (!this->makePvCurrent(id))
            return;
        this->pvWidthPixels = std::max(1, width);
        this->refreshPvOverlay();
        if (auto *win = this->active2dWin())
            win->Render();
        this->schedulePvLiveUpdate(0);
    });
    // The part of the band to cut (issue #520): a change recomputes.
    QObject::connect(pv, &PvDiagramWidget::spectralRangeChanged, this,
                     [this, id](bool byValue, double from, double to) {
                         if (!this->makePvCurrent(id))
                             return;
                         this->m_pvRangeByValue = byValue;
                         this->m_pvRangeFrom = from;
                         this->m_pvRangeTo = to;
                         this->schedulePvLiveUpdate(0);
                     });
    QObject::connect(pv, &PvDiagramWidget::exportPathAsRegionRequested, this, [this, id]() {
        if (this->makePvCurrent(id))
            this->exportPvPathAsRegions();
    });
    QObject::connect(pv, &PvDiagramWidget::pathFromRegionRequested, this, [this, id]() {
        if (!this->makePvCurrent(id))
            return;
        // From the diagram's own button: it replaces THIS cut's path.
        this->m_pvArmForEdit = true;
        this->usePathFromSelectedRegion();
        this->m_pvArmForEdit = false;
    });
    QObject::connect(pv, &PvDiagramWidget::smoothChanged, this, [this, id](bool smooth) {
        if (!this->makePvCurrent(id))
            return;
        this->m_pvSmooth = smooth;
        this->refreshPvOverlay();
        if (auto *win = this->active2dWin())
            win->Render();
        this->schedulePvLiveUpdate(0);
    });
    // New path: the previous cut stays, with its diagram and its path; a new one is drawn.
    QObject::connect(pv, &PvDiagramWidget::newPathRequested, this,
                     [this]() { this->startNewPvPath(); });
    // Edit path re-arms the tool on THIS finished path (it goes off again when the button is
    // released, or another pointer tool takes the pointer).
    QObject::connect(pv, &PvDiagramWidget::editPathToggled, this, [this, id](bool editing) {
        if (!this->actionExtractPvDiagram)
            return;
        if (editing) {
            if (!this->makePvCurrent(id))
                return;
            this->m_pvArmForEdit = true;
            this->actionExtractPvDiagram->setChecked(true);
            this->m_pvArmForEdit = false;
        } else if (id == this->m_pvProductId && this->actionExtractPvDiagram->isChecked()) {
            this->actionExtractPvDiagram->setChecked(false);
        }
    });
    QObject::connect(pv, &PvDiagramWidget::saveFitsRequested, this, [this, id]() {
        if (this->makePvCurrent(id))
            this->exportPvAsFits();
    });
    // A refused log stretch says so and puts the DISPLAY control
    // back on the stretch in force, as a map pane's does.
    QObject::connect(pv, &PvDiagramWidget::logScaleUnavailable, this, [this]() {
        this->statusBar()->showMessage(
                u"Log scale needs positive values, and this diagram has none."_s, 4000);
        updateDisplaySectionForActivePane();
    });
    QObject::connect(pv, &PvDiagramWidget::destroyed, this,
                     [this, id]() { this->forgetPvDiagram(id); });
    return pv;
}

void vtkWindowCube::forgetPvDiagram(const QString &productId)
{
    if (!m_pvEntries.contains(productId))
        return;
    const bool wasCurrent = productId == m_pvProductId;
    m_pvEntries.remove(productId);
    if (wasCurrent) {
        this->dropPvWorkInFlight();
        this->pvDiagramWidget = nullptr;
        this->m_pvProductId.clear();
        ++this->m_pvEpoch;
        this->m_pvResumedEditing = false;
        // Window closed → remove the path overlay from both the slice and moment 2D views.
        this->pvValid = false;
        this->clearPv();
        if (this->actionExtractPvDiagram && this->actionExtractPvDiagram->isChecked())
            this->actionExtractPvDiagram->setChecked(false);
    } else {
        this->refreshPvOverlay();   // another PV's "on all maps" line went with it
    }
    // Its contours went with it.
    this->refreshContourTargets();
    if (this->active2dWin())
        this->active2dWin()->Render();
}

void vtkWindowCube::removePvDiagram(const QString &productId)
{
    PvDiagramWidget *pv = pvWidgetFor(productId);
    if (!pv)
        return;
    // Its own tidy-up on destruction is done here, now, so a PV started a moment later is not
    // cleared by the old widget's destroyed signal.
    this->dropPvContourSet(productId);   // free the set now, not when the widget is deleted
    pv->disconnect(this);
    this->forgetPvDiagram(productId);
    pv->hide();
    pv->deleteLater();
}

void vtkWindowCube::refreshPaneOverlayPaths()
{
    // Only maps on the slice's own pixel grid: the path is in those pixels. Of those, the one
    // it was drawn on wears it; the others only when the user asked (#1001).
    QSet<QString> sameGrid;
    for (const auto &c : sliceBackdropCandidates())
        sameGrid.insert(c.first);
    sameGrid.insert(channelMirrorId());

    // The current PV's path (drawn or committed), and what its rule says for each pane.
    const auto current = this->pvEffectivePath();
    const bool hasCurrent = current.size() >= 2;
    const bool open = this->pvDiagramOpen();
    const bool selected = !m_pvProductId.isEmpty() && m_sessionSelectedProduct == m_pvProductId;
    const bool paneActive = !m_pvProductId.isEmpty() && this->activePanePvId() == m_pvProductId;
    const bool onAll = this->pvPathOnAllMaps(m_pvProductId);
    const bool inProgress = this->pvPathInProgress();
    // The other PVs that asked for a line on every map, whatever is selected.
    std::vector<std::vector<std::array<double, 2>>> others;
    for (auto it = m_pvEntries.cbegin(); it != m_pvEntries.cend(); ++it) {
        if (it.key() == m_pvProductId || !it->onAllMaps || !it->widget || it->vertices.size() < 2)
            continue;
        others.push_back(it->smooth ? pvpath::smoothed(it->vertices, pvpath::kSmoothSamplesPerSegment)
                                    : it->vertices);
    }
    for (int i = 0; i < 4; ++i) {
        if (!m_paneViews[i])
            continue;
        const PaneView &v = m_slots[i].view;
        const bool onGrid = v.kind == ViewId::Product && sameGrid.contains(v.productId);
        std::vector<std::vector<std::array<double, 2>>> paths;
        if (onGrid) {
            if (hasCurrent) {
                const bool drawnHere = m_pvPathSurface && *m_pvPathSurface == paneSurfaceKey(i);
                if (visivo::slicetool::pvPathLook(inProgress, open, selected, paneActive, drawnHere,
                                                  onAll)
                    != visivo::slicetool::PathLook::Hidden)
                    paths.push_back(current);
            }
            paths.insert(paths.end(), others.begin(), others.end());
        }
        m_paneViews[i]->setOverlayPaths(paths);
    }
}
