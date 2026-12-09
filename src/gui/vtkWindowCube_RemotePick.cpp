// vtkWindowCube_RemotePick.cpp
// Pick Spectrum on Plane Click in the Remote 3-D view. The view there is a
// picture the backend drew, so the VTK interactor the local pick listens on sits
// in a hidden widget and never sees the click. The click is taken from the
// picture instead (RemoteRenderWidget::viewClicked), cut with the cutting plane
// the backend draws through the camera it reports (PlaneRayPick.h), and the
// voxel found goes through the same last stage as a local plane hit.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "PlaneRayPick.h"
#include "RemoteRenderWidget.h"

#include <QPointer>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>

using namespace Qt::StringLiterals;

void vtkWindowCube::handleRemotePlanePick(const QPointF &widgetPos)
{
    if (!this->actionPickSpectrum3d || !this->actionPickSpectrum3d->isChecked()
        || !this->m_remoteRenderWidget || !this->m_renderStack
        || this->m_renderStack->currentWidget() != this->m_remoteRenderContainer
        || this->m_renderSessionId.isEmpty() || !this->m_remoteRenderWidget->isLive())
        return;

    // The backend draws one cutting plane, across the z axis (a simulation
    // volume sliced along x or y moves only the local plane, #524), and only
    // when it is shown: without it there is nothing under the click to read.
    if (!this->sliceAlongZ()) {
        this->statusBar()->showMessage(
                u"Pick Spectrum reads the cutting plane across the spectral axis; "
                u"slice the cube along it, or pick in the Local view."_s, 5000);
        return;
    }
    if (!this->actionShowCuttingPlane || !this->actionShowCuttingPlane->isChecked()) {
        this->statusBar()->showMessage(
                u"Pick Spectrum reads the cutting plane in the Remote view: show it "
                u"(View > Show Cutting Plane), then click on it."_s, 5000);
        return;
    }

    // The picture the camera drew sits inside the widget with bars on two
    // sides (the frame is fitted at its own aspect): the click is taken
    // relative to it, y counted up as the projection does.
    const QRect picture = this->m_remoteRenderWidget->frameRect();
    if (picture.width() <= 0 || picture.height() <= 0
        || !picture.contains(widgetPos.toPoint()))
        return;   // on a bar
    const double u = (widgetPos.x() - picture.left()) / picture.width();
    const double v = 1.0 - (widgetPos.y() - picture.top()) / picture.height();
    const double aspect = double(picture.width()) / double(picture.height());
    const int nx = std::max(1, this->remoteDatasetWidth);
    const int ny = std::max(1, this->remoteDatasetHeight);

    // The answer comes later than the click, from the backend over HTTP, while
    // the commands that move the view go on the stream's own channel: the two
    // are not ordered. So the request waits for the view to be still (a turn,
    // zoom or preset sent just before the click has then reached the backend),
    // and the answer is used only if the view it was asked for is the view
    // there now (RemotePickGuard.h). The frame carries no camera and the
    // stream has no reply channel for a camera query, so this is the ordering
    // the viewer can give without a new backend command.
    ++this->m_remotePickRequest;
    const visivo::planepick::ViewRevision asked = this->remotePickRevision();
    constexpr int kSettleMs = 300;
    const int wait = visivo::planepick::settleWaitMs(
            this->m_remoteRenderWidget->msSinceViewCommand(), kSettleMs);
    QPointer<vtkWindowCube> guard(this);
    // Closed, the tool put away, or the view moved on since the click.
    const auto stale = [guard, asked]() {
        if (!guard || !guard->actionPickSpectrum3d || !guard->actionPickSpectrum3d->isChecked())
            return true;
        return !visivo::planepick::answerStillValid(asked, guard->remotePickRevision());
    };
    // A newer click is its own answer; any other change is the user's to hear.
    const auto dropped = [guard, asked]() {
        if (guard && asked.click == guard->m_remotePickRequest)
            guard->statusBar()->showMessage(
                    u"The view changed before the pick finished: click the plane again."_s, 3000);
    };
    const auto askCamera = [guard, asked, stale, dropped, u, v, aspect, nx, ny]() {
        if (stale()) {
            dropped();
            return;
        }
        guard->requestRemoteViewCamera(
                u"picking on the plane"_s, u"the 3-D view"_s,
                [guard, asked, stale, dropped, u, v, aspect, nx, ny](const QJsonObject &json,
                                                                    const QString &error) {
                    if (stale()) {
                        dropped();
                        return;
                    }
                    const std::optional<visivo::framing::Camera> camera =
                            visivo::framing::cameraFromJson(json);
                    if (!camera) {
                        guard->statusBar()->showMessage(
                                error.isEmpty() ? u"The 3-D view has no camera to pick with yet."_s
                                                : error,
                                5000);
                        return;
                    }
                    // The plane the click was made against; the guard has seen
                    // to it that the controls are still on it.
                    const int channel = asked.channel;
                    const auto hit =
                            visivo::planepick::pickPlane(*camera, aspect, u, v, channel, nx, ny);
                    if (!hit) {
                        guard->statusBar()->showMessage(
                                u"Click on the cutting plane to pick its spectrum."_s, 3000);
                        return;
                    }
                    if (!hit->inside) {
                        guard->statusBar()->showMessage(u"Pick outside cube bounds."_s, 1500);
                        return;
                    }
                    // Into the 3-D view's own coordinates, so that what follows
                    // is the local plane hit's: the same voxel, spectrum and text.
                    const double world[3] = { guard->cubeToDisplay(hit->x),
                                              guard->cubeToDisplay(hit->y),
                                              guard->cubeToDisplay(double(channel)) };
                    guard->applySpectrumPick(world, true, -1, false, channel);
                });
    };
    if (wait > 0)
        QTimer::singleShot(wait, this, askCamera);
    else
        askCamera();
}

visivo::planepick::ViewRevision vtkWindowCube::remotePickRevision() const
{
    visivo::planepick::ViewRevision r;
    r.click = this->m_remotePickRequest;
    r.session = this->m_renderSessionId;
    r.remoteShown = this->m_renderStack && this->m_remoteRenderContainer
            && this->m_renderStack->currentWidget() == this->m_remoteRenderContainer;
    // The plane the backend shows: the channel the slice controls are on, as
    // the local plane pick reads it.
    r.channel = this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
    r.viewCommands =
            this->m_remoteRenderWidget ? this->m_remoteRenderWidget->viewCommandCount() : 0;
    return r;
}
