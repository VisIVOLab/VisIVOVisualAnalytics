// A panel of an image window popped out to a window of its own (#883), partial class of
// vtkWindowImage.
//
// The cube, the particle and the 3-D catalogue windows can pop any pane out (PaneGrid) and dock
// it back. The panels of an image window (vtkWindowImage_Panels.cpp) are viewports of ONE render
// window, so PaneGrid's frames cannot hold them. What they share is the pane's header (the
// button is PaneGrid::makeHeader's) and its words and glyphs; what the pop-out holds is the
// display-only 2-D view the cube's map panes use (Pane2DView) showing the panel's layer with the
// layer's colour map, stretch and range. The panel keeps its place in the grid with a note, and
// stands empty until it is docked back, so the layout does not re-flow.
//
// What the window does not carry: the regions, contours, catalogue and the tools of the main
// view (it is a display), and the camera is its own (pan and zoom in it do not move the panels).

#include "vtkWindowImage.h"

#include "ImagePanelChrome.h"
#include "LayerListModel.h"   // src/, not src/gui/
#include "PaneGrid.h"
#include "Pane2DView.h"
#include "ui_vtkWindowImage.h"

#include <vtkImageData.h>
#include <vtkLookupTable.h>

#include <QCloseEvent>
#include <QLabel>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>
#include <functional>
#include <limits>

using namespace Qt::StringLiterals;

namespace {

/// The window a panel is popped out to: the pane's header (title, unit, the button that docks it
/// back) over the view. Closing it docks the panel back.
class PanelPopOutWindow : public QWidget
{
public:
    PanelPopOutWindow(QWidget *parent, std::function<void()> dockIt)
        : QWidget(parent, Qt::Window), m_dock(std::move(dockIt))
    {
        setAttribute(Qt::WA_DeleteOnClose, false);
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);
        m_parts = PaneGrid::makeHeader(this, /*withDetach=*/true);
        m_parts.maxBtn->hide();   // the window is the maximum
        m_parts.detachBtn->setText(u"⤵"_s);
        m_parts.detachBtn->setToolTip(u"Dock back into the window"_s);
        PaneGrid::styleChrome(nullptr, m_parts.dot, m_parts.header, /*active=*/false);
        QObject::connect(m_parts.detachBtn, &QToolButton::clicked, this, [this]() {
            if (m_dock)
                m_dock();
        });
        v->addWidget(m_parts.header);
    }
    void setLabels(const QString &title, const QString &qualifier)
    {
        m_parts.titleBtn->setText(title);
        m_parts.qualifier->setText(qualifier);
        setWindowTitle(title);
    }
    void mount(QWidget *view) { static_cast<QVBoxLayout *>(layout())->addWidget(view, 1); }

protected:
    void closeEvent(QCloseEvent *e) override
    {
        e->accept();
        // After the close has run: docking deletes this window.
        if (m_dock)
            QTimer::singleShot(0, this, m_dock);
    }

private:
    PaneGrid::HeaderParts m_parts;
    std::function<void()> m_dock;
};

}   // namespace

bool vtkWindowImage::panelDetached(int panel) const
{
    return panel >= 0 && panel < static_cast<int>(m_panelPopOuts.size())
            && m_panelPopOuts[static_cast<std::size_t>(panel)].window;
}

void vtkWindowImage::onPanelDetachToggled(int panel)
{
    if (this->panelDetached(panel))
        this->dockPanel(panel);
    else
        this->detachPanel(panel);
}

void vtkWindowImage::detachPanel(int panel)
{
    if (!this->panelsActive() || !this->layers || panel < 0
        || panel >= visivo::panels::panelCount(this->m_panelLayout) || this->panelDetached(panel))
        return;
    // Maximise and pop-out do not compose, as in the grid.
    if (this->m_panelMaximised >= 0) {
        this->statusBar()->showMessage(u"Restore the layout before popping a panel out."_s, 4000);
        return;
    }
    if (this->layerRowOfPanel(panel) < 0) {
        this->statusBar()->showMessage(u"This panel shows no layer to pop out."_s, 4000);
        return;
    }
    PanelPopOut &slot = m_panelPopOuts[static_cast<std::size_t>(panel)];
    auto *win = new PanelPopOutWindow(this, [this, panel]() { this->dockPanel(panel); });
    auto *view = new Pane2DView(win);
    // The axes read the window's own WCS and frame, as the main view's do.
    Pane2DView::WcsContext ctx;
    ctx.voxelToWcs = [this](int axis, double v, bool *ok) { return this->remoteVoxelToWcs(axis, v, ok); };
    ctx.hasCelestial = [this]() { return this->remoteHasCelestialAxes(); };
    ctx.axisTitle = [this](int axis) { return this->remoteOverlayAxisTitle(axis); };
    ctx.formatCoord = [this](int axis, double value, double span) {
        return this->formatRemoteOverlayCoordinate(axis, value, span);
    };
    ctx.voxelToFrame = [this](double vx, double vy, double &fx, double &fy) {
        double lon = 0.0, lat = 0.0;
        if (!this->remoteNativeSkyAt(vx, vy, lon, lat)) {
            fx = fy = std::numeric_limits<double>::quiet_NaN();   // off the projection: no coordinate
            return true;
        }
        return this->convertRemoteCelestialCoordinates(lon, lat, fx, fy);
    };
    view->setWcsContext(std::move(ctx));
    view->setWcsAxesVisible(this->showWcsAxes);
    win->mount(view->widget());
    slot.window = win;
    slot.view = view;
    slot.key.clear();
    win->resize(640, 560);
    if (!slot.geometry.isEmpty())
        win->restoreGeometry(slot.geometry);   // where the user left it last time
    this->fillPanelPopOut(panel);
    win->show();
    win->raise();
    // The panel is empty in the grid from the next frame on.
    this->updatePanelChrome();
    this->applyPanels();
}

void vtkWindowImage::dockPanel(int panel)
{
    if (!this->panelDetached(panel))
        return;
    PanelPopOut &slot = m_panelPopOuts[static_cast<std::size_t>(panel)];
    // Null before deleting, so docking again (the window's close and its button) is harmless.
    QPointer<QWidget> win = slot.window;
    slot.window = nullptr;
    slot.view = nullptr;
    slot.key.clear();
    if (win) {
        slot.geometry = win->saveGeometry();
        win->hide();
        win->deleteLater();   // the view and its render resources go with it
    }
    if (this->panelsActive()) {
        this->updatePanelChrome();
        this->applyPanels();
    }
}

void vtkWindowImage::dockAllPanels()
{
    for (int panel = 0; panel < static_cast<int>(m_panelPopOuts.size()); ++panel) {
        PanelPopOut &slot = m_panelPopOuts[static_cast<std::size_t>(panel)];
        if (!slot.window)
            continue;
        QPointer<QWidget> win = slot.window;
        slot.window = nullptr;
        slot.view = nullptr;
        slot.key.clear();
        slot.geometry = win->saveGeometry();
        win->hide();
        win->deleteLater();
    }
}

void vtkWindowImage::syncPoppedPanels()
{
    for (int panel = 0; panel < static_cast<int>(m_panelPopOuts.size()); ++panel) {
        if (!m_panelPopOuts[static_cast<std::size_t>(panel)].window)
            continue;
        // A panel that is no longer on screen, or whose layer is gone, has nothing to show.
        if (!this->panelsActive() || panel >= visivo::panels::panelCount(this->m_panelLayout)
            || this->layerRowOfPanel(panel) < 0) {
            this->dockPanel(panel);
            continue;
        }
        this->fillPanelPopOut(panel);
    }
}

void vtkWindowImage::fillPanelPopOut(int panel)
{
    PanelPopOut &slot = m_panelPopOuts[static_cast<std::size_t>(panel)];
    auto *win = static_cast<PanelPopOutWindow *>(slot.window.data());
    auto *view = qobject_cast<Pane2DView *>(slot.view.data());
    const int row = this->layerRowOfPanel(panel);
    if (!win || !view || row < 0 || !this->layers)
        return;
    vtkImageData *image = this->layers->getImageData(row);
    vtkLookupTable *lut = this->layers->getLookupTable(row);
    if (!image)
        return;
    double range[2] = { 0.0, 1.0 };
    if (lut)
        lut->GetTableRange(range);
    const LutScale::Mode mode = this->layers->scaleMode(row);
    const double gamma = this->layers->scaleGamma(row);
    const QString map = QString::fromStdString(this->layers->getColorMapName(row));
    QString name = this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString();
    const QString unit = this->layerValueUnit(row);
    // What the view was last filled with: nothing is touched while it is still current (this
    // runs at every frame).
    const QString key = u"%1|%2|%3|%4|%5|%6|%7|%8"_s.arg(row)
                                .arg(reinterpret_cast<quintptr>(image))
                                .arg(image->GetMTime())
                                .arg(map)
                                .arg(static_cast<int>(mode))
                                .arg(gamma, 0, 'g', 8)
                                .arg(range[0], 0, 'g', 10)
                                .arg(range[1], 0, 'g', 10);
    if (key == slot.key)
        return;
    const bool sameImage = slot.key.section(u'|', 1, 2) == key.section(u'|', 1, 2) && !slot.key.isEmpty();
    slot.key = key;
    win->setLabels(name.size() > 48 ? name.left(45) + u"..."_s : name, unit);
    view->setBarTitle(unit);
    view->setImageData(image, range[0], range[1], mode);
    view->setColorMap(map, mode, gamma, /*clampOutliersTransparent=*/false);
    if (sameImage)
        view->refitForLut();   // only the colours changed: the user's pan and zoom stay
    else
        view->fit(true);
    view->render();
}
