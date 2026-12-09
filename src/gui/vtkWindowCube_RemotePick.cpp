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
    // The plane the backend shows: the channel the slice controls are on, as
    // the local plane pick reads it.
    const int channel = this->clampRemoteSliceIndex(ui->spinSlice->value() - 1);
    const int nx = std::max(1, this->remoteDatasetWidth);
    const int ny = std::max(1, this->remoteDatasetHeight);

    // The camera now, from the backend, rather than a copy kept from the last
    // turn: it answers after every command sent before this request, so a
    // preset, a reset or a turn still in flight are all in it.
    const quint64 request = ++this->m_remotePickRequest;
    QPointer<vtkWindowCube> guard(this);
    this->requestRemoteViewCamera(
            u"picking on the plane"_s, u"the 3-D view"_s,
            [guard, request, u, v, aspect, channel, nx, ny](const QJsonObject &json,
                                                            const QString &error) {
                // A newer click, a closed window, the tool put away or the view
                // switched to Local while the camera was on its way.
                if (!guard || request != guard->m_remotePickRequest
                    || !guard->actionPickSpectrum3d || !guard->actionPickSpectrum3d->isChecked()
                    || !guard->m_renderStack
                    || guard->m_renderStack->currentWidget() != guard->m_remoteRenderContainer)
                    return;
                const std::optional<visivo::framing::Camera> camera =
                        visivo::framing::cameraFromJson(json);
                if (!camera) {
                    guard->statusBar()->showMessage(
                            error.isEmpty() ? u"The 3-D view has no camera to pick with yet."_s
                                            : error,
                            5000);
                    return;
                }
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
                // Into the 3-D view's own coordinates, so that what follows is
                // the local plane hit's: the same voxel, spectrum and text.
                const double world[3] = { guard->cubeToDisplay(hit->x), guard->cubeToDisplay(hit->y),
                                          guard->cubeToDisplay(double(channel)) };
                guard->applySpectrumPick(world, true, -1, false);
            });
}
