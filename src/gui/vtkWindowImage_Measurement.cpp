#include "vtkWindowImage.h"

#include "vtk/LutScale.h"
#include "ui_vtkWindowImage.h"
#include "CubeViewportGeometry.h"

#include "app/BackendClient.h"
#include "app/DatasetBeam.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "CatalogueTableModel.h"
#include "ColorMaps.h"
#include "CatalogueOverlayUtils.h"
#include "DiagnosticsWindow.h"
#include "ImageLayerController.h"
#include "ImageLayerImportService.h"
#include "ImageLayerLoadTask.h"
#include "LUTCustomizerDialog.h"
#include "LayerListModel.h"
#include "ProfileWidget.h"
#include "RemoteFileBrowserDialog.h"
#include "qcustomplot.h"
#include "SidebarPanel.h"
#include "theme/SegmentedToggle.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "ToolResultDialog.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"

#include <vtkCamera.h>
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
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDebug>
#include <QScopeGuard>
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
#include <QSignalBlocker>
#include <QPlainTextEdit>
#include <QDialog>
#include <QSlider>
#include <QStringList>
#include <QToolBar>
#include <QToolButton>
#include <QTableView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <cstring>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)

// ── Measurement ──
// Extracted verbatim from vtkWindowImage.cpp. Ruler / angle measurement overlay + histogram panel.

void vtkWindowImage::setMeasurementMode(MeasurementMode mode)
{
    // However this function returns, the strip ends up showing the state it
    // left behind — including the early returns.
    const QScopeGuard syncStrip([this]() { this->syncModeStrip(); });
    if (m_measMode == mode) return;

    // Same order of precedence as everywhere else: a pending annotation would
    // swallow the first click of the measurement.
    if (this->m_annotPlaceMode != AnnotPlaceMode::None)
        this->cancelAnnotationPlacement();
    if (this->probeModeActive && ui->actionProfile->isChecked())
        ui->actionProfile->setChecked(false);
    if (this->regionMode != RegionMode::None) {
        QAction *actions[] = { actionBoxRegion, actionCircleRegion,
                               actionPolygonRegion, actionAnnulusRegion,
                               actionPointRegion, actionLineRegion, actionPolylineRegion };
        for (auto *a : actions) {
            if (a && a->isChecked()) a->setChecked(false);
        }
    }

    m_measMode = mode;
    clearMeasurement();
    this->updateViewHint();
    if (mode == MeasurementMode::None) {
        setInteractorStyleImage();
        ui->vtk->setCursor(Qt::ArrowCursor);
    } else {
        setInteractorStyleRegion();
        ui->vtk->setCursor(Qt::CrossCursor);
    }
}

void vtkWindowImage::addMeasurementPoint(int voxelX, int voxelY)
{
    const int needed = (m_measMode == MeasurementMode::Ruler) ? 2 : 3;
    // A click after a finished measurement starts the next one.
    if (static_cast<int>(m_measPoints.size()) >= needed) {
        m_measPoints.clear();
        m_measHover.reset();   // the pointer position of the old measurement
    }
    m_measPoints.push_back({ voxelX, voxelY });
    this->refreshMeasurementOverlay();
    this->updateViewHint();
    this->syncModeStrip();   // the hint says which point is next
    this->updateDeleteAction();
    if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::updateMeasurementPreview(double worldX, double worldY)
{
    const int needed = (m_measMode == MeasurementMode::Ruler) ? 2 : 3;
    if (m_measMode == MeasurementMode::None || m_measPoints.empty()
        || static_cast<int>(m_measPoints.size()) >= needed)
        return;
    m_measHover = std::array<double, 2>{ worldX, worldY };
    this->refreshMeasurementOverlay();
}

void vtkWindowImage::refreshMeasurementOverlay()
{
    // Stored measurement points are 0-based *display* voxel indices; the ruler
    // renders in world coordinates and angularSeparationDeg needs full-res pixel
    // indices. Map voxel → world (== full-res pixel via the image spacing) so
    // both are correct when the displayed image is decimated. No-op for a
    // full-res image (spacing 1, origin 0, extent0 0 → world == voxel).
    double mo[3] = { 0., 0., 0. };
    double ms[3] = { 1., 1., 1. };
    int me[6] = { 0, 0, 0, 0, 0, 0 };
    if (this->layers) {
        if (auto *img = this->layers->getImageData(this->layers->getMasterIndex())) {
            img->GetOrigin(mo);
            img->GetSpacing(ms);
            img->GetExtent(me);
        }
    }
    // me[] = {xmin, xmax, ymin, ymax, zmin, zmax}: Y must use me[2] (ymin), not me[1] (xmax).
    const auto toWorld = [&](const std::array<int, 2> &p) -> std::array<double, 2> {
        return { mo[0] + (p[0] - me[0]) * ms[0], mo[1] + (p[1] - me[2]) * ms[1] };
    };

    // The points placed, and the pointer as the one still to come (the rubber band, from the
    // first click on, as the polyline has): the distance or the angle is read live.
    const int needed = (m_measMode == MeasurementMode::Ruler) ? 2 : 3;
    std::vector<std::array<double, 2>> pts;
    for (const auto &p : m_measPoints)
        pts.push_back(toWorld(p));
    const bool previewing = static_cast<int>(pts.size()) < needed && m_measHover.has_value()
            && !pts.empty();
    if (previewing)
        pts.push_back(*m_measHover);

    m_measLineActor1->VisibilityOff();
    m_measLineActor2->VisibilityOff();
    if (m_measLabelActor)
        m_measLabelActor->VisibilityOff();

    if (m_measMode == MeasurementMode::Ruler && pts.size() >= 2) {
        const auto a = pts[0];
        const auto b = pts[1];
        m_measLine1->SetPoint1(a[0], a[1], 0.0);
        m_measLine1->SetPoint2(b[0], b[1], 0.0);
        m_measLineActor1->VisibilityOn();

        const double dx = b[0] - a[0];
        const double dy = b[1] - a[1];
        const double pixDist = std::sqrt(dx * dx + dy * dy);
        QString label = QStringLiteral("%1 px").arg(pixDist, 0, 'f', 1);

        const double angDeg = angularSeparationDeg(a[0], a[1], b[0], b[1]);
        if (angDeg >= 0.0) {
            label += QStringLiteral("  (%1)").arg(angDeg < 1.0
                                                          ? visivo::beam::formatAngularSize(angDeg)
                                                          : QStringLiteral("%1°").arg(angDeg, 0, 'f', 4));
        }

        if (m_measLabelActor) {
            m_measLabelActor->SetInput(label.toStdString().c_str());
            m_measLabelActor->GetPositionCoordinate()->SetCoordinateSystemToWorld();
            m_measLabelActor->SetPosition((a[0] + b[0]) / 2.0 + 3.0,
                                           (a[1] + b[1]) / 2.0 + 3.0);
            m_measLabelActor->VisibilityOn();
        }
    } else if (m_measMode == MeasurementMode::Angle && pts.size() >= 2) {
        // The first arm from the first click; the second arm joins at the third point,
        // which is the pointer until it is clicked.
        const auto a = pts[0];
        const auto b = pts[1];
        m_measLine1->SetPoint1(a[0], a[1], 0.0);
        m_measLine1->SetPoint2(b[0], b[1], 0.0);
        m_measLineActor1->VisibilityOn();
        if (pts.size() >= 3) {
            const auto c = pts[2];
            m_measLine2->SetPoint1(b[0], b[1], 0.0);
            m_measLine2->SetPoint2(c[0], c[1], 0.0);
            m_measLineActor2->VisibilityOn();

            const double bax = a[0] - b[0], bay = a[1] - b[1];
            const double bcx = c[0] - b[0], bcy = c[1] - b[1];
            const double dot = bax * bcx + bay * bcy;
            const double magBA = std::sqrt(bax * bax + bay * bay);
            const double magBC = std::sqrt(bcx * bcx + bcy * bcy);
            double angleDeg = 0.0;
            if (magBA > 0.0 && magBC > 0.0)
                angleDeg = std::acos(std::clamp(dot / (magBA * magBC), -1.0, 1.0)) * 180.0 / M_PI;

            const QString label = QStringLiteral("%1°").arg(angleDeg, 0, 'f', 2);
            if (m_measLabelActor) {
                m_measLabelActor->SetInput(label.toStdString().c_str());
                m_measLabelActor->GetPositionCoordinate()->SetCoordinateSystemToWorld();
                m_measLabelActor->SetPosition(b[0] + 5.0, b[1] + 5.0);
                m_measLabelActor->VisibilityOn();
            }
        }
    }
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::clearMeasurement()
{
    m_measPoints.clear();
    m_measHover.reset();
    m_measLineActor1->VisibilityOff();
    m_measLineActor2->VisibilityOff();
    if (m_measLabelActor) m_measLabelActor->VisibilityOff();
    this->updateDeleteAction();
    this->syncModeStrip();   // its hint names the next point, and updates the view hint
    if (ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
}

double vtkWindowImage::angularSeparationDeg(double vx1, double vy1, double vx2, double vy2) const
{
    if (!remoteHasCelestialAxes()) return -1.0;
    double lon1 = 0.0, lat1 = 0.0, lon2 = 0.0, lat2 = 0.0;
    if (!remoteNativeSkyAt(vx1, vy1, lon1, lat1) || !remoteNativeSkyAt(vx2, vy2, lon2, lat2))
        return -1.0;

    const double deg2rad = M_PI / 180.0;
    const double dlon = (lon2 - lon1) * deg2rad;
    const double la1 = lat1 * deg2rad;
    const double la2 = lat2 * deg2rad;
    const double a = std::sin(dlon / 2.0);
    const double b = std::sin((la2 - la1) / 2.0);
    const double h = b * b + std::cos(la1) * std::cos(la2) * a * a;
    return 2.0 * std::asin(std::sqrt(std::clamp(h, 0.0, 1.0))) * 180.0 / M_PI;
}

