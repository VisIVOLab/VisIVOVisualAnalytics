// vtkWindowCatalogue3D_Remote.cpp
// A VBT point table drawn on the backend (issue #83): the render mode
// (Auto / Local / Remote), the streamed view beside the local one, and the
// view's state sent to the backend's point session (app/render_session/points.py).

#include "vtkWindowCatalogue3D.h"
#include "Bar3dPlacement.h"
#include "CubeViewportGeometry.h"
#include "RenderBackground.h"
#include <QOpenGLWidget>
#include "theme/DockWidgets.h"
#include "WorkspaceChrome.h"
#include "ParticleSplatDefaults.h"
#include "ui_vtkWindowCatalogue3D.h"

#include "BackendLocality.h"
#include "app/BackendTaskFollow.h"
#include "RaytraceOutput.h"
#include "SnapshotMovie.h"
#include "ParticleLightReport.h"
#include "RaytraceSettingsPanel.h"
#include "RaytraceViewport.h"
#include "RemotePointStyle.h"
#include "RemotePointView.h"
#include "RemoteRenderWidget.h"
#include "LUTCustomizerDialog.h"
#include "SaveViewDialog.h"
#include "ColourBarColumn.h"
#include "ColourBarLayout.h"
#include "RaytraceOverlay.h"
#include "VolumeColorbar.h"
#include "Catalogue3DParser.h"
#include "ColorMaps.h"
#include "ColourBarTicks.h"
#include "app/PointTableDisplay.h"
#include "LutScale.h"

#include <QActionGroup>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFontInfo>
#include <QFontMetrics>
#include <QPainter>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QMenu>
#include <QSlider>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTableView>

#include <algorithm>
#include <utility>
#include <initializer_list>
#include <cmath>

#include <vtkCamera.h>
#include <vtkCubeAxesActor.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkColorTransferFunction.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkFloatArray.h>
#include <vtkImageData.h>
#include <vtkPointData.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkRenderer.h>

using namespace Qt::Literals::StringLiterals;

void vtkWindowCatalogue3D::setupRemoteRendering()
{
    // The local view and the streamed one, in the place the local one had.
    auto *layout = ui->vtk->parentWidget() ? ui->vtk->parentWidget()->layout() : nullptr;
    if (!layout)
        return;
    this->m_viewHome = ui->vtk->parentWidget();   // where a pane grid gives the view back
    this->m_renderStack = new QStackedWidget(ui->vtk->parentWidget());
    layout->replaceWidget(ui->vtk, this->m_renderStack);
    this->m_renderStack->addWidget(ui->vtk);
    this->m_remoteWidget = new RemoteRenderWidget(this->m_renderStack);
    this->m_renderStack->addWidget(this->m_remoteWidget);
    // A double-click on a marker selects it there too (eventFilter).
    this->m_remoteWidget->installEventFilter(this);
    // A pane the layout hides stops streaming (onRenderStackVisibility).
    this->m_renderStack->installEventFilter(this);

    // The strip beside whichever view shows holds the colour bar, as in the cube
    // viewer: the bar is never over the data (#682).
    // The view keeps the whole pane; the bars stand on an opaque plate over it, right of the
    // box's framed area, and slide to the pane's edge when a zoom or a pan brings the data up
    // to them (#846). The local page's camera is read from the client's renderer, the streamed
    // page's from the backend (RemotePointView::cameraRead); a ray-traced page, or a streamed
    // one the backend gave no camera for, keeps the bars beside the view.
    this->m_barColumn = ColourBarColumn::wrapOverlay(this->m_renderStack);
    this->m_renderHost = this->m_barColumn->parentWidget();
    {
        auto cache = std::make_shared<CubeGeom::DataRightCache>();
        this->m_barColumn->followCamera(
                this->m_renderStack, ui->vtk, ui->vtk,
                [this, cache](int width, int height) -> std::optional<double> {
                    // The particles' own box next to the props': the splat and glyph mappers
                    // can report no bounds while the small helper props do, and the data would
                    // then look as if it stopped near the middle of the view.
                    std::optional<CubeGeom::Bounds6> own;
                    if (this->sourcePoints && this->sourcePoints->GetNumberOfPoints() > 0) {
                        CubeGeom::Bounds6 b{};
                        this->sourcePoints->GetBounds(b.data());
                        own = b;
                    }
                    return cache->get(this->renderer.Get(), width, height, own);
                });
        this->m_barColumn->followCamera(
                this->m_renderStack, this->m_remoteWidget, this->m_remoteWidget,
                [this](int, int) -> std::optional<double> {
                    if (!this->m_streamCamera || !this->m_remoteWidget || !this->sourcePoints
                        || this->sourcePoints->GetNumberOfPoints() <= 0)
                        return std::nullopt;
                    std::array<double, 6> box{};
                    this->sourcePoints->GetBounds(box.data());
                    const QRect frame = this->m_remoteWidget->frameRect();
                    return visivo::colourbar::streamedDataRightPx(*this->m_streamCamera, box, frame.x(),
                                                                  frame.width(), frame.height());
                });
        this->m_barColumn->keepBesideOn(this->m_renderStack, [this](QWidget *page) {
            if (this->m_rtView && page == this->m_rtView.data())
                return true;
            if (this->m_layersView && page == this->m_layersView.data())
                return true;
            return this->m_remoteWidget && page == this->m_remoteWidget.data()
                    && this->m_streamHealth.blind();
        });
    }
    QObject::connect(ui->vtk, &QOpenGLWidget::frameSwapped, this,
                     [column = QPointer<ColourBarColumn>(this->m_barColumn)]() {
                         if (column)
                             column->updateAside();
                     });
    // The plate is the ground of the page on screen: the local renderer's, the streamed
    // session's (the backend's default, as the client sends none) or the ray-traced black.
    this->m_barColumn->followPageBackground(this->m_renderStack, [this](QWidget *page) {
        using visivo::renderbg::Page;
        const bool traced = (this->m_rtView && page == this->m_rtView.data())
                || (this->m_layersView && page == this->m_layersView.data());
        const Page kind = traced ? Page::Raytraced
                                 : (this->m_remoteWidget && page == this->m_remoteWidget.data() ? Page::Streamed
                                                                                               : Page::Local);
        const auto rgb = visivo::renderbg::particle(kind);
        return QColor::fromRgbF(rgb[0], rgb[1], rgb[2]);
    });
    this->m_colorbar = new VolumeColorbar(this);
    this->m_colorbar->hide();
    this->m_colorbar->attachTo(this->m_barColumn);
    // The ray-traced view's caption is fitted to the view's width (queueRaytraceBarFit).
    this->m_renderHost->installEventFilter(this);

    // View ▸ Rendering, as in the cube viewer.
    auto *menu = new QMenu(u"Rendering"_s, this);
    auto *group = new QActionGroup(this);
    group->setExclusive(true);
    const auto add = [&](const QString &text, const QString &tip, RenderMode mode) {
        QAction *a = menu->addAction(text);
        a->setCheckable(true);
        a->setToolTip(tip);
        group->addAction(a);
        // A choice of the user's: it says why when it is not followed.
        QObject::connect(a, &QAction::triggered, this,
                         [this, mode]() { this->applyRenderMode(mode, true); });
        return a;
    };
    add(u"Auto"_s,
        u"On a remote backend when the table has more rows than this window loaded, "
        u"else here"_s,
        RenderMode::Auto)
            ->setChecked(true);
    add(u"Local (CPU/GPU on this machine)"_s, u"The rows loaded in this window, drawn here"_s,
        RenderMode::Local);
    this->m_actRenderRemote = add(u"Remote (GPU on backend)"_s,
                                  u"Every row, drawn on the backend and streamed"_s,
                                  RenderMode::Remote);
    // Loading rows is a step of its own: the modes above only choose where
    // the rows are drawn.
    menu->addSeparator();
    this->m_actLoadAllRows = menu->addAction(u"Load all rows here\u2026"_s);
    QObject::connect(this->m_actLoadAllRows, &QAction::triggered, this,
                     [this]() { this->loadAllEntries(/*askAlways=*/true); });
    menu->setToolTipsVisible(true);
    ui->menuView->insertMenu(ui->menuView->actions().value(2), menu);

    this->m_renderBadge = new QLabel(this);
    this->statusBar()->addPermanentWidget(this->m_renderBadge);
    this->m_renderBadge->hide();
}

int vtkWindowCatalogue3D::rowsToShow() const
{
    // The rows matching the filters once a query has counted them, else the
    // whole table.
    return this->m_totalCount >= 0 ? this->m_totalCount : this->m_tableRows;
}

visivo::pointtable::RenderPlan vtkWindowCatalogue3D::renderPlan() const
{
    using visivo::pointtable::RenderChoice;
    visivo::pointtable::RenderFacts facts;
    facts.choice = this->m_renderMode == RenderMode::Local    ? RenderChoice::Local
            : this->m_renderMode == RenderMode::Remote        ? RenderChoice::Remote
                                                              : RenderChoice::Auto;
    facts.backendRenders = this->m_serverSideRendering;
    facts.backendIsLocal = visivo::backendIsLocal(this->backendUrl);
    facts.tableRows = this->rowsToShow();
    facts.loadedRows = this->loadedRowCount();
    return visivo::pointtable::planRender(facts);
}

qint64 vtkWindowCatalogue3D::loadedRowCount() const
{
    // Rows without usable coordinates were loaded too: they count, or a table
    // with some stays "partial" after Load all.
    return static_cast<qint64>(this->entries.size() + this->unplacedEntries.size());
}

bool vtkWindowCatalogue3D::wantsRemote() const
{
    return this->renderPlan().remote;
}

void vtkWindowCatalogue3D::applyRenderMode(RenderMode mode, bool chosen)
{
    this->m_renderMode = mode;
    if (this->m_actRenderRemote) {
        const bool canRemote =
                this->m_serverSideRendering && !visivo::backendIsLocal(this->backendUrl);
        this->m_actRenderRemote->setEnabled(canRemote);
        if (!canRemote)
            this->m_actRenderRemote->setToolTip(
                    !this->m_serverSideRendering
                            ? u"Only on a backend that renders server-side (EGL)"_s
                            : u"The local backend: the points are drawn on this machine"_s);
    }
    const visivo::pointtable::RenderPlan plan = this->renderPlan();
    this->m_renderNote = plan.note;
    // A choice that is not followed says why, where the user looks; the badge
    // keeps the reason for as long as it holds.
    if (chosen && !plan.note.isEmpty())
        this->statusBar()->showMessage(plan.note, 10000);
    if (!plan.remote) {
        if (RemotePointView *view = this->m_remoteView) {
            this->m_remoteView = nullptr;
            this->m_remoteDrawnRows = -1;
            this->m_streamCamera.reset();
            this->m_streamHealth.reset();
            const bool wasWaiting = !view->isActive();
            view->stop();   // gives up a place in the backend's queue too
            view->deleteLater();
            if (wasWaiting)
                this->statusBar()->clearMessage();   // the queue's line, if any
        }
        if (this->m_renderStack)
            this->showRenderPage(0);
        // Back to the rows loaded here: their own colour range, and the
        // automatic Log/Linear choice made on it.
        if (this->m_colorRemoteRange[1] > this->m_colorRemoteRange[0]) {
            this->clearRemoteColourRange();
            if (!(this->m_colorUserRange[1] > this->m_colorUserRange[0])) {
                if (this->comboColorScale) {
                    const QSignalBlocker block(this->comboColorScale);
                    this->comboColorScale->setCurrentIndex(
                            static_cast<int>(LutScale::Mode::Linear));
                }
                this->m_defaultScaleChosen = false;
            }
            this->updateColorMapping();
            this->renderWindow->Render();
        }
        this->updateRenderBadge();
        return;
    }
    if (!this->m_remoteView) {
        // Before the view is told the cosmology: it has none for a custom model.
        this->dropCustomCosmologyForServerView(u"The server-side view"_s);
        this->m_remoteView = new RemotePointView(this->backendUrl, this->backendToken,
                                                 this->remoteSessionId, this->remoteDatasetId,
                                                 this->m_remoteWidget, this);
        QObject::connect(this->m_remoteView, &RemotePointView::failed, this,
                         [this](const QString &reason) {
                             this->statusBar()->showMessage(
                                     u"Not drawn on the backend: %1. Showing the loaded rows."_s
                                             .arg(reason),
                                     8000);
                             if (RemotePointView *view = this->m_remoteView) {
                                 this->m_remoteView = nullptr;
                                 this->m_remoteDrawnRows = -1;
                                 this->m_streamCamera.reset();
                                 this->m_streamHealth.reset();
                                 view->deleteLater();
                             }
                             // The rows loaded here, coloured over their range.
                             this->clearRemoteColourRange();
                             this->updateColorMapping();
                             if (this->m_renderStack)
                                 this->showRenderPage(0);
                             this->updateRenderBadge();
                         });
        // The colour column's range over every row the backend draws: the one
        // the colours and the bar use, unless Min..Max were set in Edit.
        // What the session draws, for the badge (issue #723); and the wait while
        // it reads the table, with its time.
        QObject::connect(this->m_remoteView, &RemotePointView::drawnRows, this,
                         [this](qint64 drawn, qint64) {
                             if (drawn == this->m_remoteDrawnRows)
                                 return;
                             this->m_remoteDrawnRows = drawn;
                             this->updateRenderBadge();
                         });
        QObject::connect(this->m_remoteView, &RemotePointView::preparing, this,
                         [this](qint64 elapsedMs) {
                             this->statusBar()->showMessage(
                                     u"Preparing the view on the backend… %1 (reading the "
                                     u"table; Rendering ▸ Local gives up)"_s
                                             .arg(visivo::elapsedClockText(elapsedMs)));
                             this->updateRenderBadge();
                         });
        QObject::connect(this->m_remoteView, &RemotePointView::colourRange, this,
                         [this](double lo, double hi) {
                             // A column of one value comes as lo == hi: its
                             // colours and bar follow the same rule as the rows
                             // loaded here (colourSpan), not a span of the
                             // backend's making.
                             if (!(hi >= lo))
                                 return;
                             const visivo::pointtable::ColourSpan span =
                                     visivo::pointtable::colourSpan(lo, hi);
                             if (span.lo == this->m_colorRemoteRange[0]
                                 && span.hi == this->m_colorRemoteRange[1]
                                 && span.constant == this->m_colorRemoteConstant)
                                 return;
                             this->m_colorRemoteRange[0] = span.lo;
                             this->m_colorRemoteRange[1] = span.hi;
                             this->m_colorRemoteConstant = span.constant;
                             if (this->m_colorUserRange[1] > this->m_colorUserRange[0])
                                 return;
                             // The automatic Log/Linear choice, on this range.
                             if (this->comboColorScale) {
                                 const QSignalBlocker block(this->comboColorScale);
                                 this->comboColorScale->setCurrentIndex(
                                         static_cast<int>(LutScale::Mode::Linear));
                             }
                             this->m_defaultScaleChosen = false;
                             this->updateColorMapping();
                         });
        // Every backend slot busy (issue #4): the loaded rows stay on screen and
        // the status bar says where the view is in the queue until it starts.
        QObject::connect(this->m_remoteView, &RemotePointView::queued, this,
                         [this](const QString &status) {
                             this->statusBar()->showMessage(status);
                         });
        // The stream dropped (issue #411): the status bar says which attempt
        // until it is live again, or failed() falls back to the loaded rows.
        QObject::connect(this->m_remoteView, &RemotePointView::reconnecting, this,
                         [this](const QString &status) {
                             this->statusBar()->showMessage(status);
                         });
        QObject::connect(this->m_remoteView, &RemotePointView::liveChanged, this,
                         [this](bool live) {
                             if (live)
                                 this->statusBar()->clearMessage();
                         });
        // The camera the backend draws with: where the points end on screen, for the bars.
        QObject::connect(this->m_remoteView, &RemotePointView::cameraRead, this,
                         [this](const QJsonObject &camera) {
                             const auto parsed = visivo::framing::cameraFromJson(camera);
                             if (!parsed) {
                                 this->noteStreamCameraFailure();
                                 return;
                             }
                             this->m_streamCamera = parsed;
                             this->m_streamHealth.noteRead();
                             if (this->m_barColumn)
                                 this->m_barColumn->refreshMode();
                         });
        QObject::connect(this->m_remoteView, &RemotePointView::cameraUnavailable, this,
                         [this]() { this->noteStreamCameraFailure(); });
        // The stream stopped or came back: what the failed reads of the one before said means
        // nothing now (a verdict kept would flip the bars twice around a reconnect).
        QObject::connect(this->m_remoteView, &RemotePointView::liveChanged, this,
                         [this, view = QPointer<RemotePointView>(this->m_remoteView)](bool live) {
                             const bool wasBlind = this->m_streamHealth.blind();
                             this->m_streamHealth.reset();
                             if (wasBlind && this->m_barColumn)
                                 this->m_barColumn->refreshMode();
                             if (live && view)
                                 view->requestCameraSnapshot();
                         });
        QObject::connect(this->m_remoteView, &RemotePointView::started, this, [this]() {
            this->statusBar()->clearMessage();
            if (this->m_renderStack)
                this->showRenderPage(1);
            this->updateRenderBadge();
        });
        this->pushRemoteState();
        // Switched to the backend in a linked comparison: it starts on the
        // group's camera (this window's VTK camera follows the group).
        if (this->linkedWithPeers())
            this->followCameraInShownView(this->localCameraJson());
        this->m_remoteView->start();
        // Started while its view is off screen (a pane the layout hides, a Hide that came
        // before there was a view): the pause is armed now, not only on the next Hide.
        if (this->m_renderStack)
            this->onRenderStackVisibility(this->m_renderStack->isVisible());
    }
    this->updateRenderBadge();
}

void vtkWindowCatalogue3D::noteStreamCameraFailure()
{
    // A failed read keeps the camera, the mode and the position the bars have: only a page that
    // stays blind (StreamCameraHealth) puts them beside the view. Asked again meanwhile, so a
    // stray error is gone before it counts.
    this->m_streamHealth.noteFailure(QDateTime::currentMSecsSinceEpoch());
    const bool blind = this->m_streamHealth.blind();
    if (!blind && this->m_remoteView)
        this->m_remoteView->requestCameraSnapshot();
    if (blind && this->m_barColumn)
        this->m_barColumn->refreshMode();
}

void vtkWindowCatalogue3D::updateRenderBadge()
{
    // The comparison card says what camera linking does while the view is
    // drawn on the backend; it follows every change of where it is drawn.
    this->updateComparisonUi();
    const qint64 loaded = this->loadedRowCount();
    const qint64 total = this->rowsToShow();
    // Load all rows here: only for rows still on the backend, and few enough.
    if (this->m_actLoadAllRows) {
        const bool more = loaded < total;
        const bool fits = this->canLoadAllLocally();
        this->m_actLoadAllRows->setEnabled(more && fits);
        this->m_actLoadAllRows->setToolTip(
                !more ? u"Every row is already loaded in this window."_s
                      : !fits ? visivo::pointtable::tooManyRowsTip(this->schema.headers.size())
                              : u"Load every row of the table into this window (no paging)."_s);
    }
    if (!this->m_renderBadge)
        return;
    // Always says what is drawn, on a backend that cannot draw too: a sample,
    // or all the rows once they are loaded here.
    // A paused view is still the backend's, while its page is the one shown.
    const bool remote = this->m_remoteView
            && (this->m_remoteView->isActive()
                || (this->m_remoteView->onBackend() && this->m_renderStack
                    && this->m_renderStack->currentWidget() == this->m_remoteWidget));
    // What the backend says it draws, not that the table is on it: the session
    // samples above its point budget (issue #723).
    visivo::pointtable::RenderBadge badge;
    badge.remote = remote;
    badge.starting = !remote && this->m_remoteView && this->m_remoteView->isStarting();
    badge.loaded = loaded;
    badge.total = total;
    badge.remoteDrawn = remote ? this->m_remoteDrawnRows : -1;
    this->m_renderBadge->setText(visivo::pointtable::renderBadgeText(badge));
    // The sample's explanation, and why a chosen mode is not followed when it
    // is not: both, not one hiding the other.
    QStringList tip;
    if (remote && badge.remoteDrawn >= 0 && badge.remoteDrawn < total)
        tip << visivo::pointtable::remoteSampleBadgeTip(badge.remoteDrawn, total);
    else if (!remote && loaded < total)
        tip << visivo::pointtable::sampleBadgeTip();
    if (!this->m_renderNote.isEmpty())
        tip << this->m_renderNote;
    this->m_renderBadge->setToolTip(tip.join(u"\n\n"_s));
    this->m_renderBadge->show();
}

QList<QVariantMap> vtkWindowCatalogue3D::pointViewCommands(bool *textFiltersSkipped) const
{
    QList<QVariantMap> commands;
    const auto add = [&commands](const QVariantMap &command) { commands.append(command); };

    // Coordinates: a column ("raw:<index>" into the table's columns), or the
    // table's own X/Y/Z ("computed:"): a cartesian table's X/Y/Z columns, a
    // sky catalogue's positions as the backend computes them (@x/@y/@z), from
    // the frame, distance convention and cosmology chosen here.
    const auto column = [this](const QString &key, const QString &computed) {
        return key.startsWith(u"raw:"_s) ? this->rawHeaders.value(key.mid(4).toInt()) : computed;
    };
    // A computed axis by its own key: X may be mapped to the table's Y. Any
    // other key, its own axis, as the local view reads it (validatedAxisKey).
    const auto position = [this](const QString &key, QChar own) -> QString {
        const QChar axis = key == u"computed:x"_s || key == u"computed:y"_s
                        || key == u"computed:z"_s
                ? key.back()
                : own;
        if (axis == u'y')
            return this->m_cartesian ? this->schema.yFieldName : u"@y"_s;
        if (axis == u'z')
            return this->m_cartesian ? this->schema.zFieldName : u"@z"_s;
        return this->m_cartesian ? this->schema.xFieldName : u"@x"_s;
    };
    if (!this->m_cartesian) {
        const QString frame = this->activeFrame == CoordFrame::Galactic ? u"galactic"_s
                : this->activeFrame == CoordFrame::Supergalactic ? u"supergalactic"_s
                                                                 : u"fk5"_s;
        add({ { u"type"_s, u"set_sky_positions"_s },
              { u"frame"_s, frame },
              { u"distance_mode"_s,
                this->schema.distanceMode == CatalogueDistanceMode::RedshiftSpace
                        ? u"redshift_space"_s
                        : u"comoving"_s },
              // The backend knows the presets only. Custom never reaches it:
              // turning a server view on resets the selector to Planck18
              // (dropCustomCosmologyForServerView), and the local rows follow
              // as soon as any request still running for Custom has returned.
              { u"cosmology"_s,
                this->m_appliedCosmologyModel == visivo::cosmology::customName()
                        ? u"Planck18"_s
                        : this->m_appliedCosmologyModel } });
    }
    add({ { u"type"_s, u"set_point_fields"_s },
          { u"x"_s, column(this->mapXKey, position(this->mapXKey, u'x')) },
          { u"y"_s, column(this->mapYKey, position(this->mapYKey, u'y')) },
          { u"z"_s, column(this->mapZKey, position(this->mapZKey, u'z')) } });

    // Filters: field predicates and reproducible 3-D regions share the same
    // command in local, streamed and ray-traced views.
    static const QStringList numericOps{ u"="_s, u"!="_s, u">"_s, u">="_s, u"<"_s, u"<="_s };
    QVariantList filters;
    bool skipped = false;
    for (const BackendTabularFilter &f : this->m_appliedFilters.filters()) {
        if (f.shape == u"box"_s) {
            filters << QVariantMap{
                    { u"name"_s, f.name }, { u"op"_s, f.op },
                    { u"box"_s, QVariantMap{
                            { u"fields"_s, f.fields },
                            { u"min"_s, QVariantList{ f.minimum[0], f.minimum[1], f.minimum[2] } },
                            { u"max"_s, QVariantList{ f.maximum[0], f.maximum[1], f.maximum[2] } },
                    } },
            };
            continue;
        }
        if (f.shape == u"sphere"_s) {
            filters << QVariantMap{
                    { u"name"_s, f.name }, { u"op"_s, f.op },
                    { u"sphere"_s, QVariantMap{
                            { u"fields"_s, f.fields },
                            { u"center"_s, QVariantList{ f.centre[0], f.centre[1], f.centre[2] } },
                            { u"radius"_s, f.radius },
                    } },
            };
            continue;
        }
        bool number = false;
        f.value.trimmed().toDouble(&number);
        if (!numericOps.contains(f.op) || !number) {
            skipped = true;
            continue;
        }
        filters << QVariantMap{ { u"field"_s, f.field }, { u"op"_s, f.op },
                                { u"value"_s, f.value } };
    }
    if (textFiltersSkipped)
        *textFiltersSkipped = skipped;
    add({ { u"type"_s, u"set_filters"_s }, { u"filters"_s, filters } });

    // Colours: the column and the very colours drawn here, point by point (the
    // ramp, its scale and its range), so both views read the same.
    QVariantMap color{ { u"type"_s, u"set_color"_s } };
    const bool coloured =
            !ui->chkMorphColors || this->m_noMorphology || ui->chkMorphColors->isChecked();
    // The speed is derived here, from the velocity columns: the backend's point session has no
    // such field and draws one colour; the ray-traced view names it (raytraceViewState, #735).
    const bool speed = this->mapColorKey == u"builtin:speed"_s;
    if (coloured && (speed || this->mapColorKey.startsWith(u"raw:"_s))) {
        QVariantList points;
        const double *range = this->valueLut->GetTableRange();
        const bool log = this->valueLut->GetScale() == VTK_SCALE_LOG10
                && range[0] > 0.0 && range[1] > range[0];
        const vtkIdType n = this->valueLut->GetNumberOfTableValues();
        // Do not pass through SetColorTransferFunction here. It deliberately
        // drops tightly-spaced log nodes for VTK's linear transfer-function
        // texture; JSON and the GPU LUT have no such limit. On a range such as
        // 1e-13..1e-3 that pruning removed Glow's red/orange half entirely.
        for (vtkIdType i = 0; i < n; ++i) {
            const double t = n > 1 ? static_cast<double>(i) / (n - 1) : 0.0;
            const double value = log ? range[0] * std::pow(range[1] / range[0], t)
                                     : range[0] + t * (range[1] - range[0]);
            double rgba[4];
            this->valueLut->GetTableValue(i, rgba);
            points << QVariant(QVariantList{ value, rgba[0], rgba[1], rgba[2] });
        }
        color.insert(u"field"_s, speed ? QVariant() : column(this->mapColorKey, QString()));
        color.insert(u"points"_s, points);
        color.insert(u"log"_s, log);
        color.insert(u"min"_s, range[0]);
        color.insert(u"max"_s, range[1]);
    } else {
        // Morphology and derived quantities exist only here: solid colour there.
        color.insert(u"field"_s, QVariant());
    }
    add(color);

    QVariantMap style = visivo::remote::pointStyleCommand(
            this->geometryMode == GeometryMode::Gaussian, ui->sliderScale->value(),
            this->devicePixelRatioF());
    // The splats' width (issue #603): the backend's view sizes them as this
    // one does, from the table it holds.
    if (this->geometryMode == GeometryMode::Gaussian) {
        style.insert(u"size_mode"_s, QString::fromLatin1(
                             ParticleSplatDefaults::splatWidthKey(this->m_splatWidth)));
        style.insert(u"neighbours"_s, this->m_splatNeighbours ? this->m_splatNeighbours->value()
                                                              : ParticleSplatDefaults::kDefaultNeighbours);
        // The kernel the panel chose: the backend's splats are as wide as the ray-traced view's.
        style.insert(u"kernel"_s, this->splatKernel());
        // null: the table's own box; 0: no wrapping (the user turned it off).
        const bool off = this->m_splatPeriodic && !this->m_splatPeriodic->isChecked()
                && visivo::periodicBoxKnown(this->m_snapshotMetadata);
        style.insert(u"period"_s, off ? QVariant(0) : QVariant());
    }
    add(style);
    add({ { u"type"_s, u"set_show_outline"_s },
          { u"visible"_s,
            !this->chkShowBoundingBox || this->chkShowBoundingBox->isChecked() } });
    add({ { u"type"_s, u"set_show_axes"_s },
          { u"visible"_s, !this->chkShowAxes || this->chkShowAxes->isChecked() } });
    add({ { u"type"_s, u"set_show_colorbar"_s }, { u"visible"_s, false } });
    // The box's labels name the unit the stored numbers are in (#563).
    // The columns asked for above, not the ones the loaded page can draw: the
    // backend draws those.
    const QStringList titles = this->axisTitles(this->mapXKey, this->mapYKey, this->mapZKey);
    add({ { u"type"_s, u"set_axis_titles"_s }, { u"x"_s, titles.at(0) },
          { u"y"_s, titles.at(1) }, { u"z"_s, titles.at(2) } });
    return commands;
}

void vtkWindowCatalogue3D::pushRemoteState()
{
    // The ray-traced view draws the same state: fields, filters, colours.
    if (this->geometryMode == GeometryMode::Raytraced && this->m_rtView)
        this->m_rtView->refresh();
    if (!this->m_remoteView)
        return;
    bool skipped = false;
    for (const QVariantMap &command : this->pointViewCommands(&skipped))
        this->m_remoteView->setState(command);
    if (skipped)
        this->statusBar()->showMessage(
                u"Text filters (contains, in, or a value that is not a number) apply to "
                u"the loaded rows, not to the backend's view."_s,
                6000);
}

// ── A table of points (issue #83) ────────────────────────────────────────────

void vtkWindowCatalogue3D::applyPointTableLayout()
{
    // The schema decides as well as the backend's system label: a table that
    // also carries l/b next to its X/Y/Z columns (a VLKB export) is labelled
    // Galactic, yet its positions are the X/Y/Z columns, and the RA/Dec columns
    // have nothing to show.
    if (!this->m_cartesian && !this->schema.isCartesian())
        return;
    // Positions are columns (a VBT, a simulation's CSV, a .speck): no frame to
    // rotate them into, no redshift to place them by, no shells around an
    // observer.
    if (this->comboFrame)
        visivo::dock::setRowVisible(this->comboFrame, false);
    if (this->m_cosmoCard)
        this->m_cosmoCard->hide();
    if (this->chkShowShells)
        this->chkShowShells->hide();
    // Names and morphology only when the table has them.
    const bool names = !Catalogue3DParser::detail::detectedNameField(this->schema).isEmpty();
    const bool morphology =
            !Catalogue3DParser::detail::detectedMorphologyField(this->schema).isEmpty();
    this->m_noMorphology = !morphology;
    if (!morphology) {
        if (ui->chkMorphColors)
            ui->chkMorphColors->hide();
        if (this->comboMapColor && this->comboMapColor->count() > 0)
            this->comboMapColor->setItemText(0, u"Single colour"_s);
    }
    // The table lists the file's own columns: the computed sky position,
    // distance and scene X/Y/Z (copies of the position columns) mean nothing
    // here; the name and type, unless the table has them.
    if (this->catalogueTableView) {
        this->catalogueTableView->setColumnHidden(0, !names);
        this->catalogueTableView->setColumnHidden(1, !morphology);
        for (int column = 2; column < 8; ++column)
            this->catalogueTableView->setColumnHidden(column, true);
    }
}

void vtkWindowCatalogue3D::applyGalacticLayout()
{
    if (!this->schema.isGalactic())
        return;
    // The window opens in the frame the file is in; the choice stays the user's.
    if (this->comboFrame) {
        const QSignalBlocker blocked(this->comboFrame);
        this->comboFrame->setCurrentIndex(1);
    }
    // A Galactic table with no redshift or distance column (the VLKB's) gives the
    // cosmology model and the distance convention nothing to act on, and no shells
    // to draw. One that carries a redshift keeps both.
    const Catalogue3DParser::detail::DistanceFields distanceFields(this->schema);
    if (!distanceFields.redshift.isEmpty() || !distanceFields.distance.isEmpty())
        return;
    if (this->m_cosmoCard)
        this->m_cosmoCard->hide();
    if (this->chkShowShells)
        this->chkShowShells->hide();
}

void vtkWindowCatalogue3D::choosePointTableDefaults()
{
    if (!this->m_cartesian
        || !Catalogue3DParser::detail::detectedMorphologyField(this->schema).isEmpty())
        return;   // a catalogue with classes keeps its morphology colours
    const bool subfind = this->m_componentMetadata.value(u"catalogue_kind"_s).toString()
            == u"subfind"_s;
    if (subfind) {
        // A Gadget-family SubFind file is a catalogue of structures, not a
        // particle cloud: open it as mass-coloured, radius-sized markers.
        // The raw values remain available in the mapping controls, so the user
        // can switch Rvir/R500/R2500 or mass definitions explicitly.
        if (this->comboGeometry) {
            const int sphere = this->comboGeometry->findText(u"Sphere"_s);
            if (sphere >= 0)
                this->comboGeometry->setCurrentIndex(sphere);
        }
        const QString objectKind = this->m_componentMetadata.value(u"object_kind"_s).toString();
        const QStringList radiusFields = objectKind == u"group"_s
                ? QStringList{u"rvir"_s, u"r500"_s, u"r2500"_s}
                : QStringList{u"half_mass_radius"_s, u"rmax"_s};
        const QStringList massFields = objectKind == u"group"_s
                ? QStringList{u"mvir"_s, u"group_mass"_s, u"m500"_s, u"m2500"_s}
                : QStringList{u"subhalo_mass"_s, u"stellar_mass"_s};
        const auto chooseRaw = [this](QComboBox *combo, const QStringList &names) {
            if (!combo)
                return -1;
            for (const QString &name : names) {
                const int field = this->schema.indexOf(name);
                const int item = combo->findData(u"raw:%1"_s.arg(field));
                if (field >= 0 && item >= 0)
                    return item;
            }
            return -1;
        };
        const int radius = chooseRaw(this->comboMapSize, radiusFields);
        if (radius >= 0) {
            this->comboMapSize->setCurrentIndex(radius);
            this->mapSizeKey = this->comboMapSize->currentData().toString();
        }
        const int mass = chooseRaw(this->comboMapColor, massFields);
        if (mass >= 0) {
            this->comboMapColor->setCurrentIndex(mass);
            this->mapColorKey = this->comboMapColor->currentData().toString();
        }
        this->updateGeometryMode();
        this->updateColorMapping();
        return;
    }
    // Points, or splats past a million rows (a simulation's particles), coloured
    // by the first quantity that is not a position or a velocity component.
    if (this->comboGeometry && this->m_pointTable) {
        // A simulation's particles, millions of them: drawn as points, splats
        // or ray-traced. The source glyphs (ellipsoids, spheres, crosses) are
        // for catalogues of objects.
        for (const QString &glyph : { u"Ellipsoid"_s, u"Sphere"_s, u"Cross"_s }) {
            const int at = this->comboGeometry->findText(glyph);
            if (at >= 0)
                this->comboGeometry->removeItem(at);
        }
    }
    if (this->comboGeometry) {
        const int shape = this->comboGeometry->findText(
                this->m_tableRows > 1000000 ? u"Gaussian splats"_s : u"Point"_s);
        if (shape >= 0) {
            this->comboGeometry->setCurrentIndex(shape);
            // A size of 3 mean spacings was inherited from the old VBT viewer
            // and saturates a dense simulation before its structure is visible.
            // This applies only to the automatic Gaussian default; explicit
            // user choices and every other representation keep their value.
            if (this->comboGeometry->currentText() == u"Gaussian splats"_s
                && ui->sliderScale->value() == ParticleSplatDefaults::kDefaultSliderValue) {
                ui->sliderScale->setValue(ParticleSplatDefaults::initialSliderValue());
                // After setValue: scaleChanged takes any change for the user's.
                this->m_sliderAutomatic = true;
            }
        }
        // Called before the combo's signal is connected: applied here, or the
        // combo would read splats while points are drawn.
        this->updateGeometryMode();
    }
    this->chooseDefaultColour();
}

void vtkWindowCatalogue3D::chooseDefaultColour()
{
    if (!this->comboMapColor)
        return;
    QStringList skip{ this->schema.xFieldName, this->schema.yFieldName, this->schema.zFieldName };
    for (const int i : this->m_velocityColIdx)
        if (i >= 0)
            skip << this->rawHeaders.value(i);
    // The columns it may open coloured by: the file's own, not a position or a
    // velocity component. `items` and `fields` map each back to its place in
    // the combo and in the rows.
    QStringList candidates;
    QList<int> items;
    QList<int> fields;
    for (int i = 0; i < this->comboMapColor->count(); ++i) {
        const QString key = this->comboMapColor->itemData(i).toString();
        if (!key.startsWith(u"raw:"_s))
            continue;
        const int field = key.mid(4).toInt();
        const QString column = this->rawHeaders.value(field);
        if (skip.contains(column, Qt::CaseInsensitive))
            continue;
        candidates << column;
        items << i;
        fields << field;
    }
    const QStringList preferred{ u"rho"_s, u"density"_s, u"temperature"_s,
                                 u"mass"_s, u"u"_s, u"sfr"_s, u"age"_s };
    // What the rows loaded say of a column: no value yet (the other columns
    // follow the first paint), one value, or several.
    const auto spread = [this, &fields](int candidate) {
        bool any = false, varies = false;
        double first = 0.0;
        for (const Catalogue3DEntry &entry : this->entries) {
            double value = 0.0;
            if (!this->rawFieldValue(entry, fields.at(candidate), value) || !std::isfinite(value))
                continue;
            if (!any) {
                any = true;
                first = value;
            } else if (value != first) {
                varies = true;
                break;
            }
        }
        return !any ? visivo::pointtable::Spread::Unknown
                    : (varies ? visivo::pointtable::Spread::Varies
                              : visivo::pointtable::Spread::Constant);
    };
    const visivo::pointtable::ColourChoice choice =
            visivo::pointtable::chooseDefaultColour(candidates, preferred, spread);
    // Not the user's own choice: the combo's handler would take it for one.
    const QScopedValueRollback<bool> own(this->m_choosingDefaultColour, true);
    this->m_defaultColourPending = choice.pending;
    if (choice.index >= 0) {
        this->comboMapColor->setCurrentIndex(items.at(choice.index));
    } else if (!candidates.isEmpty()) {
        // The kept column does not vary and none else is known to: none, until
        // the other columns arrive (item 0 is the single colour).
        this->comboMapColor->setCurrentIndex(0);
    }
}

bool vtkWindowCatalogue3D::refreshRaytraceBar()
{
    if (!this->m_colorbar || !this->m_rtView || !this->m_renderStack
        || this->m_renderStack->currentWidget() != this->m_rtView)
        return false;
    // The ray-traced picture's own bar, or, with none (a single colour), the note on how its
    // particles are drawn: both in this strip, never over the picture (#682, #732).
    const visivo::RaytraceOverlay o = this->m_rtView->overlay();
    const auto look = visivo::raytraceBarLook(o);
    if (!look || !o.colourbar) {
        this->m_colorbar->hide();
        return true;
    }
    // The strip gives way in a narrow pane: its caption wrapped, then the slim bar, else not
    // shown, so it never takes more than a quarter of a 2- or 4-pane view (#733, #734).
    using visivo::colourbar::StripForm;
    const StripForm form = VolumeColorbar::stripFormFor(QFontMetrics(VolumeColorbar::barFont()),
                                                        *look, this->m_renderHost ? this->m_renderHost->width() : 0);
    if (form == StripForm::Hidden) {
        this->m_colorbar->hide();
        return true;
    }
    const VolumeColorbar::Look shaped = VolumeColorbar::inForm(*look, form);
    this->m_colorbar->setLook(shaped);
    this->m_colorbar->setSlim(shaped.slim);
    this->m_colorbar->show();
    return true;
}

void vtkWindowCatalogue3D::queueRaytraceBarFit()
{
    // A resize of the view (a pane added or removed) re-fits the caption once the layout has
    // settled, not from inside the resize.
    if (this->m_raytraceBarFitQueued)
        return;
    this->m_raytraceBarFitQueued = true;
    QPointer<vtkWindowCatalogue3D> self(this);
    QTimer::singleShot(0, this, [self]() {
        if (!self)
            return;
        self->m_raytraceBarFitQueued = false;
        self->refreshRaytraceBar();
    });
}

void vtkWindowCatalogue3D::refreshColorbar()
{
    if (!this->m_colorbar)
        return;
    // While the ray-traced picture is shown its overlay is the one source of the bar: this
    // window's own scale would replace the note on what the picture is with a bare title (#732).
    if (this->refreshRaytraceBar())
        return;
    // This window's own scale is the full bar: a caption wrapped for a narrow ray-traced pane
    // does not leave it slim.
    this->m_colorbar->setSlim(false);
    this->m_colorbar->setNoteWrapped(false);
    // What the picture is under the title: a visual smoothing, whose
    // brightness is not a measurement (issue #603).
    this->m_colorbar->setNote(this->smoothingNote());
    // Any quantity (a column, the speed); not the morphology classes.
    const bool coloured = this->mapColorKey != u"builtin:morphology"_s
            && (!ui->chkMorphColors || this->m_noMorphology || ui->chkMorphColors->isChecked());
    const double *range = this->valueLut->GetTableRange();
    if (!coloured || !(range[1] > range[0])) {
        this->m_colorbar->hide();
        return;
    }
    const double lo = range[0], hi = range[1];
    // A column is named with the unit the table states for it, as the phase diagram's axes are.
    QString title;
    if (this->mapColorKey.startsWith(u"raw:"_s)) {
        const QString column = this->rawHeaders.value(this->mapColorKey.mid(4).toInt());
        title = visivo::pointtable::colourBarTitle(
                column,
                this->m_componentMetadata.value(u"units"_s).toObject().value(column).toString());
    } else if (this->mapColorKey == u"builtin:speed"_s) {
        // The speed has the unit of its velocity columns (#738).
        title = visivo::pointtable::colourBarFieldTitle(
                visivo::pointtable::speedColourField(), this->velocityColumnNames(),
                this->m_componentMetadata.value(u"units"_s).toObject());
    } else {
        title = this->comboMapColor ? this->comboMapColor->currentText() : QString();
    }
    if (this->m_colourConstant) {
        // A column that does not vary: one colour and its one value, not the
        // range made around it to have a scale (#563).
        double rgb[3];
        // The colour the points have: the lookup of the value itself.
        this->valueLut->GetColor(*this->m_colourConstant, rgb);
        this->m_colorbar->setColours(
                QVector<QColor>(256, QColor::fromRgbF(rgb[0], rgb[1], rgb[2])));
        this->m_colorbar->setTicks({ qMakePair(
                0.5, visivo::tickLabels({ *this->m_colourConstant }).value(0)) });
        this->m_colorbar->setTitle(title + u" (constant)"_s);
        this->m_colorbar->setThreshold(std::nullopt);
        this->m_colorbar->show();
        return;
    }
    const auto mode = this->comboColorScale
            ? static_cast<LutScale::Mode>(std::clamp(this->comboColorScale->currentIndex(), 0, 4))
            : LutScale::Mode::Linear;
    const double gamma = this->spinColorGamma ? this->spinColorGamma->value() : 2.0;
    // The value at a fraction u of the bar: the colours of a Log table are
    // log-spaced; a Sqrt/Square/Power table holds at t the colour of t^exp.
    vtkLookupTable *lut = this->valueLut;
    this->m_colorbar->setFromScale(
            [=](double u) { return LutScale::valueAt(mode, u, lo, hi, gamma); },
            [lut](double value, double *rgb) { lut->GetColor(value, rgb); });
    this->m_colorbar->setTitle(title);
    this->m_colorbar->setThreshold(std::nullopt);
    this->m_colorbar->show();
}

void vtkWindowCatalogue3D::showLutEditor()
{
    if (this->mapColorKey == u"builtin:morphology"_s) {
        this->statusBar()->showMessage(u"Colour by a quantity first (Color)."_s, 5000);
        return;
    }
    // The histogram is drawn from the colour values of the rows loaded.
    const vtkIdType n = this->morphScalars->GetNumberOfTuples();
    if (n <= 0)
        return;
    this->m_lutEditorData = vtkSmartPointer<vtkImageData>::New();
    this->m_lutEditorData->SetDimensions(static_cast<int>(n), 1, 1);
    vtkNew<vtkFloatArray> values;
    values->DeepCopy(this->morphScalars);
    this->m_lutEditorData->GetPointData()->SetScalars(values);
    if (!this->m_lutEditor) {
        this->m_lutEditor = new LUTCustomizerDialog(this);
        QObject::connect(this->m_lutEditor, &LUTCustomizerDialog::lutUpdated, this, [this]() {
            // The editor rebuilt valueLut: keep its map, scale and range as the
            // panel's state, then draw (and send) with them.
            const double *range = this->valueLut->GetTableRange();
            this->m_colorUserRange[0] = range[0];
            this->m_colorUserRange[1] = range[1];
            if (this->comboColormap) {
                const QSignalBlocker block(this->comboColormap);
                const int i = this->comboColormap->findData(
                        QString::fromStdString(this->valueLut->GetObjectName()));
                if (i >= 0)
                    this->comboColormap->setCurrentIndex(i);
            }
            if (this->comboColorScale) {
                const QSignalBlocker block(this->comboColorScale);
                this->comboColorScale->setCurrentIndex(
                        static_cast<int>(this->m_lutEditor->scaleMode()));
            }
            if (this->spinColorGamma) {
                const QSignalBlocker block(this->spinColorGamma);
                this->spinColorGamma->setValue(this->m_lutEditor->scaleGamma());
            }
            this->updateColorMapping();
            this->renderWindow->Render();
        });
    }
    const auto mode = this->comboColorScale
            ? static_cast<LutScale::Mode>(std::clamp(this->comboColorScale->currentIndex(), 0, 4))
            : LutScale::Mode::Linear;
    this->m_lutEditor->init(this->m_lutEditorData, this->valueLut, mode,
                            this->spinColorGamma ? this->spinColorGamma->value() : 2.0);
    this->m_lutEditor->show();
    this->m_lutEditor->raise();
    this->m_lutEditor->activateWindow();
}

// ── Ray-traced still or movie (issue #101) ───────────────────────────────────

QJsonObject vtkWindowCatalogue3D::raytraceViewState() const
{
    // What the view draws, in the request's terms: the commands the backend
    // view takes, so a ray-traced picture shows what both views show.
    QJsonObject state;
    for (const QVariantMap &command : this->pointViewCommands()) {
        const QString type = command.value(u"type"_s).toString();
        if (type == u"set_point_fields"_s) {
            for (const QString &axis : { u"x"_s, u"y"_s, u"z"_s })
                state.insert(axis, command.value(axis).toString());
        } else if (type == u"set_sky_positions"_s) {
            QVariantMap sky = command;
            sky.remove(u"type"_s);
            state.insert(u"sky"_s, QJsonObject::fromVariantMap(sky));
        } else if (type == u"set_filters"_s) {
            state.insert(u"filters"_s,
                         QJsonArray::fromVariantList(command.value(u"filters"_s).toList()));
        } else if (type == u"set_color"_s) {
            QVariantMap colour = command;
            colour.remove(u"type"_s);
            state.insert(u"colour"_s, QJsonObject::fromVariantMap(colour));
        }
    }
    // Colour by Speed |v|: the backend makes it from the velocity columns, as mappedColorValue
    // does (#735).
    if (this->mapColorKey == u"builtin:speed"_s) {
        state = visivo::pointtable::withSpeedColour(state, this->velocityColumnNames());
    }
    return state;
}

QStringList vtkWindowCatalogue3D::velocityColumnNames() const
{
    QStringList names;
    for (const int i : this->m_velocityColIdx)
        names << (i >= 0 ? this->rawHeaders.value(i) : QString());
    return names;
}

QJsonObject vtkWindowCatalogue3D::localCameraJson() const
{
    vtkCamera *cam = this->renderer->GetActiveCamera();
    const double *p = cam->GetPosition(), *f = cam->GetFocalPoint(), *u = cam->GetViewUp();
    return QJsonObject{ { u"position"_s, QJsonArray{ p[0], p[1], p[2] } },
                        { u"focal_point"_s, QJsonArray{ f[0], f[1], f[2] } },
                        { u"view_up"_s, QJsonArray{ u[0], u[1], u[2] } },
                        { u"view_angle"_s, cam->GetViewAngle() },
                        { u"parallel"_s, cam->GetParallelProjection() != 0 },
                        { u"parallel_scale"_s, cam->GetParallelScale() } };
}

bool vtkWindowCatalogue3D::drawnOnBackend() const
{
    // A view paused while it is off screen is still the backend's: it comes back with it.
    return this->m_renderStack && this->m_remoteView && this->m_remoteView->onBackend()
            && this->m_renderStack->currentWidget() == this->m_remoteWidget;
}

void vtkWindowCatalogue3D::followCameraInShownView(const QJsonObject &camera)
{
    if (camera.isEmpty())
        return;
    // The ray-traced view (and the components view) draws from its own camera: a
    // peer's move in a point view reached only this window's hidden VTK camera
    // (issue #446).
    if (RaytraceViewport *ray = this->shownRayView(); ray && !ray->camera().isEmpty()) {
        ray->setCamera(camera);
        return;
    }
    // Drawn on the backend: its view turns there, by the same command the
    // ray-traced view's camera is handed back with. Kept as state, so a
    // stream not live yet (or reconnecting) gets it when it is; at most
    // every 50 ms, the rest of a drag's poses joining the next send.
    if (!this->m_remoteView)
        return;
    this->m_remoteCameraPending = camera;
    if (!this->m_remoteCameraThrottle) {
        this->m_remoteCameraThrottle = new QTimer(this);
        this->m_remoteCameraThrottle->setSingleShot(true);
        this->m_remoteCameraThrottle->setInterval(50);
        QObject::connect(this->m_remoteCameraThrottle, &QTimer::timeout, this, [this]() {
            if (this->m_remoteCameraPending.isEmpty() || !this->m_remoteView)
                return;
            QVariantMap command = std::exchange(this->m_remoteCameraPending, {}).toVariantMap();
            command.insert(u"type"_s, u"set_camera"_s);
            this->m_remoteView->setState(command);
            this->m_remoteCameraThrottle->start();
        });
    }
    if (!this->m_remoteCameraThrottle->isActive()) {
        QVariantMap command = std::exchange(this->m_remoteCameraPending, {}).toVariantMap();
        command.insert(u"type"_s, u"set_camera"_s);
        this->m_remoteView->setState(command);
        this->m_remoteCameraThrottle->start();
    }
}

void vtkWindowCatalogue3D::viewCamera(
        std::function<void(const QJsonObject &, const QString &)> done)
{
    // The camera of the view on screen: the ray-traced or components one, this
    // window's, or the backend view's.
    if (RaytraceViewport *ray = this->shownRayView(); ray && !ray->camera().isEmpty()) {
        done(ray->camera(), QString());
        return;
    }
    // A paused view has no session to ask: its camera is the group's, which this window's
    // VTK camera follows, exactly as for a view that is not live yet.
    const bool remote = this->m_renderStack && this->m_remoteView
            && this->m_renderStack->currentWidget() == this->m_remoteWidget
            && !this->m_remoteView->renderSessionId().isEmpty();
    if (!remote) {
        done(this->localCameraJson(), QString());
        return;
    }
    auto *nam = this->findChild<QNetworkAccessManager *>(u"raytraceCamera"_s);
    if (!nam) {
        nam = new QNetworkAccessManager(this);
        nam->setObjectName(u"raytraceCamera"_s);
    }
    QUrl url(this->backendUrl);
    url.setPath(u"/v1/render/%1/camera"_s.arg(this->m_remoteView->renderSessionId()));
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, this->backendUrl,
                                       BackendClient(this->backendUrl, this->backendToken).token(),
                                       this->remoteSessionId);
    QNetworkReply *reply = nam->get(req);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, done]() {
        reply->deleteLater();
        const QByteArray raw = reply->readAll();
        const QJsonObject body = QJsonDocument::fromJson(raw).object();
        if (reply->error() == QNetworkReply::NoError) {
            done(body, QString());
            return;
        }
        // A backend older than the ray-traced views has no camera route: its
        // bare "Not Found" would say nothing.
        const QString missing =
                visivo::missingRouteMessage(this->backendUrl, reply, raw, u"ray-traced views"_s);
        done({}, !missing.isEmpty()
                         ? missing
                         : u"No camera for the ray-traced view: "_s
                                   + body.value(u"detail"_s).toString(reply->errorString()));
    });
}

QStringList vtkWindowCatalogue3D::numericColumns() const
{
    QStringList names;
    for (const Catalogue3DFieldInfo &field : this->schema.fields)
        if (field.type != u"string"_s)
            names << field.name;
    return names;
}

// ── Ray-traced light: the view on the GPU (issues #101, #159) ───────────────

void vtkWindowCatalogue3D::showRenderPage(int index)
{
    this->m_renderPage = index;
    if (!this->m_renderStack)
        return;
    // The ray-traced view once it has its camera (it is asked for when the
    // view is turned on, and the page changes when it is in).
    if (this->geometryMode == GeometryMode::Raytraced && this->m_rtView
        && !this->m_rtView->camera().isEmpty())
        this->m_renderStack->setCurrentWidget(this->m_rtView);
    else if (this->geometryMode == GeometryMode::Components && this->m_layersView
             && !this->m_layersView->camera().isEmpty())
        this->m_renderStack->setCurrentWidget(this->m_layersView);
    else
        this->m_renderStack->setCurrentIndex(index);
}

void vtkWindowCatalogue3D::leaveRaytraced(const QString &why)
{
    // Unchecked as the user would: updateGeometryMode puts the shape back.
    if (this->m_rtLightCheck && this->m_rtLightCheck->isChecked())
        this->m_rtLightCheck->setChecked(false);
    this->statusBar()->showMessage(why, 10000);
}

void vtkWindowCatalogue3D::takeRayCamera(const QJsonObject &cam)
{
    // The ray-traced or components view is turned off: this window's view takes
    // the camera it was turned to, and the backend's when that is the view shown.
    const auto v = [&](const QString &k, int i) {
        return cam.value(k).toArray().at(i).toDouble();
    };
    vtkCamera *c = this->renderer->GetActiveCamera();
    c->SetPosition(v(u"position"_s, 0), v(u"position"_s, 1), v(u"position"_s, 2));
    c->SetFocalPoint(v(u"focal_point"_s, 0), v(u"focal_point"_s, 1), v(u"focal_point"_s, 2));
    c->SetViewUp(v(u"view_up"_s, 0), v(u"view_up"_s, 1), v(u"view_up"_s, 2));
    // The projection too: a parallel view's zoom is its scale.
    if (cam.contains(u"view_angle"_s))
        c->SetViewAngle(cam.value(u"view_angle"_s).toDouble(30.0));
    if (cam.contains(u"parallel"_s))
        c->SetParallelProjection(cam.value(u"parallel"_s).toBool() ? 1 : 0);
    if (cam.value(u"parallel_scale"_s).toDouble() > 0.0)
        c->SetParallelScale(cam.value(u"parallel_scale"_s).toDouble());
    this->renderer->ResetCameraClippingRange();
    // This camera was framed for the shape of the view it comes from, the stack's: the local
    // widget (hidden, so at an older size) must not scale it again when it is shown.
    if (this->m_renderStack && this->m_renderStack->width() > 0 && this->m_renderStack->height() > 0)
        this->m_localAspect = static_cast<double>(this->m_renderStack->width()) / this->m_renderStack->height();
    if (this->renderWindow)
        this->renderWindow->Render();
    if (this->m_remoteView && this->m_remoteWidget && this->m_renderStack
        && this->m_renderStack->widget(this->m_renderPage) == this->m_remoteWidget) {
        QVariantMap command = cam.toVariantMap();
        command.insert(u"type"_s, u"set_camera"_s);
        this->m_remoteView->send(command);
    }
}

void vtkWindowCatalogue3D::setRaytraced(bool on)
{
    this->enablePointOnlyControls(!on);
    if (on)
        this->updateSplatPass();   // nothing local is drawn meanwhile
    if (!on) {
        if (this->m_rtCard)
            this->m_rtCard->hide();
        if (this->m_rtView && this->m_renderStack
            && this->m_renderStack->currentWidget() == this->m_rtView) {
            // Back to the view the camera was turned to: this window's, and
            // the backend's when that is the view shown.
            const QJsonObject cam = this->m_rtView->camera();
            if (!cam.isEmpty())
                this->takeRayCamera(cam);
            this->showRenderPage(this->m_renderPage);
            this->refreshColorbar();
        }
        // Taken by the view shown again, if it was on show: forgotten.
        if (this->m_rtView)
            this->m_rtView->clearCamera();
        return;
    }
    if (this->remoteDatasetId.isEmpty() || !this->m_renderStack) {
        this->statusBar()->showMessage(
                u"The ray-traced view is prepared by the backend, and this table is not open "
                u"there."_s, 6000);
        // Not reached from updateGeometryMode, which clears the check for such
        // a table before it gets here.
        return;
    }
    if (!this->m_rtPanel) {
        // The size it starts on is the component's own smoothing lengths when the backend
        // declares them (a Gadget gas's HSML), as the backend would size a request that names none.
        this->m_rtPanel = new RaytraceSettingsPanel(
                this->numericColumns(),
                this->m_componentMetadata.value(u"smoothing_column"_s).toString());
        // A periodic snapshot's box: its neighbours may wrap round it.
        this->m_rtPanel->setPeriodicBoxKnown(visivo::periodicBoxKnown(this->m_snapshotMetadata));
        // Where the view's own encoding is: below the shape, in the sidebar.
        // A section like the others of the dock (#684).
        auto *rtSection = new visivo::dock::CollapsibleSection(u"RAY-TRACED"_s, true, false);
        rtSection->setObjectName(u"raytraceCard"_s);
        this->m_rtCard = rtSection;
        auto *cardLayout = rtSection->contentLayout();
        cardLayout->addWidget(this->m_rtPanel);
        // What the picture is read by, over the view and on what is saved.
        auto *boxCheck = new QCheckBox(u"Box"_s);
        boxCheck->setChecked(true);
        boxCheck->setToolTip(u"The data's bounding box"_s);
        auto *barCheck = new QCheckBox(u"Colour bar"_s);
        barCheck->setChecked(true);
        barCheck->setToolTip(u"The colours' scale: the view's colour column, or a map's "
                             u"density or quantity"_s);
        auto *showRow = new QHBoxLayout;
        showRow->addWidget(boxCheck);
        showRow->addWidget(barCheck);
        showRow->addStretch(1);
        cardLayout->addLayout(showRow);
        auto *outHdr = new QLabel(u"Output"_s, this->m_rtCard);
        outHdr->setStyleSheet(u"font-weight: 600; color: #64748b;"_s);
        cardLayout->addWidget(outHdr);
        if (this->m_vizPageLayout && this->m_reprCard)
            this->m_vizPageLayout->insertWidget(
                    this->m_vizPageLayout->indexOf(this->m_reprCard) + 1, this->m_rtCard);
        QPointer<vtkWindowCatalogue3D> self(this);
        RaytraceViewport::Source source;
        source.backendUrl = this->backendUrl;
        source.token = this->backendToken;
        source.sessionId = this->remoteSessionId;
        source.request = [self]() {
            if (!self)
                return QJsonObject();
            QJsonObject req = self->raytraceViewState();
            req.insert(u"dataset_id"_s, self->remoteDatasetId);
            const QJsonObject fields = self->m_rtPanel->fields();
            for (auto it = fields.begin(); it != fields.end(); ++it)
                req.insert(it.key(), it.value());
            return req;
        };
        source.tone = [self]() {
            if (!self)
                return ParticleGLView::Tone();
            QJsonObject colour = self->raytraceViewState().value(u"colour"_s).toObject();
            // For the bar of the picture only: not part of the backend's request.
            if (self->m_colourConstant)
                colour.insert(u"constant"_s, *self->m_colourConstant);
            // The bar names the column with its unit, as the window's own bar does (#642).
            // The speed takes the unit of its velocity columns (#738).
            const QString field = colour.value(u"field"_s).toString();
            if (!field.isEmpty())
                colour.insert(u"bar_title"_s,
                              visivo::pointtable::colourBarFieldTitle(
                                      field, self->velocityColumnNames(),
                                      self->m_componentMetadata.value(u"units"_s).toObject()));
            return self->m_rtPanel->gpuTone(colour);
        };
        source.toneJson = [self](double base) {
            return self ? self->m_rtPanel->tone(base) : QJsonObject();
        };
        source.typeColumn = visivo::particleTypeColumn(this->numericColumns());
        this->m_rtView = new RaytraceViewport(source, this->m_renderStack);
        QObject::connect(this->m_rtView, &RaytraceViewport::typeFilterRequested, this,
                         &vtkWindowCatalogue3D::addAndApplyFilter);
        QObject::connect(this->m_rtView, &RaytraceViewport::cameraChanged, this,
                         &vtkWindowCatalogue3D::broadcastComparisonRaytraceCamera);
        this->m_renderStack->addWidget(this->m_rtView);
        // Its pages (the GPU view, or the backend's frames) take the mouse:
        // a double-click on a marker selects it there too (eventFilter). Not
        // the loading overlay over them, which has nothing to pick.
        for (QWidget *page : this->m_rtView->findChildren<QWidget *>(
                     QString(), Qt::FindDirectChildrenOnly))
            if (page->inherits("ParticleGLView") || page->inherits("QLabel"))
                page->installEventFilter(this);
        const auto overlayShown = [self, boxCheck, barCheck]() {
            if (self && self->m_rtView)
                self->m_rtView->setOverlayShown(boxCheck->isChecked(), barCheck->isChecked());
        };
        QObject::connect(boxCheck, &QCheckBox::toggled, this, overlayShown);
        QObject::connect(barCheck, &QCheckBox::toggled, this, overlayShown);

        // Stills and movies of the view, rendered by the backend.
        RaytraceOutput::Source out;
        out.backendUrl = this->backendUrl;
        out.token = this->backendToken;
        out.sessionId = this->remoteSessionId;
        out.request = source.request;
        out.tone = source.toneJson;
        out.stillInViewShape = true;   // a pane keeps its picture area after Render Still (#738)
        out.camera = [self]() {
            return self && self->m_rtView ? self->m_rtView->camera() : QJsonObject();
        };
        out.viewExposure = [self]() {
            return self && self->m_rtView ? self->m_rtView->autoExposure() : 0.0;
        };
        out.overlay = [self]() {
            if (!self || !self->m_rtView)
                return visivo::RaytraceOverlay();
            visivo::RaytraceOverlay o = self->m_rtView->overlay();
            // A caption alone is wrapped or left out in the file as beside this view.
            if (self->m_renderHost)
                o.stripViewWidth = self->m_renderHost->width();
            return o;
        };
        // Its colour bar stands in the strip beside the view, not over the picture (#682).
        QObject::connect(this->m_rtView, &RaytraceViewport::overlayChanged, this,
                         [self]() { if (self) self->refreshRaytraceBar(); });
        out.simulation = [self]() {
            return self ? self->simulationContext() : visivo::SimulationContext();
        };
        // The group's maps, saved together (#393): the quantities its panes show as
        // projected maps, and what they are of.
        out.mapColumns = [self]() { return self ? self->mapQuantityColumns() : QStringList(); };
        out.mapLabel = [self]() { return self ? self->objectMapsLabel() : QString(); };
        out.mapFraming = [self]() { return self ? self->objectMapsFraming() : QString(); };
        out.viewSize = [self]() {
            return self && self->m_renderStack ? self->m_renderStack->size() : QSize(16, 9);
        };
        this->m_rtOutput = new RaytraceOutput(std::move(out), this->m_rtCard);
        cardLayout->addWidget(this->m_rtOutput);
        QObject::connect(this->m_rtOutput, &RaytraceOutput::showStill, this->m_rtView,
                         &RaytraceViewport::showStill);
        QObject::connect(this->m_rtOutput, &RaytraceOutput::message, this,
                         [this](const QString &text) {
                             this->statusBar()->showMessage(text, 10000);
                         });
        QObject::connect(this->m_rtView, &RaytraceViewport::stillDismissed, this->m_rtOutput,
                         &RaytraceOutput::stillDismissed);
        QObject::connect(this->m_rtView, &RaytraceViewport::message, this,
                         [this](const QString &text) {
                             this->statusBar()->showMessage(text, 8000);
                         });
        // A backend without the particle routes draws nothing: the view goes
        // off (back to the shape) rather than stay black, and the line says why.
        QObject::connect(this->m_rtView, &RaytraceViewport::unavailable, this,
                         [this](const QString &text) { this->leaveRaytraced(text); });
        QObject::connect(this->m_rtPanel, &RaytraceSettingsPanel::particlesChanged,
                         this->m_rtView, &RaytraceViewport::refresh);
        // The depth of a projected map is the comparison group's, as the shape is (#393).
        QObject::connect(this->m_rtPanel, &RaytraceSettingsPanel::particlesChanged, this,
                         &vtkWindowCatalogue3D::broadcastComparisonRepresentation);
        QObject::connect(this->m_rtPanel, &RaytraceSettingsPanel::toneChanged, this, [this]() {
            this->m_rtView->retone();
            this->m_rtOutput->toneChanged();   // a still on show, graded again
        });
    }
    // Built after the page was fitted to the column: its controls take the
    // dock's field size too.
    WorkspaceChrome::fitControlsToColumn(this->m_rtCard);
    this->m_rtCard->show();
    if (this->m_colorbar)
        this->m_colorbar->hide();   // the picture is graded, not a colour scale
    // A camera the caller framed (Object maps): taken as it is. The backend's view may not
    // have received it yet (its camera commands are throttled), so asking it would bring
    // back the old one.
    if (!this->m_rtCameraOverride.isEmpty()) {
        const QJsonObject camera = std::exchange(this->m_rtCameraOverride, QJsonObject());
        // A camera fetch already on its way must not land on top of this framing.
        ++this->m_rtCameraRequest;
        this->m_rtView->setCamera(camera);
        this->m_rtView->refresh();
        this->m_renderStack->setCurrentWidget(this->m_rtView);
        return;
    }
    if (this->m_renderStack->currentWidget() == this->m_rtView) {
        this->m_rtView->refresh();
        return;
    }
    // The camera of the view on screen before it is replaced: the backend
    // view's, when that is the one shown. The page changes once it is in, so
    // a failed request leaves the view shown as it was, and turning the check
    // off meanwhile finds no ray-traced page to take an older camera from.
    const quint64 request = ++this->m_rtCameraRequest;
    this->viewCamera([self = QPointer<vtkWindowCatalogue3D>(this), request](
                             const QJsonObject &camera, const QString &error) {
        if (!self || !self->m_rtView || request != self->m_rtCameraRequest
            || self->geometryMode != GeometryMode::Raytraced)
            return;   // turned off, or asked again, while it was on its way
        if (camera.isEmpty()) {
            self->leaveRaytraced(error);   // nothing to draw it from
            return;
        }
        self->m_rtView->setCamera(camera);
        self->m_rtView->refresh();
        self->m_renderStack->setCurrentWidget(self->m_rtView);
    });
}

void vtkWindowCatalogue3D::enablePointOnlyControls(bool enabled)
{
    // The ray-traced view has its own size and light, and draws neither the
    // shapes, labels, axes nor the box: the rows that set them would do nothing
    // there. Disabled rather than hidden, so the sidebar does not jump and they
    // are where they were when the view is drawn again.
    const auto enableRow = [enabled](QWidget *field) {
        if (!field)
            return;
        field->setEnabled(enabled);
        visivo::dock::setRowEnabled(field, enabled);   // the label with it
    };
    enableRow(ui->sliderScale);
    enableRow(this->comboRenderBudget);
    enableRow(this->comboSizeMode);
    if (this->comboGeometry)
        this->comboGeometry->setEnabled(enabled);
    if (ui->chkLabels)
        ui->chkLabels->setEnabled(enabled);
    if (this->m_sceneCard)
        this->m_sceneCard->setEnabled(enabled);
}

// Save View As… (#528). The local render is read back at the size asked for; the axes
// box is VTK's in this view, so a PNG keeps it as on screen and a PDF or SVG redraws it
// as vectors. The colour bar is a Qt overlay, drawn over the picture. A view rendered
// on the server gives the frame it last streamed.
void vtkWindowCatalogue3D::saveViewAs3d()
{
    const QWidget *page = this->m_renderStack ? this->m_renderStack->currentWidget() : nullptr;
    if (page && page == this->m_layersView && this->m_layersOutput) {
        // Rendered on the backend, from every particle, at the output's size.
        this->m_layersOutput->saveStill();
        return;
    }
    if (page && page == this->m_rtView) {
        QMessageBox::information(this, u"Save View As"_s,
                                 u"The ray-traced view saves its pictures from its own "
                                 u"output controls, at up to 8K."_s);
        return;
    }
    const bool remote = page && page == this->m_remoteWidget;

    visivo::SaveViewSource source;
    source.name = QFileInfo(this->filepath).completeBaseName();
    if (remote) {
        source.view = this->m_remoteWidget;
        source.frame = this->m_remoteWidget->currentFrame();
    } else {
        source.view = ui->vtk;
        source.window = this->renderWindow.Get();
        source.renderer = this->renderer.Get();
        source.axes = this->cubeAxesActor.Get();
        source.hideInScene = visivo::renderexport::sceneHider({ this->cubeAxesActor.Get() },
                                                              this->axesWidget.Get());
    }
    // The strip of the bar is added beside the picture, as on screen (#682).
    if (this->m_barColumn) {
        const ColourBarColumn::Snapshot strip = this->m_barColumn->snapshot();
        if (!strip.bars.isEmpty()) {
            source.colourbar = [strip](QPainter &painter, const QSize &size) {
                ColourBarColumn::paint(painter, size, strip);
            };
            source.colourbarColumn = strip.width;
            source.colourbarBackground = strip.background;
        }
    }
    const QString saved = visivo::saveViewAs(source);
    if (!saved.isEmpty())
        this->statusBar()->showMessage(u"Saved %1"_s.arg(QDir::toNativeSeparators(saved)), 8000);
}

void vtkWindowCatalogue3D::onRenderStackVisibility(bool visible)
{
    if (visible) {
        if (this->m_streamPauseTimer)
            this->m_streamPauseTimer->stop();
        if (this->m_remoteView && this->m_remoteView->isPaused())
            this->m_remoteView->resume();
        return;
    }
    if (!this->m_remoteView)
        return;
    // Not at once: a layout change moves the views through hidden for a moment.
    if (!this->m_streamPauseTimer) {
        this->m_streamPauseTimer = new QTimer(this);
        this->m_streamPauseTimer->setSingleShot(true);
        QObject::connect(this->m_streamPauseTimer, &QTimer::timeout, this, [this]() {
            const vtkWindowCatalogue3D *host = this->paneHostOrSelf();
            if (this->m_remoteView && this->m_renderStack
                && visivo::particlepanes::pauseStream(host->livePaneCount() > 1,
                                                      this->m_renderStack->isVisible(),
                                                      host->isVisible() && !host->isMinimized()))
                this->m_remoteView->pause();
        });
    }
    this->m_streamPauseTimer->start(visivo::particlepanes::kPauseGraceMs);
}
