// The cube viewer's spectrum row (issue #843) — partial class of vtkWindowCube.
//
// Extracting a spectrum used to put it in a pane of the grid, so a click on the slice grew the
// grid (1 -> 2 -> 4) and reshaped the 3-D view and the slice the user had arranged, and a
// spectrum, which is wide and short, was squeezed into a square. Spectra now open in ONE
// full-width row under the grid:
//
//   * the panes above keep their layout (1, 2 side by side or stacked, 4) and their widths;
//     they only give the row its height, always the same share;
//   * the row is a pane of the grid, with the same chrome (PaneGrid::row(): active border,
//     title menu, maximise), and is closed with its own button: no separate dock;
//   * the live spectrum and the kept ones share it, Layered in one plot or Tabs, one plot per
//     tab as in the 2-D window's Results row; the plots share the spectral axis and the channel
//     cursor. Curves that cannot share a value axis (another unit) go to a tab each, with the
//     same-unit ones overlaid inside it, even in Layered: plots are never stacked
//     (SpectrumRowModel.h);
//   * the channel cursor of every plot on the cube's spectral axis follows the slice's channel,
//     and a click on a plot moves the slice to that channel.
//
// The row is NOT a fifth slot of the pane arrays: it keeps the layout rules, the slot loops
// and the saved pane arrangement as they were, and adds its own state to the saved layout.
// A spectrum can still be put in an ordinary pane from the pane's view menu, as before.
//
// The pure rules (height, grouping, tokens) are in SpectrumRowModel.h and unit-tested.

#include "vtkWindowCube.h"
#include "SpectrumSave.h"
#include "ui_vtkWindowCube.h"

#include "ProfileWidget.h"
#include "ResultPlotRow.h"
#include "SessionDataTree.h"
#include "WorkspaceChrome.h"
#include "ResultPlotRowModel.h"
#include "theme/VisivoTheme.h"

#include <QComboBox>
#include <QDockWidget>
#include <QLabel>
#include <QHBoxLayout>
#include <QMenu>
#include <QScrollArea>
#include <QTabBar>
#include <QTabWidget>
#include <QWheelEvent>
#include <QPair>
#include <QShortcut>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace sr = visivo::spectrumrow;

bool vtkWindowCube::spectrumRowOpen() const
{
    return m_rowBuilt && m_paneGrid && m_paneGrid->rowVisible();
}

namespace {

/// The scroll area of the spectrum row. Only Shift+wheel scrolls it (the window's event filter
/// does that); a plain wheel, from whatever widget it comes up through, is handed to the plots
/// and never moves the row, whatever the platform's scrolling (phases, momentum) does with it.
class RowScrollArea : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;
    std::function<void(const QWheelEvent *)> plainWheel;

protected:
    bool viewportEvent(QEvent *e) override
    {
        if (e->type() == QEvent::Wheel && this->swallow(static_cast<QWheelEvent *>(e)))
            return true;
        return QScrollArea::viewportEvent(e);
    }
    void wheelEvent(QWheelEvent *e) override
    {
        if (!this->swallow(e))
            QScrollArea::wheelEvent(e);
    }

private:
    bool swallow(QWheelEvent *e)
    {
        if (e->modifiers() & Qt::ShiftModifier)
            return false;
        if (plainWheel)
            plainWheel(e);
        e->accept();
        return true;
    }
};

}   // namespace

void vtkWindowCube::buildSpectrumRow(QSplitter *outer)
{
    if (m_rowBuilt || !m_paneGrid || !outer)
        return;
    m_gridSplitter = outer;
    m_paneGrid->buildRow(outer);
    const PaneGrid::Slot &row = m_paneGrid->row();
    if (!row.frame || !row.viewHostLayout)
        return;
    row.frame->setMinimumHeight(sr::kMinRowHeight);

    // The row's plots: one, or one per tab. A plot is never shorter than kMinLonePlotHeight:
    // when the row is squeezed below it, the row scrolls instead of squashing the plot.
    auto *scroll = new RowScrollArea(row.viewHost);
    scroll->plainWheel = [this](const QWheelEvent *e) { this->zoomRowPlotUnder(e); };
    m_rowScroll = scroll;
    m_rowScroll->setWidgetResizable(true);
    m_rowScroll->setFrameShape(QFrame::NoFrame);
    m_rowScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_rowTracks = new QWidget();
    auto *tracks = new QVBoxLayout(m_rowTracks);
    tracks->setContentsMargins(0, 0, 0, 0);
    tracks->setSpacing(1);
    // The same tab widget and look as the 2-D window's Results row. A tab is not movable: its
    // index is the plot's index in m_rowPlots.
    m_rowTabs = new QTabWidget(m_rowTracks);
    ResultPlotRow::styleTabs(m_rowTabs, /*movable=*/false);
    m_rowTabs->setTabBarAutoHide(true);
    m_rowTabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    tracks->addWidget(m_rowTabs, 1);
    m_rowScroll->setWidget(m_rowTracks);
    QObject::connect(m_rowTabs, &QTabWidget::currentChanged, this, [this](int i) {
        if (i >= 0 && i < m_rowPlots.size())
            this->selectSpectrumRow(i);
    });
    QObject::connect(m_rowTabs, &QTabWidget::tabCloseRequested, this,
                     [this](int i) { this->closeRowTab(i); });
    QObject::connect(m_rowTabs->tabBar(), &QWidget::customContextMenuRequested, this,
                     [this](const QPoint &pos) {
                         const int i = m_rowTabs->tabBar()->tabAt(pos);
                         if (i >= 0 && i < m_rowPlots.size())
                             this->showRowCurveMenu(i, m_rowTabs->tabBar()->mapToGlobal(pos),
                                                    m_rowPlots[i].primary);
                     });
    // Only Shift+wheel scrolls the row (the window's event filter); a plain wheel is for the plots
    // and must not fall through to the scroll area when it lands beside one.
    m_rowScroll->installEventFilter(this);
    m_rowScroll->viewport()->installEventFilter(this);
    // One line above the plots says how to get a second curve while there is a single live one.
    auto *body = new QWidget(row.viewHost);
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);
    m_rowHint = new QLabel(body);
    m_rowHint->setWordWrap(true);
    m_rowHint->setContentsMargins(10, 3, 10, 3);
    m_rowHint->setStyleSheet(u"color: %1; font-size: 11px;"_s.arg(
            QString::fromLatin1(VisivoTheme::kOnSurfaceVariant())));
    m_rowHint->hide();
    bodyLayout->addWidget(m_rowHint);
    bodyLayout->addWidget(m_rowScroll, 1);
    row.viewHostLayout->addWidget(body);

    // The title is the row's view menu: which spectra are in it.
    if (row.titleBtn) {
        row.titleBtn->setText(u"Spectra ▾"_s);
        auto *menu = new QMenu(row.titleBtn);
        row.titleBtn->setMenu(menu);
        QObject::connect(menu, &QMenu::aboutToShow, this, [this, menu]() {
            menu->clear();
            QList<QPair<QString, QString>> all;   // label, id
            for (auto it = m_products1d.cbegin(); it != m_products1d.cend(); ++it)
                all.push_back({ it->label, it.key() });
            std::sort(all.begin(), all.end());
            for (const auto &entry : std::as_const(all)) {
                QAction *a = menu->addAction(entry.first);
                a->setCheckable(true);
                a->setChecked(m_rowSpectra.contains(entry.second));
                a->setToolTip(u"Show or hide this spectrum in the row. It stays in Session Data."_s);
                const QString id = entry.second;
                QObject::connect(a, &QAction::triggered, this, [this, id](bool on) {
                    if (on)
                        this->addSpectrumToRow(id);
                    else
                        this->removeSpectrumFromRow(id);
                });
            }
            if (all.isEmpty())
                menu->addAction(u"No spectra yet"_s)->setEnabled(false);
            // The spectra this window can make, as the image window's Results menu lists its own
            // (#883): the live ones that are not in the row, greyed with the reason when not
            // possible.
            const auto offers = visivo::resultrow::offersToList(this->spectrumOffers(), this->spectrumOfferKeys());
            if (!offers.isEmpty()) {
                menu->addSeparator();
                menu->addAction(u"Open a spectrum"_s)->setEnabled(false);
                ResultPlotRow::addOfferActions(menu, offers);
            }
            menu->addSeparator();
            QObject::connect(menu->addAction(u"Close the row"_s), &QAction::triggered, this,
                             [this]() { this->closeSpectrumRow(); });
        });
    }

    // What the plots' own chrome (smoothing, fit, lines, compare, save) does not have, here in
    // the header of the row: it acts on the row, not on one plot. One look for the three, with a
    // disabled state that reads as disabled (the application sheet gives a tool button its text
    // colour in every state).
    const QString headerButtonCss = u"QToolButton { background: transparent; color: %1; font-size: 11px;"
                                    u" border: 1px solid %2; border-radius: 4px; padding: 2px 8px; }"
                                    u"QToolButton:hover:enabled { background: %3; }"
                                    u"QToolButton:checked { color: %4; border-color: %4; }"
                                    u"QToolButton:disabled { color: %5; border-color: %6; }"_s
                                            .arg(QString::fromLatin1(VisivoTheme::kOnSurface()),
                                                 QString::fromLatin1(VisivoTheme::kOutline()),
                                                 QString::fromLatin1(VisivoTheme::kSurfaceContainerHigh()),
                                                 QString::fromLatin1(VisivoTheme::kPrimary()),
                                                 QString::fromLatin1(VisivoTheme::kOutline()),
                                                 QString::fromLatin1(VisivoTheme::kOutlineVariant()));
    // Keep (+): the one way to keep a spectrum (probe or region); the curve stays in the row and
    // the next click adds another. A curve already kept is not offered again.
    m_rowKeepBtn = new QToolButton();
    m_rowKeepBtn->setText(u"Keep (+)"_s);
    m_rowKeepBtn->setStyleSheet(headerButtonCss);
    m_rowKeepBtn->setCursor(Qt::PointingHandCursor);
    m_rowKeepBtn->setToolTip(
            u"Keep this spectrum as a product in Session Data. "
            u"It stays in the row, and the next click on the slice adds another curve beside it."_s);
    if (row.controls)
        row.controls->addWidget(m_rowKeepBtn);
    QObject::connect(m_rowKeepBtn, &QToolButton::clicked, this, [this]() {
        // The live curve the row shows: the probe's is kept as it is, the region's goes
        // through the same path as Analyse Region.
        switch (this->rowKeepChoice().kind) {
        case sr::LiveKind::Probe:
            this->pinCurrentSpectrum();
            break;
        case sr::LiveKind::Region:
            this->keepLiveRegionSpectrum();
            break;
        case sr::LiveKind::None:
            break;
        }
    });

    // The selected region's live spectrum: the same actions as Tools ▸ Regions.
    m_rowRegionsBtn = new QToolButton();
    m_rowRegionsBtn->setText(u"Region ▾"_s);
    m_rowRegionsBtn->setStyleSheet(headerButtonCss);
    m_rowRegionsBtn->setPopupMode(QToolButton::InstantPopup);
    m_rowRegionsBtn->setCursor(Qt::PointingHandCursor);
    m_rowRegionsBtn->setToolTip(u"Keep the region's spectrum, keep every region's, or lay the other "
                                u"regions' spectra over it."_s);
    auto *regionMenu = new QMenu(m_rowRegionsBtn);
    m_rowRegionsBtn->setMenu(regionMenu);
    QObject::connect(regionMenu, &QMenu::aboutToShow, this, [this, regionMenu]() {
        regionMenu->clear();
        QAction *keep = regionMenu->addAction(u"Keep as product"_s);
        keep->setToolTip(u"Save this region's spectrum in Session Data with its statistics "
                         u"(the same as Analyse Region)."_s);
        QObject::connect(keep, &QAction::triggered, this, [this]() { this->keepLiveRegionSpectrum(); });
        if (m_actKeepAllRegionSpectra)
            regionMenu->addAction(m_actKeepAllRegionSpectra);
        if (m_actOverlayRegionSpectra)
            regionMenu->addAction(m_actOverlayRegionSpectra);
    });
    m_rowRegionsBtn->hide();
    if (row.controls)
        row.controls->addWidget(m_rowRegionsBtn);

    // The many-line fit is a tool with parameters: this switches it on (Tools ▸ Spectral ▸
    // Spectral Line Fit), and its parameters open in Inspector ▸ Parameters.
    m_rowFitLinesBtn = new QToolButton();
    m_rowFitLinesBtn->setText(u"Fit Lines…"_s);
    m_rowFitLinesBtn->setCheckable(true);
    m_rowFitLinesBtn->setStyleSheet(headerButtonCss);
    m_rowFitLinesBtn->setCursor(Qt::PointingHandCursor);
    m_rowFitLinesBtn->setToolTip(
            u"Fit 1 to 8 Gaussian or Lorentzian lines with a baseline to the selected spectrum "
            u"(Tools ▸ Spectral ▸ Spectral Line Fit). Parameters in Inspector ▸ Parameters."_s);
    if (row.controls)
        row.controls->addWidget(m_rowFitLinesBtn);
    QObject::connect(m_rowFitLinesBtn, &QToolButton::clicked, this, [this](bool on) {
        if (m_actLineFit)
            m_actLineFit->setChecked(on);
    });

    // Layered / Tabs.
    m_rowModeCombo = new QComboBox();
    for (const sr::Mode m : { sr::Mode::Layered, sr::Mode::Tabs })
        m_rowModeCombo->addItem(sr::modeLabel(m), int(m));
    m_rowModeCombo->setToolTip(
            u"Layered: the spectra that share a unit are drawn in one plot, one tab per unit. "
            u"Tabs: one plot per spectrum, each in its own tab. The plots share the spectral axis "
            u"and the channel cursor; spectra in another unit are never drawn on one value axis."_s);
    if (row.controls)
        row.controls->addWidget(m_rowModeCombo);
    QObject::connect(m_rowModeCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i >= 0)
            this->setSpectrumRowMode(static_cast<sr::Mode>(m_rowModeCombo->itemData(i).toInt()));
    });

    // Delete on the selected plot. The key acts while focus is in the row (a click on a plot
    // gives it to the row's frame), so it never takes the key from a text field elsewhere or from
    // Delete Region on the 2-D views.
    row.frame->setFocusPolicy(Qt::ClickFocus);
    for (const QKeySequence &key : { QKeySequence(QKeySequence::Delete), QKeySequence(Qt::Key_Backspace) }) {
        auto *del = new QShortcut(key, row.frame, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        QObject::connect(del, &QShortcut::activated, this, [this]() { this->deleteRowSelection(); });
    }

    QObject::connect(m_paneGrid, &PaneGrid::rowPressed, this, [this]() { this->selectSpectrumRow(); });
    QObject::connect(m_paneGrid, &PaneGrid::rowMaximiseToggled, this,
                     [this]() { this->setSpectrumRowMaximised(!m_paneGrid->rowMaximised()); });
    QObject::connect(m_paneGrid, &PaneGrid::rowCloseRequested, this,
                     [this]() { this->closeSpectrumRow(); });

    // The height is the user's: a drag of the divider is remembered, a resize of the window
    // keeps the share (the panes take the rest, always the same amount of height for the row).
    m_rowSaveTimer = new QTimer(this);
    m_rowSaveTimer->setSingleShot(true);
    m_rowSaveTimer->setInterval(400);
    QObject::connect(m_rowSaveTimer, &QTimer::timeout, this, [this]() { this->saveLayoutSettings(); });
    QObject::connect(m_gridSplitter, &QSplitter::splitterMoved, this, [this]() {
        if (!spectrumRowOpen() || m_paneGrid->rowMaximised())
            return;
        const QList<int> sz = m_gridSplitter->sizes();
        if (sz.size() != 2)
            return;
        m_rowFraction = sr::fractionAfterDrag(sz[1], sz[0] + sz[1], m_rowFraction);
        m_rowUserSized = true;   // the row keeps this height: the opening floor no longer applies
        // The ceiling holds during the drag, not only on the next resize: a row pulled past it
        // is brought back at once. (setSizes does not emit splitterMoved.)
        const int most = sr::rowHeightFor(sz[0] + sz[1], sr::kMaxFraction);
        if (sz[1] > most)
            m_gridSplitter->setSizes({ sz[0] + sz[1] - most, most });
        // One write when the drag rests, not one per pixel.
        m_rowSaveTimer->start();
    });
    m_gridSplitter->installEventFilter(this);

    // The channel cursor follows the slice.
    QObject::connect(ui->spinSlice, &QSpinBox::valueChanged, this,
                     [this](int v) { this->updateChannelCursors(v - 1); });
    m_rowBuilt = true;
}

// ── Opening, closing, laying out ─────────────────────────────────────────────

QStringList vtkWindowCube::spectrumOfferKeys() const
{
    QStringList keys;
    if (!m_spectrumLiveId.isEmpty() && m_rowSpectra.contains(m_spectrumLiveId))
        keys << u"probe-spectrum"_s;
    if (!m_regionLiveId.isEmpty() && m_rowSpectra.contains(m_regionLiveId))
        keys << u"region-spectrum"_s;
    return keys;
}

QList<visivo::resultrow::PlotOffer> vtkWindowCube::spectrumOffers()
{
    using visivo::resultrow::PlotOffer;
    QList<PlotOffer> offers;

    PlotOffer probe;
    probe.title = u"Spectrum at the probe"_s;
    probe.openKey = u"probe-spectrum"_s;
    probe.reason = ResultPlotRow::reasonOf(ui->actionExtractSpectrum, u"not available for this cube"_s);
    probe.open = [this]() {
        // The probe may be on with its spectrum taken out of the row: it comes back.
        if (!m_spectrumLiveId.isEmpty()) {
            this->addSpectrumToRow(m_spectrumLiveId);
        } else if (ui->actionExtractSpectrum->isChecked()) {
            // On, with no live spectrum to bring back: switching it off and on makes one.
            ui->actionExtractSpectrum->setChecked(false);
            ui->actionExtractSpectrum->setChecked(true);
        } else {
            ui->actionExtractSpectrum->setChecked(true);
        }
    };
    offers << probe;

    PlotOffer region;
    region.title = u"Spectrum of the selected region"_s;
    region.openKey = u"region-spectrum"_s;
    region.reason = m_regions.isEmpty() ? u"draw a region first"_s
            : !m_regions.selected() ? u"select a region first"_s
            : ResultPlotRow::reasonOf(m_actLiveRegionSpectra, u"not available for this cube"_s);
    region.open = [this]() {
        if (!m_regionLiveId.isEmpty())
            this->addSpectrumToRow(m_regionLiveId);
        else if (m_liveRegionSpectra)
            this->updateLiveRegionSpectrum(/*dragging=*/false);
        else
            this->setLiveRegionSpectra(true);
    };
    offers << region;
    return offers;
}

bool vtkWindowCube::addSpectrumToRow(const QString &id)
{
    if (!m_rowBuilt || !m_products1d.contains(id))
        return false;
    const bool isNew = !m_rowSpectra.contains(id);
    if (isNew)
        m_rowSpectra << id;
    const bool opening = !spectrumRowOpen();
    if (opening) {
        m_paneGrid->setRowVisible(true);
        this->applyRowHeight();
        // The splitter is laid out a moment later when the row has just been shown.
        QTimer::singleShot(0, this, [this]() { this->applyRowHeight(); });
    }
    // A spectrum that joins the row is the one on show: its own tab in Tabs, or the tab of the
    // plot it was layered into.
    this->rebuildSpectrumRow();
    if (isNew)
        this->syncRowTabs(id);
    if (opening)
        this->saveLayoutSettings();
    return true;
}

void vtkWindowCube::removeSpectrumFromRow(const QString &id, bool closeIfEmpty)
{
    if (!m_rowSpectra.removeAll(id))
        return;
    if (m_rowSpectra.isEmpty() && !closeIfEmpty)
        return;   // the caller adds the next one, and the row stays at its height
    this->rebuildSpectrumRow();
}

void vtkWindowCube::closeSpectrumRowIfEmpty()
{
    if (m_rowSpectra.isEmpty() && spectrumRowOpen())
        this->closeSpectrumRow();
}

void vtkWindowCube::closeSpectrumRow()
{
    if (!m_rowBuilt)
        return;
    const bool wasOpen = spectrumRowOpen();
    const QSignalBlocker tabsQuiet(m_rowTabs);
    m_rowSpectra.clear();
    // Let go of every plot and the curves in them: a closed row holds nothing.
    while (!m_rowPlots.isEmpty()) {
        RowPlot p = m_rowPlots.takeLast();
        if (p.view) {
            p.view->setLinkedAxisSignals(false);
            p.view->updateSpectrumPlot({}, {}, QString(), /*live=*/false);
            p.view->setOverlaySpectra({});
            if (m_rowTabs)
                m_rowTabs->removeTab(m_rowTabs->indexOf(p.view));
            p.view->setParent(nullptr);
            p.view->deleteLater();
        }
    }
    this->setSpectrumRowMaximised(false);   // a maximised row gives the grid back, and Esc its state
    m_paneGrid->setRowVisible(false);
    m_rowUserSized = false;   // it opens at its own height again
    const bool wasSelected = m_rowSelected;
    m_rowSelected = false;
    m_rowFocusPlot = 0;
    refreshPaneActiveStyles();
    this->syncSessionTreeToActivePane();   // off the row's spectrum, back on the active pane's row
    // The panes are all there is again: the tools that act on them (Extract Spectrum on the 2D
    // Slice) are available again, whichever pane was selected before the row took the focus.
    this->applyMomentToolGate();
    if (wasSelected || m_spectrumTarget)
        this->updateSpectrumTarget();
    if (wasOpen)
        this->saveLayoutSettings();
}

void vtkWindowCube::setSpectrumRowMaximised(bool on)
{
    if (!m_rowBuilt || on == m_paneGrid->rowMaximised())
        return;
    m_paneGrid->setRowMaximised(on);
    if (!on) {
        // The splitter had given the row everything: back to the share the user left it at, now
        // and once the grid has been laid out again.
        this->applyRowHeight();
        QTimer::singleShot(0, this, [this]() { this->applyRowHeight(); });
    }
    // The panes are hidden while the row is maximised and back when it is not: the tools that
    // need them follow (a tool armed on a hidden pane survives, like under a maximised pane).
    this->applyMomentToolGate();
    if (m_escRestoreShortcut)
        m_escRestoreShortcut->setEnabled(m_paneGrid->rowMaximised() || m_maximizedPane >= 0
                                         || anyTool2dArmed() || anyTool3dArmed() || lassoSuspended());
}

void vtkWindowCube::applyRowHeight(int gridHeight)
{
    if (!m_gridSplitter || !spectrumRowOpen() || m_paneGrid->rowMaximised())
        return;
    const int total = (gridHeight >= 0 ? gridHeight : m_gridSplitter->height())
            - m_gridSplitter->handleWidth();
    // The row opens tall enough for a plot to show a readable curve: its own header, the hint
    // line, the tab bar when there is one, and the plot with the title and axes around its
    // curve. A row the user dragged keeps the height they gave it (down to the common floor);
    // the plot scrolls then.
    int floor = sr::kMinRowHeight;
    if (!m_rowUserSized && !m_rowPlots.isEmpty() && m_rowPlots[0].view) {
        const int hint = m_rowHint && !m_rowHint->isHidden() ? m_rowHint->sizeHint().height() : 0;
        const int tabBar = m_rowTabs && m_rowTabs->tabBar()->isVisibleTo(m_rowTabs)
                ? m_rowTabs->tabBar()->sizeHint().height()
                : 0;
        const int chrome = m_rowPlots[0].view->compactChromeHeight();
        floor = sr::rowFloorFor(PaneGrid::kHeaderHeight, hint + tabBar, chrome, sr::kLonePlotHeight);
    }
    const int h = sr::rowHeightFor(total, m_rowFraction, floor);
    if (h <= 0)
        return;
    const QList<int> now = m_gridSplitter->sizes();
    if (now.size() == 2 && now[1] == h && now[0] + now[1] == total)
        return;
    m_gridSplitter->setSizes({ total - h, h });
}

QList<sr::Curve> vtkWindowCube::spectrumRowCurves() const
{
    // A spectrum with no spectral label is on the cube's own axis; one with no unit in its value
    // title ("Mean value" of a region) is in the cube's own unit. A product recorded in another
    // unit (a spectrum pinned before the display unit was switched) keeps its own.
    const QString cubeAxis = this->spectralAxisTitle();
    const QString cubeUnit = sr::unitOfAxisTitle(this->intensityAxisLabel());
    QList<sr::Curve> out;
    for (const QString &id : m_rowSpectra) {
        const auto it = m_products1d.constFind(id);
        if (it == m_products1d.constEnd())
            continue;
        sr::Curve c;
        c.id = id;
        c.x = sr::curveX(it->xLabel, cubeAxis);
        c.y = sr::curveY(it->unit, it->yLabel, cubeUnit);
        c.live = (id == m_spectrumLiveId) || (id == m_regionLiveId);
        c.label = it->label;
        // As written, for the name of a unit group's tab: the recorded unit, else the value
        // title's, else the cube's own.
        c.unit = !it->unit.isEmpty() ? it->unit : sr::writtenUnitOfAxisTitle(it->yLabel);
        if (c.unit.isEmpty())
            c.unit = sr::writtenUnitOfAxisTitle(this->intensityAxisLabel());
        out.push_back(c);
    }
    return out;
}

QString vtkWindowCube::currentRowAxisKey() const
{
    return sr::axisKey(this->spectralAxisTitle(), this->spectralAxisDescriptor().unit);
}

void vtkWindowCube::rebuildSpectrumRow()
{
    if (!m_rowBuilt || !m_rowTracks)
        return;
    // A product that is gone has nothing to show (a row never keeps one: it would hold its curve).
    m_rowSpectra.erase(std::remove_if(m_rowSpectra.begin(), m_rowSpectra.end(),
                                      [this](const QString &id) { return !m_products1d.contains(id); }),
                       m_rowSpectra.end());
    if (m_rowSpectra.isEmpty()) {
        this->closeSpectrumRow();
        return;
    }
    const QList<sr::Curve> curves = this->spectrumRowCurves();
    const QList<QList<int>> groups = sr::plotGroups(curves, m_rowMode);
    m_rowAxisKey = this->currentRowAxisKey();
    // Tabs come and go below without the row taking the selection: which tab is on show is
    // settled at the end (syncRowTabs), and only a click on a tab selects the row.
    const QSignalBlocker tabsQuiet(m_rowTabs);
    // The plot that has the focus, by its curve: a tab removed before it shifts the indices.
    const QString focusedId = m_rowPlots.isEmpty()
            ? QString()
            : m_rowPlots[std::clamp(m_rowFocusPlot, 0, int(m_rowPlots.size()) - 1)].primary;

    while (m_rowPlots.size() < groups.size()) {
        ProfileWidget *v = this->createSpectrumView(QString(), QString());
        v->setLinkedAxisSignals(true);
        v->setKeepZoomOnUpdate(true);   // a live curve replaces its data, not the user's zoom
        // One spectral axis: dragging or zooming a plot moves the others on the same axis.
        QObject::connect(v, &ProfileWidget::xRangeChanged, this,
                         [this, view = QPointer<ProfileWidget>(v)](double lo, double hi) {
                             if (m_rowSyncingX || !view)
                                 return;
                             QString key;
                             for (const RowPlot &p : std::as_const(m_rowPlots))
                                 if (p.view == view)
                                     key = p.xKey;
                             m_rowSyncingX = true;
                             for (const RowPlot &p : std::as_const(m_rowPlots))
                                 if (p.view && p.view != view && p.xKey == key)
                                     p.view->setSpectrumXRange(lo, hi);
                             m_rowSyncingX = false;
                         });
        QObject::connect(v, &ProfileWidget::channelPicked, this,
                         [this](double value) { this->onRowChannelPicked(value); });
        // Right-click on a curve: Close / Remove from Session, as on the 2-D row's tabs.
        QObject::connect(v, &ProfileWidget::curveMenuRequested, this,
                         [this, view = QPointer<ProfileWidget>(v)](const QPoint &global, const QString &id) {
                             for (int i = 0; i < m_rowPlots.size(); ++i)
                                 if (m_rowPlots[i].view == view)
                                     this->showRowCurveMenu(i, global, id);
                         });
        // The tab widget shows and hides the page: the plot never shows itself while hidden.
        v->setShownByHost(true);
        m_rowTabs->addTab(v, QString());
        RowPlot p;
        p.view = v;
        m_rowPlots.push_back(p);
    }
    while (m_rowPlots.size() > groups.size()) {
        RowPlot p = m_rowPlots.takeLast();
        if (p.view) {
            p.view->setLinkedAxisSignals(false);
            p.view->updateSpectrumPlot({}, {}, QString(), /*live=*/false);   // frees its curve
            p.view->setOverlaySpectra({});
            m_rowTabs->removeTab(m_rowTabs->indexOf(p.view));
            p.view->setParent(nullptr);
            p.view->deleteLater();
        }
    }
    for (int g = 0; g < groups.size(); ++g) {
        RowPlot &p = m_rowPlots[g];
        const int primaryAt = sr::primaryOfGroup(curves, groups[g]);
        const QStringList previousIds = p.ids;
        const QString previousPrimary = p.primary;
        const QString previousX = p.xKey;
        p.primary = curves[groups[g][primaryAt]].id;
        p.xKey = curves[groups[g][primaryAt]].x;
        // The main curve first, then the ones laid over it in the order they were added.
        p.ids = { p.primary };
        for (int k = 0; k < groups[g].size(); ++k)
            if (k != primaryAt)
                p.ids << curves[groups[g][k]].id;
        if (!p.view)
            continue;
        p.view->setPrimaryTag(p.primary);   // what a right-click on its main curve answers with
        // Other curves in the plot: the zoom of the old set does not fit them.
        QStringList was = previousIds, now = p.ids;
        was.sort();
        now.sort();
        if (was != now || previousPrimary != p.primary || previousX != p.xKey)
            p.view->forgetUserZoom();   // (another x axis: the old range is in other units)
        this->loadSpectrumView(p.view, p.primary);
        this->applyRowOverlays(p);
    }
    this->applyRowPlotStyles();
    m_rowFocusPlot = sr::focusPlotOf(sr::plotSignatures(curves, groups), focusedId, m_rowFocusPlot);
    this->syncRowTabs();
    // Loading a plot gives it its product's label as the meta line: the live ones say more.
    this->updateLiveSpectrumHeader();
    this->updateLiveRegionHeader();
    this->syncRowChrome();
    this->applyRowHeight();   // the floor depends on the plots (a lone plot with its chrome)
    this->updateChannelCursors();
    this->updateSpectrumTarget();
}

void vtkWindowCube::zoomRowPlotUnder(const QWheelEvent *wheel)
{
    // A plain wheel step that reached the row but not a plot's axis area (its margin, a gap, the
    // scroll area): zoom the plot under the pointer, or the nearest one. The row itself is never
    // scrolled by it.
    const QPoint global = wheel->globalPosition().toPoint();
    ProfileWidget *target = nullptr;
    int nearest = std::numeric_limits<int>::max();
    for (const RowPlot &p : std::as_const(m_rowPlots)) {
        if (!p.view)
            continue;
        const QPoint local = p.view->mapFromGlobal(global);
        const int away = p.view->rect().contains(local)
                ? 0
                : std::min(std::abs(local.y() - p.view->rect().top()),
                           std::abs(local.y() - p.view->rect().bottom()));
        if (away < nearest) {
            nearest = away;
            target = p.view;
        }
    }
    if (target)
        target->zoomWheelAt(global, wheel->angleDelta(), wheel->modifiers());
}

void vtkWindowCube::applyRowPlotStyles()
{
    // One plot is on show at a time, so each has the room of a lone plot: its usual look, its
    // own header (which shortens by itself while the row is short) and a least height under
    // which the row scrolls instead of squashing it.
    for (const RowPlot &p : std::as_const(m_rowPlots)) {
        if (!p.view)
            continue;
        p.view->setStackedStyle(/*stacked=*/false, /*showXAxis=*/true);
        p.view->setChromeMode(ProfileWidget::ChromeMode::Auto);
        p.view->setMinimumHeight(p.view->compactChromeHeight() + sr::kMinLonePlotHeight);
    }
}

void vtkWindowCube::syncRowTabs(const QString &focusId)
{
    if (!m_rowTabs)
        return;
    const QList<sr::Curve> curves = this->spectrumRowCurves();
    const QList<QList<int>> groups = sr::plotGroups(curves, m_rowMode);
    // The tabs are in the order of the plots; a plot of the row that the curves no longer make
    // (a row being laid out) keeps its old name until the next pass.
    const QSignalBlocker block(m_rowTabs);
    m_rowTabTitles = sr::tabTitles(curves, groups, m_rowMode);
    for (int i = 0; i < m_rowPlots.size() && i < groups.size(); ++i) {
        const int tab = m_rowTabs->indexOf(m_rowPlots[i].view);
        if (tab >= 0)
            m_rowTabs->setTabText(tab, m_rowTabTitles.at(i));
    }
    // A tab bar over a lone plot says nothing, except in Tabs, where it shows the spectrum's tab.
    m_rowTabs->setTabBarAutoHide(m_rowMode == sr::Mode::Layered);
    if (m_rowPlots.isEmpty())
        return;
    if (!focusId.isEmpty())
        for (int i = 0; i < m_rowPlots.size(); ++i)
            if (m_rowPlots[i].ids.contains(focusId)) {
                m_rowFocusPlot = i;
                break;
            }
    m_rowFocusPlot = std::clamp(m_rowFocusPlot, 0, int(m_rowPlots.size()) - 1);
    if (m_rowPlots[m_rowFocusPlot].view)
        m_rowTabs->setCurrentWidget(m_rowPlots[m_rowFocusPlot].view);
}

void vtkWindowCube::closeRowTab(int plot)
{
    // The tab's close button: what its plot draws leaves the row (a kept spectrum stays in
    // Session Data), and the row closes with its last curve.
    if (plot < 0 || plot >= m_rowPlots.size())
        return;
    for (const QString &id : m_rowPlots[plot].ids)
        m_rowSpectra.removeAll(id);
    this->rebuildSpectrumRow();
}

void vtkWindowCube::applyRowOverlays(const RowPlot &plot)
{
    if (!plot.view)
        return;
    QVector<ProfileWidget::OverlayCurve> curves;
    QString name;
    QColor colour;
    auto labelOf = [this](const QString &id) { return m_products1d.value(id).label; };
    auto colourOf = [this](const QString &id) {
        return QColor(sr::curveColour(int(std::max<qsizetype>(0, m_rowSpectra.indexOf(id)))));
    };
    if (plot.ids.size() > 1) {
        name = labelOf(plot.primary);
        colour = colourOf(plot.primary);
        for (int k = 1; k < plot.ids.size(); ++k) {
            const auto it = m_products1d.constFind(plot.ids[k]);
            if (it == m_products1d.constEnd())
                continue;
            ProfileWidget::OverlayCurve c;
            c.name = it->label;
            c.tag = plot.ids[k];
            c.colour = colourOf(plot.ids[k]);
            c.key = it->key;
            c.values = it->values;
            curves.push_back(std::move(c));
        }
    }
    // The other regions' live spectra, when that setting is on and this plot draws the live one.
    if (!m_regionLiveId.isEmpty() && plot.primary == m_regionLiveId) {
        QVector<ProfileWidget::OverlayCurve> extra;
        QString extraName;
        QColor extraColour;
        if (this->liveRegionOverlayCurves(&extra, &extraName, &extraColour)) {
            name = extraName;
            colour = extraColour;
            curves += extra;
        }
    }
    if (curves.isEmpty()) {
        if (plot.view->overlaySpectrumCount() > 0)
            plot.view->setOverlaySpectra({});
        return;
    }
    plot.view->setOverlaySpectra(curves, name, colour);
}

void vtkWindowCube::refreshSpectrumRowCurve(const QString &id)
{
    // A live update, or a unit that changed, for one spectrum of the row: the plots are laid out
    // again only when the grouping changed; otherwise just that plot's data moves.
    if (!spectrumRowOpen() || id.isEmpty() || !m_rowSpectra.contains(id))
        return;
    const QList<sr::Curve> curves = this->spectrumRowCurves();
    const QList<QList<int>> groups = sr::plotGroups(curves, m_rowMode);
    // What is on screen against what the curves would make now. The x axis is part of it: a live
    // curve drawn again on another spectral axis is the same product on a different axis, and
    // the channel cursor and the shared x range are tied to it.
    QList<sr::PlotSig> onScreen;
    for (const RowPlot &p : std::as_const(m_rowPlots))
        onScreen << sr::PlotSig{ p.ids, p.primary, p.xKey };
    if (!sr::layoutMatches(onScreen, sr::plotSignatures(curves, groups))) {
        this->rebuildSpectrumRow();
        return;
    }
    const auto it = m_products1d.constFind(id);
    if (it == m_products1d.constEnd())
        return;
    for (const RowPlot &p : std::as_const(m_rowPlots)) {
        if (!p.view || !p.ids.contains(id))
            continue;
        if (p.primary == id) {
            p.view->setSpectrumAxisLabels(it->xLabel, it->yLabel);
            // The pixel first: another line of sight starts from the full range, the same one
            // keeps the user's zoom while its curve is replaced.
            p.view->setSpectrumContext(it->source.isEmpty() ? this->filepath : it->source, it->pixelX,
                                       it->pixelY, it->position);
            p.view->updateSpectrumPlot(it->key, it->values, it->label, /*live=*/true);
        }
        this->applyRowOverlays(p);
    }
    // A live spectrum's name may have changed; a hover that changes no tab's title (the usual
    // one) does not touch the tabs.
    if (sr::tabTitles(curves, groups, m_rowMode) != m_rowTabTitles)
        this->syncRowTabs();
    this->syncRowChrome();
}

void vtkWindowCube::setSpectrumRowMode(sr::Mode mode)
{
    if (mode == m_rowMode)
        return;
    m_rowMode = mode;
    this->syncRowChrome();
    if (spectrumRowOpen())
        this->rebuildSpectrumRow();
    this->saveLayoutSettings();
}

sr::KeepChoice vtkWindowCube::rowKeepChoice() const
{
    // Which live curve the selected plot draws as its main one (a kept one is None).
    sr::LiveKind selected = sr::LiveKind::None;
    if (m_rowSelected && !m_rowPlots.isEmpty()) {
        const QString &primary = m_rowPlots[std::clamp(m_rowFocusPlot, 0, int(m_rowPlots.size()) - 1)].primary;
        selected = !m_spectrumLiveId.isEmpty() && primary == m_spectrumLiveId ? sr::LiveKind::Probe
                : !m_regionLiveId.isEmpty() && primary == m_regionLiveId ? sr::LiveKind::Region
                                                                         : sr::LiveKind::None;
    }
    const bool probeInRow = !m_spectrumLiveId.isEmpty() && m_rowSpectra.contains(m_spectrumLiveId);
    const bool regionInRow = !m_regionLiveId.isEmpty() && m_rowSpectra.contains(m_regionLiveId);
    // The probe's curve is in memory (already rescaled after a unit switch), so it can be kept
    // at once, unless it is kept already. The region's is not offered again while a product of
    // this very spectrum is there.
    const bool regionOpen = m_regionLiveRegionId >= 0 && m_regions.find(m_regionLiveRegionId);
    return sr::keepChoice(selected, probeInRow,
                          !m_lastProbeValues.isEmpty() && !this->probeCurveKept(), regionInRow,
                          regionOpen && !this->liveRegionSpectrumKept());
}

void vtkWindowCube::syncRowChrome()
{
    if (!m_rowBuilt)
        return;
    if (m_rowModeCombo) {
        const QSignalBlocker block(m_rowModeCombo);
        m_rowModeCombo->setCurrentIndex(m_rowModeCombo->findData(int(m_rowMode)));
    }
    // Keep (+) keeps the live curve the row shows: the probe's as a spectrum, the region's like
    // Analyse Region. Off when the row holds only kept curves.
    if (m_rowKeepBtn) {
        const sr::KeepChoice keep = this->rowKeepChoice();
        m_rowKeepBtn->setEnabled(keep.enabled());
        m_rowKeepBtn->setToolTip(
                keep.kind == sr::LiveKind::Region
                        ? u"Keep this region's spectrum as a product in Session Data, with its "
                          u"statistics (the same as Analyse Region). It stays in the row."_s
                : keep.kind == sr::LiveKind::Probe
                        ? u"Keep this spectrum as a product in Session Data. It stays in the "
                          u"row, and the next click on the slice adds another curve beside it."_s
                : (!this->keptProbeSpectrumLabel().isEmpty() && !m_spectrumLiveId.isEmpty()
                   && m_rowSpectra.contains(m_spectrumLiveId))
                        ? u"Already kept as %1."_s.arg(this->keptProbeSpectrumLabel())
                : (!this->keptRegionSpectrumLabel().isEmpty() && !m_regionLiveId.isEmpty()
                   && m_rowSpectra.contains(m_regionLiveId))
                        ? u"Already kept as %1."_s.arg(this->keptRegionSpectrumLabel())
                        : u"Keep a live spectrum as a product in Session Data. Probe a pixel "
                          u"(Extract Spectrum) or select a region first."_s);
    }
    if (m_rowRegionsBtn)
        m_rowRegionsBtn->setVisible(!m_regionLiveId.isEmpty() && m_rowSpectra.contains(m_regionLiveId));
    if (m_rowFitLinesBtn && m_actLineFit) {
        const QSignalBlocker block(m_rowFitLinesBtn);
        m_rowFitLinesBtn->setChecked(m_actLineFit->isChecked());
    }
    if (m_rowHint) {
        sr::LiveKind only = sr::LiveKind::None;
        if (m_rowSpectra.size() == 1)
            only = m_rowSpectra.first() == m_spectrumLiveId ? sr::LiveKind::Probe
                    : m_rowSpectra.first() == m_regionLiveId ? sr::LiveKind::Region
                                                             : sr::LiveKind::None;
        const QString hint = sr::keepHint(int(m_rowSpectra.size()), only);
        m_rowHint->setText(hint);
        m_rowHint->setVisible(!hint.isEmpty());
    }
    const PaneGrid::Slot &row = m_paneGrid->row();
    if (!row.qualifier)
        return;
    QStringList bits;
    bits << (m_rowSpectra.size() == 1 ? u"1 spectrum"_s : u"%1 spectra"_s.arg(m_rowSpectra.size()));
    if (sr::tabbedByUnits(this->spectrumRowCurves(), m_rowMode))
        bits << u"tabs by unit"_s;
    // The same strings as a pane's header (the pixel, live / pinned / saved as, the region's
    // full-resolution or preview state).
    if (!m_spectrumLiveId.isEmpty() && m_rowSpectra.contains(m_spectrumLiveId))
        bits << this->liveSpectrumQualifier();
    if (!m_regionLiveId.isEmpty() && m_rowSpectra.contains(m_regionLiveId))
        bits << this->liveRegionQualifier();
    row.qualifier->setText(bits.join(u"  ·  "_s));
}

void vtkWindowCube::deleteRowSelection()
{
    QString pid;
    if (!spectrumRowOpen() || !m_rowSelected || !this->rowInspectorTarget(&pid, /*selected=*/true)
        || pid.isEmpty() || !m_products1d.contains(pid))
        return;
    if (pid == m_spectrumLiveId || pid == m_regionLiveId) {
        this->removeSpectrumFromRow(pid);   // a live curve belongs to its tool: it only closes
        return;
    }
    if (SessionDataTree *tree = m_workspaceChrome ? m_workspaceChrome->sessionTree() : nullptr)
        tree->requestRemoval({ pid });
}

void vtkWindowCube::showRowCurveMenu(int plot, const QPoint &globalPos, const QString &productId)
{
    // A right-click on a curve of the row. The curve is the one under the cursor (the plot's main
    // one when the click is on the plot, not on a curve); an overlay the plot does not know as a
    // product (a comparison curve, another region's live one) has no menu.
    if (plot < 0 || plot >= m_rowPlots.size() || productId.isEmpty() || !m_products1d.contains(productId))
        return;
    this->selectSpectrumRow(plot);
    const bool live = productId == m_spectrumLiveId || productId == m_regionLiveId;
    const QString label = m_products1d.value(productId).label;
    QMenu menu;
    menu.addAction(label.isEmpty() ? productId : label)->setEnabled(false);
    // The row's own path, the same as unticking it in Spectra ▾: the plot lets go of the curve
    // and the row closes with its last one. A kept spectrum stays in Session Data.
    // "Close" as on the 2-D results row's tabs.
    QAction *close = menu.addAction(u"Close"_s);
    close->setToolTip(live ? u"Take the live spectrum out of the row; Spectra ▾ ▸ Open a spectrum "
                             u"brings it back."_s
                           : u"Take it out of the row. It stays in Session Data."_s);
    QObject::connect(close, &QAction::triggered, this,
                     [this, productId]() { this->removeSpectrumFromRow(productId); });
    // Save the curve under the cursor, whichever it is (a stack included).
    this->appendSpectrumSaveActions(menu, productId);
    // A kept spectrum can also go from the session, as from the Session Data row: its client
    // arrays and what the backend holds for it are released. A live one belongs to its tool.
    if (!live)
        this->appendSessionRemoveAction(menu, productId);
    menu.exec(globalPos);
}

// ── The row as the selected pane ─────────────────────────────────────────────

void vtkWindowCube::selectSpectrumRow(int plot)
{
    if (!spectrumRowOpen())
        return;
    if (plot >= 0 && plot < m_rowPlots.size()) {
        m_rowFocusPlot = plot;
        // The plot selected is the one on show (a click on a plot is already on it).
        if (m_rowTabs && m_rowPlots[plot].view && m_rowTabs->currentWidget() != m_rowPlots[plot].view) {
            const QSignalBlocker block(m_rowTabs);
            m_rowTabs->setCurrentWidget(m_rowPlots[plot].view);
        }
    }
    m_rowSelected = true;
    if (const PaneGrid::Slot &row = m_paneGrid->row(); row.frame)
        row.frame->setFocus(Qt::MouseFocusReason);   // so Delete acts on this plot
    refreshPaneActiveStyles();
    // The tree (and its Provenance) on the plot's spectrum.
    m_rowFollow.forget();   // back on a pane, the tree follows it again
    if (QString pid; this->rowInspectorTarget(&pid, /*selected=*/true) && !pid.isEmpty())
        this->selectSessionSpectrum(pid);
    this->updateSpectrumTarget();
}

bool vtkWindowCube::selectSpectrumInRow(const QString &id)
{
    if (!spectrumRowOpen() || !m_rowSpectra.contains(id))
        return false;
    for (int i = 0; i < m_rowPlots.size(); ++i)
        if (m_rowPlots[i].ids.contains(id)) {
            this->selectSpectrumRow(i);
            return true;
        }
    return false;
}

ProfileWidget *vtkWindowCube::rowInspectorTarget(QString *productId, bool selected) const
{
    if (!spectrumRowOpen() || m_rowPlots.isEmpty())
        return nullptr;
    int at = -1;
    if (selected) {
        at = std::clamp(m_rowFocusPlot, 0, int(m_rowPlots.size()) - 1);
    } else {
        // A running tool's live spectrum, whichever plot draws it.
        for (const QString &live : { m_spectrumLiveId, m_regionLiveId }) {
            if (live.isEmpty())
                continue;
            for (int i = 0; i < m_rowPlots.size() && at < 0; ++i)
                if (m_rowPlots[i].ids.contains(live))
                    at = i;
            if (at >= 0)
                break;
        }
    }
    if (at < 0 || !m_rowPlots[at].view)
        return nullptr;
    if (productId)
        *productId = m_rowPlots[at].primary;
    return m_rowPlots[at].view;
}

QString vtkWindowCube::spectrumProductOf(const ProfileWidget *view) const
{
    if (!view)
        return {};
    for (int i = 0; i < 4; ++i)
        if (m_paneSpectra[i] == view)
            return m_slots[i].view.productId;
    for (const RowPlot &p : m_rowPlots)
        if (p.view == view)
            return p.primary;
    return {};
}

// ── The channel cursor ───────────────────────────────────────────────────────

void vtkWindowCube::updateChannelCursors(int channel)
{
    if (channel < 0)
        channel = m_displayedSliceIndex >= 0 ? m_displayedSliceIndex : ui->spinSlice->value() - 1;
    bool ok = false;
    // The spin box is 1-based, the spectral axis wants a dataset voxel index.
    const double value = channel >= 0 ? this->spectralAxisValue(channel, &ok) : 0.0;
    const double none = std::numeric_limits<double>::quiet_NaN();
    if (this->probePlotWidget)
        this->probePlotWidget->setSpectrumCurrentChannel(ok ? value : none);
    if (!spectrumRowOpen())
        return;
    const QString cubeAxis = this->spectralAxisTitle();
    for (const RowPlot &p : std::as_const(m_rowPlots)) {
        if (!p.view)
            continue;
        double at = none;
        if (p.xKey == cubeAxis) {
            if (ok)
                at = value;
        } else if (channel >= 0) {
            // A spectrum kept on another axis (before the axis was switched) has one key per
            // channel: the cursor stands where that channel is on ITS axis.
            const auto it = m_products1d.constFind(p.primary);
            if (it != m_products1d.constEnd() && it->key.size() == ui->spinSlice->maximum()
                && channel < it->key.size())
                at = it->key[channel];
        }
        p.view->setSpectrumCurrentChannel(at);
    }
}

void vtkWindowCube::onRowChannelPicked(double spectralValue)
{
    // A click on a plot on the cube's own spectral axis moves the slice to the channel under it.
    const auto *from = qobject_cast<ProfileWidget *>(sender());
    const int channels = ui->spinSlice->maximum();
    for (const RowPlot &p : std::as_const(m_rowPlots)) {
        if (p.view != from || p.xKey == this->spectralAxisTitle())
            continue;
        // A spectrum kept on another axis: the channel is the one whose key is nearest.
        const auto it = m_products1d.constFind(p.primary);
        if (it == m_products1d.constEnd() || it->key.size() != channels)
            return;
        const int at = sr::nearestIndex(it->key, spectralValue);
        if (at >= 0 && ui->spinSlice->value() != at + 1)
            ui->spinSlice->setValue(at + 1);
        return;
    }
    int best = -1;
    double bestDistance = std::numeric_limits<double>::infinity();
    for (int c = 0; c < channels; ++c) {
        bool ok = false;
        const double v = this->spectralAxisValue(c, &ok);
        if (!ok)
            return;   // the axis has no physical values: nothing to compare the click with
        const double d = std::abs(v - spectralValue);
        if (d < bestDistance) {
            bestDistance = d;
            best = c;
        }
    }
    if (best >= 0 && ui->spinSlice->value() != best + 1)
        ui->spinSlice->setValue(best + 1);
}

void vtkWindowCube::repushRowSpectralContext()
{
    // The rest frequency arrived (or changed): the plots on the cube's own axis take it.
    const QString cubeAxis = this->spectralAxisTitle();
    for (const RowPlot &p : std::as_const(m_rowPlots)) {
        if (!p.view)
            continue;
        if (p.xKey == cubeAxis)
            this->pushSpectralAxisContext(p.view);
        else
            p.view->setSpectralAxisContext(QString(), QString(), 0.0);
    }
}

// ── The saved layout ─────────────────────────────────────────────────────────

sr::State vtkWindowCube::spectrumRowState() const
{
    sr::State s;
    s.open = spectrumRowOpen();
    s.fraction = m_rowFraction;
    s.mode = m_rowMode;
    return s;
}

void vtkWindowCube::applySpectrumRowState(const sr::State &state)
{
    // The height and the way it draws come back at once. Whether it was open does not open an
    // empty row (the spectra are products of a session and are not saved): the row opens when
    // the first spectrum arrives, at that height; a window that already has spectra opens it.
    m_rowFraction = sr::sanitisedFraction(state.fraction);
    m_rowMode = state.mode;
    this->syncRowChrome();
    if (state.open && !m_rowSpectra.isEmpty() && !spectrumRowOpen() && m_rowBuilt) {
        m_paneGrid->setRowVisible(true);
        this->applyRowHeight();
        this->rebuildSpectrumRow();
    } else if (spectrumRowOpen()) {
        this->applyRowHeight();
        this->rebuildSpectrumRow();
    }
}

void vtkWindowCube::appendSpectrumSaveActions(QMenu &menu, const QString &productId)
{
    if (!m_products1d.contains(productId))
        return;
    menu.addSeparator();
    for (const bool fits : { true, false }) {
        QAction *save = menu.addAction(fits ? u"Save as FITS (1-D)…"_s : u"Save as CSV…"_s);
        QObject::connect(save, &QAction::triggered, this,
                         [this, productId, fits]() { this->saveSpectrumProductAs(productId, fits); });
    }
}

void vtkWindowCube::saveSpectrumProductAs(const QString &productId, bool fits)
{
    const auto it = m_products1d.constFind(productId);
    if (it == m_products1d.constEnd())
        return;
    visivo::spectrumsave::Curve curve;   // a copy: the dialog runs a nested event loop
    curve.key = it->key;
    curve.values = it->values;
    curve.xLabel = it->xLabel;
    curve.yLabel = it->yLabel;
    curve.px = it->pixelX;
    curve.py = it->pixelY;
    curve.wcsLabel = it->position;
    curve.datasetLabel = it->source.isEmpty() ? this->filepath : it->source;
    visivo::spectrumsave::saveCurve(this, fits, curve);
}
