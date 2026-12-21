#include "vtkWindowCube.h"
#include "FileSheet.h"
#include "OverlayFilePicker.h"
#include "CatalogueReproject.h"
#include "ui_vtkWindowCube.h"
#include "CubeViewportGeometry.h"

#include "qcustomplot.h"
#include "ColorMaps.h"
#include "ChannelOverlay.h"
#include "CubeUiAssembler.h"
#include "CubeVRController.h"
#include "DiagnosticsWindow.h"
#include "theme/SegmentedToggle.h"
#include "CatalogueOverlayUtils.h"
#include "CatalogueOverlayPolicy.h"
#include "CatalogueTableModel.h"
#include "OverlayTreeRows.h"
#include "LUTCustomizerDialog.h"
#include "MomentMapController.h"
#include "NoiseController.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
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
#include <QGuiApplication>
#include <QScopedValueRollback>
#include <QMessageBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QSizePolicy>
#include <QGroupBox>
#include <QSlider>
#include <QSpinBox>
#include <QTableView>
#include <QTreeView>
#include <QThread>
#include <QtConcurrentRun>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;

// ── Catalogue overlay ────────────────────────────────────────────────────────
// Extracted verbatim from vtkWindowCube.cpp. Loads/renders DS9/CSV source
// catalogues as an interactive overlay (table, labels, hover, selection).

namespace {
constexpr double pi = 3.14159265358979323846;  // local copy for buildEllipsePolyline
constexpr double catalogueMarkerHalfSize = 3.0;
constexpr int maxCatalogueLabelCount = 200;
constexpr int smartCatalogueLabelMaxVisible = 24;
constexpr double smartCatalogueLabelMinPixelsPerUnit = 2.5;
constexpr double catalogueHoverDisplayThresholdPx = 10.0;

QString catalogueFrameName(CatalogueOverlayEntry::Frame frame)
{
    return frame == CatalogueOverlayEntry::Frame::Image ? QStringLiteral("image")
                                                        : QStringLiteral("sky");
}

QString catalogueShapeName(CatalogueOverlayEntry::Shape shape)
{
    return shape == CatalogueOverlayEntry::Shape::Ellipse ? QStringLiteral("ellipse")
                                                          : QStringLiteral("marker");
}

std::vector<std::array<double, 2>> buildEllipsePolyline(double centerX, double centerY, double radiusX,
                                                        double radiusY, double angleDeg, int samples = 96)
{
    std::vector<std::array<double, 2>> polyline;
    if (radiusX <= 0.0 || radiusY <= 0.0 || samples < 8) {
        return polyline;
    }
    polyline.reserve(static_cast<std::size_t>(samples + 1));
    const double angleRad = angleDeg * pi / 180.0;
    const double cosA = std::cos(angleRad);
    const double sinA = std::sin(angleRad);
    for (int i = 0; i <= samples; ++i) {
        const double t = (2.0 * pi * static_cast<double>(i)) / static_cast<double>(samples);
        const double ex = radiusX * std::cos(t);
        const double ey = radiusY * std::sin(t);
        polyline.push_back(
                { centerX + ex * cosA - ey * sinA, centerY + ex * sinA + ey * cosA });
    }
    return polyline;
}
}  // namespace

void vtkWindowCube::loadCatalogueOverlay()
{
    // From this computer or, with a remote backend, from its side. `picked` keeps
    // a copy fetched from the backend alive until the file has been read.
    const visivo::PickedTextFile picked = visivo::pickTextFileForOverlay(
            this, this->remoteBackendUrl, this->remoteBackendToken, u"Load Catalogue Overlay"_s,
            u"Catalogue tables, or region files read as regions (*.csv *.tsv *.txt *.reg *.crtf);;"
            u"Catalogue tables (*.csv *.tsv *.txt);;Region files (*.reg *.crtf);;"
            u"All files (*)"_s);
    const QString path = picked.path;
    if (path.isEmpty()) {
        return;
    }
    // A ds9 or CRTF region file is regions, not a catalogue: it goes to the
    // region list through the backend (issue #342), every shape and frame
    // placed with the cube's WCS, rather than to markers.
    if (path.endsWith(u".reg"_s, Qt::CaseInsensitive)
        || path.endsWith(u".crtf"_s, Qt::CaseInsensitive)) {
        this->importRegionsFromFile(
                path, u"Region files are read as regions (Tools \u25b8 Regions \u25b8 Import "
                      u"Region); the catalogue overlay takes tables."_s);
        return;
    }

    const CatalogueOverlayParseResult parsed = CatalogueOverlayUtils::parseFile(path);
    this->catalogueOverlayExtraFields = parsed.extraFields;
    if (!parsed.valid) {
        QMessageBox::warning(this, u"Catalogue Overlay"_s, parsed.errorMessage);
        return;
    }
    // Image-frame entries need no sky; any other is placed through it.
    if (std::any_of(parsed.entries.cbegin(), parsed.entries.cend(),
                    [](const CatalogueOverlayEntry &entry) {
                        return entry.frame != CatalogueOverlayEntry::Frame::Image;
                    })
        && this->catalogueBlockedByFrame(u"Catalogue Overlay"_s))
        return;
    if (!this->remoteHasCelestialAxes()) {
        const bool hasImageEntries = std::any_of(
                parsed.entries.cbegin(), parsed.entries.cend(), [](const CatalogueOverlayEntry &entry) {
                    return entry.frame == CatalogueOverlayEntry::Frame::Image;
                });
        if (hasImageEntries) {
            // Image-frame DS9 entries do not require WCS.
        } else {
        QMessageBox::warning(this, u"Catalogue Overlay"_s,
                             u"Catalogue overlay requires celestial WCS information."_s);
        return;
        }
    }
    // A file of the desktop's own: no longer the headset's classification (#279).
    this->m_headsetClassificationFile.clear();
    if (this->m_saveClassificationButton)
        this->m_saveClassificationButton->hide();
    if (this->catalogueTableModel)
        this->catalogueTableModel->setFrameLabel(QString());
    if (this->catalogueDock)
        this->catalogueDock->setWindowTitle(u"Catalogue"_s);
    // The full path: two files of one name from different folders are not the same catalogue.
    // A file from the backend by its path there, not by its copy in a new temporary folder.
    this->installCatalogueOverlay(parsed, picked.identity());
}

bool vtkWindowCube::installCatalogueOverlay(const CatalogueOverlayParseResult &parsed,
                                            const QString &sourceKey)
{
    // What the user hid in the overlay this replaces, kept to find the same sources again.
    const std::vector<CatalogueOverlayEntry> previousEntries = this->catalogueOverlayEntries;
    const QSet<int> previousHidden = this->catalogueOverlayHidden;
    const bool sameCatalogue = !sourceKey.isEmpty() && sourceKey == this->catalogueOverlaySourceKey;
    this->catalogueOverlayHidden.clear();
    this->catalogueOverlaySourceKey = sourceKey;
    this->catalogueOverlayFrame = parsed.frameLabel;
    this->catalogueOverlayExtraFields = parsed.extraFields;
    this->catalogueOverlayEntries.clear();
    this->catalogueOverlayPixels.clear();
    this->catalogueOverlayPolylines.clear();
    this->catalogueOverlaySourceFirstPolyline.clear();
    this->catalogueOverlaySourcePolylineCount.clear();
    this->catalogueOverlayLabels.clear();
    this->catalogueOverlayLabelIndices.clear();
    this->hoveredCatalogueSourceIndex = -1;
    this->selectedCatalogueSourceIndex = -1;
    this->m_cataloguePicked.clear();
    int skippedProjection = 0;
    for (const CatalogueOverlayEntry &entry : parsed.entries) {
        CatalogueOverlayEntry storedEntry = entry;
        std::array<double, 2> anchor{ 0.0, 0.0 };
        const int firstPolyline = static_cast<int>(this->catalogueOverlayPolylines.size());
        if (entry.frame == CatalogueOverlayEntry::Frame::Image) {
            anchor = { entry.pixelX, entry.pixelY };
            if (entry.shape == CatalogueOverlayEntry::Shape::Ellipse) {
                auto ellipse = buildEllipsePolyline(entry.pixelX, entry.pixelY, entry.radiusX, entry.radiusY,
                                                    entry.angleDeg);
                if (ellipse.empty()) {
                    ++skippedProjection;
                    continue;
                }
                this->catalogueOverlayPolylines.push_back(std::move(ellipse));
            } else if (entry.shape == CatalogueOverlayEntry::Shape::Marker) {
                // A point placed in pixels (a source classified in the headset,
                // #279): the same cross as a sky marker.
                this->catalogueOverlayPolylines.push_back(
                        { { anchor[0] - catalogueMarkerHalfSize, anchor[1] },
                          { anchor[0] + catalogueMarkerHalfSize, anchor[1] } });
                this->catalogueOverlayPolylines.push_back(
                        { { anchor[0], anchor[1] - catalogueMarkerHalfSize },
                          { anchor[0], anchor[1] + catalogueMarkerHalfSize } });
            }
        } else {
            if (!this->catalogueWorldToPixel(entry.raDeg, entry.decDeg, anchor)) {
                ++skippedProjection;
                continue;
            }
            this->catalogueOverlayPolylines.push_back(
                    { { anchor[0] - catalogueMarkerHalfSize, anchor[1] },
                      { anchor[0] + catalogueMarkerHalfSize, anchor[1] } });
            this->catalogueOverlayPolylines.push_back(
                    { { anchor[0], anchor[1] - catalogueMarkerHalfSize },
                      { anchor[0], anchor[1] + catalogueMarkerHalfSize } });
        }
        storedEntry.pixelX = anchor[0];
        storedEntry.pixelY = anchor[1];
        this->catalogueOverlayEntries.push_back(storedEntry);
        this->catalogueOverlayPixels.push_back(anchor);
        this->catalogueOverlaySourceFirstPolyline.push_back(firstPolyline);
        this->catalogueOverlaySourcePolylineCount.push_back(
                static_cast<int>(this->catalogueOverlayPolylines.size()) - firstPolyline);
        this->catalogueOverlayLabels.push_back(entry.label);
    }

    if (this->catalogueOverlayPixels.empty()) {
        // Down with the previous overlay too, and BEFORE the modal box: leaving
        // the old actors drawn next to an empty table says two different things
        // about what is loaded.
        this->catalogueOverlayExtraFields.clear();
        this->clearCatalogueOverlay();
        this->refreshCatalogueTable();
        QMessageBox::warning(this, u"Catalogue Overlay"_s,
                             u"No sources could be projected onto the current cube WCS."_s);
        return false;
    }

    // The sources hidden when this catalogue was read before stay hidden (#967).
    if (sameCatalogue)
        this->catalogueOverlayHidden = visivo::overlays::carryHiddenEntries(
                previousEntries, previousHidden, this->catalogueOverlayEntries);
    this->catalogueOverlayLoaded = true;
    this->catalogueOverlaySummary =
            u"%1 sources from %2 (%3)"_s.arg(this->catalogueOverlayPixels.size())
                    .arg(parsed.sourceLabel, parsed.frameLabel);
    this->rebuildCatalogueOverlay();
    this->refreshCatalogueTable();
    this->updateCatalogueInfoPanel();
    if (this->actionShowCatalogueOverlay) {
        this->actionShowCatalogueOverlay->setEnabled(true);
        this->actionShowCatalogueOverlay->setChecked(true);
    }
    if (this->actionShowCatalogueLabels) {
        this->actionShowCatalogueLabels->setEnabled(true);
        this->actionShowCatalogueLabels->setChecked(true);   // labels on by default
    }
    if (this->actionClearCatalogueOverlay) {
        this->actionClearCatalogueOverlay->setEnabled(true);
    }
    this->setCatalogueOverlayVisible(true);
    this->syncCatalogueFilterToHeadset(true);   // what is hidden in this overlay, for the headset (#974)
    // One message, and it carries the caveat: a separate warning shown before
    // this line was simply overwritten by it.
    const QString loaded =
            u"Catalogue overlay loaded: %1 sources (%2)."_s
                    .arg(this->catalogueOverlayPixels.size())
                    .arg(parsed.frameLabel);
    this->showPersistentStatusMessage(
            parsed.errorMessage.isEmpty() ? loaded
                                          : loaded + u" "_s + parsed.errorMessage,
            parsed.errorMessage.isEmpty() ? 3000 : 8000);
    if (skippedProjection > 0 || parsed.skippedEntries > 0) {
        qDebug().noquote() << QStringLiteral("[catalogue] loaded=%1 skipped_parse=%2 skipped_wcs=%3")
                                          .arg(this->catalogueOverlayPixels.size())
                                          .arg(parsed.skippedEntries)
                                          .arg(skippedProjection);
    }
    this->sliceWin->Render();
    this->momentWin->Render();
    return true;
}

void vtkWindowCube::reprojectCatalogueOverlay()
{
    // Placed on the linear plane before the header arrived (issue #741): each sky
    // source moves, with its marker, to where the file's projection puts it; one
    // the projection rejects keeps its row and leaves the view.
    if (!this->catalogueOverlayLoaded)
        return;
    namespace cat = visivo::catalogue;
    cat::reprojectSources(
            { this->catalogueOverlayPixels, this->catalogueOverlayPolylines,
              this->catalogueOverlaySourceFirstPolyline,
              this->catalogueOverlaySourcePolylineCount, this->catalogueOverlayLabels },
            [this](std::size_t i) {
                return i >= this->catalogueOverlayEntries.size()
                        || this->catalogueOverlayEntries[i].frame
                        == CatalogueOverlayEntry::Frame::Image;
            },
            [this](std::size_t i, cat::Pixel &anchor) {
                const CatalogueOverlayEntry &entry = this->catalogueOverlayEntries[i];
                return this->catalogueWorldToPixel(entry.raDeg, entry.decDeg, anchor);
            });
    for (std::size_t i = 0; i < this->catalogueOverlayEntries.size()
                            && i < this->catalogueOverlayPixels.size(); ++i) {
        this->catalogueOverlayEntries[i].pixelX = this->catalogueOverlayPixels[i][0];
        this->catalogueOverlayEntries[i].pixelY = this->catalogueOverlayPixels[i][1];
    }
    // A hovered or selected source that has no place any more is neither.
    if (this->hoveredCatalogueSourceIndex >= 0
        && !cat::centreOf(this->catalogueOverlayPixels, this->hoveredCatalogueSourceIndex))
        this->hoveredCatalogueSourceIndex = -1;
    if (this->selectedCatalogueSourceIndex >= 0
        && !cat::centreOf(this->catalogueOverlayPixels, this->selectedCatalogueSourceIndex))
        this->setSelectedCatalogueSourceIndex(-1);
    this->rebuildCatalogueOverlay();
    this->sliceWin->Render();
    this->momentWin->Render();
}

void vtkWindowCube::clearCatalogueOverlay()
{
    this->catalogueOverlayLoaded = false;
    this->catalogueOverlayEntries.clear();
    this->catalogueOverlayPixels.clear();
    this->catalogueOverlayPolylines.clear();
    this->catalogueOverlaySourceFirstPolyline.clear();
    this->catalogueOverlaySourcePolylineCount.clear();
    this->catalogueOverlayLabels.clear();
    this->catalogueOverlayLabelIndices.clear();
    this->catalogueOverlaySummary.clear();
    this->catalogueOverlayHidden.clear();
    this->catalogueOverlaySourceKey.clear();
    this->hoveredCatalogueSourceIndex = -1;
    this->selectedCatalogueSourceIndex = -1;
    this->m_cataloguePicked.clear();
    this->catalogueOverlayFrame.clear();
    this->catalogueOverlayPoints->Reset();
    this->catalogueOverlayCells->Reset();
    this->catalogueOverlayData->Modified();
    this->catalogueHoverOverlayPoints->Reset();
    this->catalogueHoverOverlayCells->Reset();
    this->catalogueHoverOverlayData->Modified();
    this->catalogueSelectionOverlayPoints->Reset();
    this->catalogueSelectionOverlayCells->Reset();
    this->catalogueSelectionOverlayData->Modified();
    if (auto *sliceRenderer = this->sliceWin->GetRenderers()->GetFirstRenderer()) {
        for (const auto &actor : this->sliceCatalogueOverlayLabelActors) {
            sliceRenderer->RemoveViewProp(actor);
        }
    }
    if (auto *momentRenderer = this->momentWin->GetRenderers()->GetFirstRenderer()) {
        for (const auto &actor : this->momentCatalogueOverlayLabelActors) {
            momentRenderer->RemoveViewProp(actor);
        }
    }
    this->sliceCatalogueOverlayLabelActors.clear();
    this->momentCatalogueOverlayLabelActors.clear();
    this->sliceCatalogueOverlayActor->VisibilityOff();
    this->momentCatalogueOverlayActor->VisibilityOff();
    this->sliceCatalogueHoverOverlayActor->VisibilityOff();
    this->momentCatalogueHoverOverlayActor->VisibilityOff();
    this->sliceCatalogueSelectionOverlayActor->VisibilityOff();
    this->momentCatalogueSelectionOverlayActor->VisibilityOff();
    if (this->actionShowCatalogueOverlay) {
        const QSignalBlocker blocker(this->actionShowCatalogueOverlay);
        this->actionShowCatalogueOverlay->setChecked(false);
        this->actionShowCatalogueOverlay->setEnabled(false);
    }
    if (this->actionShowCatalogueLabels) {
        const QSignalBlocker blocker(this->actionShowCatalogueLabels);
        // Unchecked, not checked. With the catalogue gone there are no labels to
        // show, and leaving it on gave a disabled toggle that reads as active —
        // the same state the constructor was fixed for, reintroduced on every
        // clear. loadCatalogueOverlay() re-checks it when one arrives.
        this->actionShowCatalogueLabels->setChecked(false);
        this->actionShowCatalogueLabels->setEnabled(false);
    }
    if (this->actionClearCatalogueOverlay) {
        this->actionClearCatalogueOverlay->setEnabled(false);
    }
    this->refreshCatalogueTable();
    this->updateCatalogueInfoPanel();
    this->sliceWin->Render();
    this->momentWin->Render();
    this->syncCatalogueFilterToHeadset(true);   // nothing hidden any more (#974)
}

void vtkWindowCube::setCatalogueOverlayVisible(bool visible)
{
    const bool effectiveVisible = visible && this->catalogueOverlayLoaded;
    this->sliceCatalogueOverlayActor->SetVisibility(effectiveVisible ? 1 : 0);
    this->momentCatalogueOverlayActor->SetVisibility(effectiveVisible ? 1 : 0);
    if (effectiveVisible) {
        this->updateCatalogueOverlayLabels();
    } else {
        for (const auto &actor : this->sliceCatalogueOverlayLabelActors) {
            actor->SetVisibility(0);
        }
        for (const auto &actor : this->momentCatalogueOverlayLabelActors) {
            actor->SetVisibility(0);
        }
        this->sliceCatalogueHoverOverlayActor->VisibilityOff();
        this->momentCatalogueHoverOverlayActor->VisibilityOff();
        this->sliceCatalogueSelectionOverlayActor->VisibilityOff();
        this->momentCatalogueSelectionOverlayActor->VisibilityOff();
    }
    this->sliceWin->Render();
    this->momentWin->Render();
}

void vtkWindowCube::rebuildCatalogueOverlay()
{
    this->catalogueOverlayPoints->Reset();
    this->catalogueOverlayCells->Reset();
    this->catalogueOverlayLabelIndices.clear();
    // The outlines of a source the user hid are left out (#967).
    const std::vector<char> shown = visivo::overlays::shownPolylines(
            this->catalogueOverlaySourceFirstPolyline, this->catalogueOverlaySourcePolylineCount, {},
            {}, this->catalogueOverlayHidden, this->catalogueOverlayPolylines.size());
    for (std::size_t p = 0; p < this->catalogueOverlayPolylines.size(); ++p) {
        const auto &polyline = this->catalogueOverlayPolylines[p];
        if (polyline.size() < 2 || !shown[p]) {
            continue;
        }
        this->catalogueOverlayCells->InsertNextCell(static_cast<vtkIdType>(polyline.size()));
        for (const auto &point : polyline) {
            const vtkIdType id = this->catalogueOverlayPoints->InsertNextPoint(point[0], point[1], 0.0);
            this->catalogueOverlayCells->InsertCellPoint(id);
        }
    }
    this->catalogueOverlayLabelIndices = visivo::overlays::labelledSources(
            this->catalogueOverlayLabels, this->catalogueOverlayHidden,
            this->catalogueOverlayPixels.size(), maxCatalogueLabelCount);
    this->catalogueOverlayData->SetPoints(this->catalogueOverlayPoints);
    this->catalogueOverlayData->SetLines(this->catalogueOverlayCells);
    this->catalogueOverlayData->Modified();

    if (auto *sliceRenderer = this->sliceWin->GetRenderers()->GetFirstRenderer()) {
        for (const auto &actor : this->sliceCatalogueOverlayLabelActors) {
            sliceRenderer->RemoveViewProp(actor);
        }
        this->sliceCatalogueOverlayLabelActors.clear();
        for (int index : this->catalogueOverlayLabelIndices) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            actor->SetInput(this->catalogueOverlayLabels.value(index).toUtf8().constData());
            actor->GetTextProperty()->SetColor(1.0, 0.65, 0.25);
            actor->GetTextProperty()->SetFontSize(12);
            actor->GetTextProperty()->SetShadow(true);
            actor->SetVisibility(this->actionShowCatalogueOverlay && this->actionShowCatalogueOverlay->isChecked());
            sliceRenderer->AddViewProp(actor);
            this->sliceCatalogueOverlayLabelActors.push_back(actor);
        }
    }
    if (auto *momentRenderer = this->momentWin->GetRenderers()->GetFirstRenderer()) {
        for (const auto &actor : this->momentCatalogueOverlayLabelActors) {
            momentRenderer->RemoveViewProp(actor);
        }
        this->momentCatalogueOverlayLabelActors.clear();
        for (int index : this->catalogueOverlayLabelIndices) {
            auto actor = vtkSmartPointer<vtkTextActor>::New();
            actor->SetInput(this->catalogueOverlayLabels.value(index).toUtf8().constData());
            actor->GetTextProperty()->SetColor(1.0, 0.65, 0.25);
            actor->GetTextProperty()->SetFontSize(12);
            actor->GetTextProperty()->SetShadow(true);
            actor->SetVisibility(this->actionShowCatalogueOverlay && this->actionShowCatalogueOverlay->isChecked());
            momentRenderer->AddViewProp(actor);
            this->momentCatalogueOverlayLabelActors.push_back(actor);
        }
    }
    this->rebuildCatalogueHighlightOverlay(this->catalogueHoverOverlayPoints,
                                           this->catalogueHoverOverlayCells,
                                           this->catalogueHoverOverlayData,
                                           this->hoveredCatalogueSourceIndex);
    this->rebuildCatalogueHighlightOverlay(this->catalogueSelectionOverlayPoints,
                                           this->catalogueSelectionOverlayCells,
                                           this->catalogueSelectionOverlayData,
                                           this->selectedCatalogueSourceIndex, this->m_cataloguePicked);
    this->sliceCatalogueHoverOverlayActor->SetVisibility(this->hoveredCatalogueSourceIndex >= 0 ? 1 : 0);
    this->momentCatalogueHoverOverlayActor->SetVisibility(this->hoveredCatalogueSourceIndex >= 0 ? 1 : 0);
    this->sliceCatalogueSelectionOverlayActor->SetVisibility(
            (this->catalogueSelectionDrawn() || !this->m_cataloguePicked.isEmpty()) ? 1 : 0);
    this->momentCatalogueSelectionOverlayActor->SetVisibility(
            (this->catalogueSelectionDrawn() || !this->m_cataloguePicked.isEmpty()) ? 1 : 0);
    this->updateCatalogueOverlayLabels();
}

void vtkWindowCube::updateCatalogueOverlayLabels()
{
    if (!this->catalogueOverlayLoaded || !this->actionShowCatalogueOverlay
        || !this->actionShowCatalogueOverlay->isChecked()) {
        for (const auto &actor : this->sliceCatalogueOverlayLabelActors) {
            actor->SetVisibility(0);
        }
        for (const auto &actor : this->momentCatalogueOverlayLabelActors) {
            actor->SetVisibility(0);
        }
        this->sliceCatalogueHoverOverlayActor->VisibilityOff();
        this->momentCatalogueHoverOverlayActor->VisibilityOff();
        this->sliceCatalogueSelectionOverlayActor->VisibilityOff();
        this->momentCatalogueSelectionOverlayActor->VisibilityOff();
        return;
    }

    const auto updateRendererLabels =
            [this](vtkRenderer *renderer, std::vector<vtkSmartPointer<vtkTextActor>> &actors) {
                if (!renderer) {
                    return;
                }
                auto *imageData =
                        vtkImageData::SafeDownCast(this->cubeDisplaySource->GetOutputDataObject(0));
                const auto visible = computeVisibleImageBounds2D(
                        renderer, imageData);
                const int *size = renderer->GetSize();
                const double pixelsPerUnitX =
                        (visible.valid && size && (visible.xmax - visible.xmin) > 0.0)
                        ? static_cast<double>(size[0]) / (visible.xmax - visible.xmin)
                        : 0.0;
                const double pixelsPerUnitY =
                        (visible.valid && size && (visible.ymax - visible.ymin) > 0.0)
                        ? static_cast<double>(size[1]) / (visible.ymax - visible.ymin)
                        : 0.0;
                int visibleSources = 0;
                for (std::size_t i = 0; i < this->catalogueOverlayPixels.size(); ++i) {
                    const auto &point = this->catalogueOverlayPixels[i];
                    if (!this->catalogueOverlayHidden.contains(static_cast<int>(i))
                        && visivo::catalogue::sourcePlaced(point) && pointInVisibleBounds(point, visible)) {
                        ++visibleSources;
                    }
                }
                const bool labelsEnabled =
                        this->actionShowCatalogueLabels && this->actionShowCatalogueLabels->isChecked();
                const bool smartVisible = labelsEnabled && visibleSources <= smartCatalogueLabelMaxVisible
                        && std::max(pixelsPerUnitX, pixelsPerUnitY) >= smartCatalogueLabelMinPixelsPerUnit;

                vtkNew<vtkCoordinate> coordinate;
                coordinate->SetCoordinateSystemToWorld();
                auto *interactor = renderer->GetRenderWindow() ? renderer->GetRenderWindow()->GetInteractor() : nullptr;
                const int *eventPos = interactor ? interactor->GetEventPosition() : nullptr;
                if (eventPos && this->hoveredCatalogueSourceIndex < 0) {
                    double distancePx = 0.0;
                    this->hoveredCatalogueSourceIndex = this->catalogueSourceIndexNearDisplayPosition(
                            eventPos[0], eventPos[1], renderer, &distancePx);
                }
                for (std::size_t i = 0; i < actors.size()
                                         && i < this->catalogueOverlayLabelIndices.size();
                     ++i) {
                    const int pointIndex = this->catalogueOverlayLabelIndices[i];
                    if (pointIndex < 0
                        || static_cast<std::size_t>(pointIndex) >= this->catalogueOverlayPixels.size()
                        || !visivo::catalogue::sourcePlaced(this->catalogueOverlayPixels[pointIndex])) {
                        actors[i]->SetVisibility(0);
                        continue;
                    }
                    coordinate->SetValue(this->catalogueOverlayPixels[pointIndex][0],
                                         this->catalogueOverlayPixels[pointIndex][1], 0.0);
                    int *display = coordinate->GetComputedDisplayValue(renderer);
                    if (!display) {
                        actors[i]->SetVisibility(0);
                        continue;
                    }
                    actors[i]->SetDisplayPosition(display[0] + 4, display[1] + 4);
                    const bool showThis = smartVisible || pointIndex == this->hoveredCatalogueSourceIndex
                            || pointIndex == this->selectedCatalogueSourceIndex;
                    actors[i]->SetVisibility(showThis ? 1 : 0);
                }
            };

    updateRendererLabels(this->sliceWin->GetRenderers()->GetFirstRenderer(),
                         this->sliceCatalogueOverlayLabelActors);
    updateRendererLabels(this->momentWin->GetRenderers()->GetFirstRenderer(),
                         this->momentCatalogueOverlayLabelActors);
    const bool showHover = this->hoveredCatalogueSourceIndex >= 0
            && this->hoveredCatalogueSourceIndex != this->selectedCatalogueSourceIndex;
    this->sliceCatalogueHoverOverlayActor->SetVisibility(showHover ? 1 : 0);
    this->momentCatalogueHoverOverlayActor->SetVisibility(showHover ? 1 : 0);
    this->sliceCatalogueSelectionOverlayActor->SetVisibility(
            (this->catalogueSelectionDrawn() || !this->m_cataloguePicked.isEmpty()) ? 1 : 0);
    this->momentCatalogueSelectionOverlayActor->SetVisibility(
            (this->catalogueSelectionDrawn() || !this->m_cataloguePicked.isEmpty()) ? 1 : 0);
}

void vtkWindowCube::refreshCatalogueOverlayInteraction(int displayX, int displayY, bool fromClick)
{
    if (!this->catalogueOverlayLoaded || !this->actionShowCatalogueOverlay
        || !this->actionShowCatalogueOverlay->isChecked()) {
        return;
    }

    // §3.2 B3: route to the active interactive 2-D pipeline. A moment product pane is a
    // display-only Pane2DView (no catalogue actors), so viewingSlice() folds it to the
    // slice — never the now-dead moment window.
    vtkRenderer *renderer = this->active2dWin()
            ? this->active2dWin()->GetRenderers()->GetFirstRenderer()
            : nullptr;
    if (!renderer) {
        return;
    }

    double hoverDistance = 0.0;
    const int hoveredIndex =
            this->catalogueSourceIndexNearDisplayPosition(displayX, displayY, renderer, &hoverDistance);
    if (hoveredIndex != this->hoveredCatalogueSourceIndex) {
        qDebug().noquote() << QStringLiteral("[catalogue:cube] hover index=%1 distance_px=%2")
                                      .arg(hoveredIndex)
                                      .arg(hoverDistance, 0, 'f', 2);
        this->hoveredCatalogueSourceIndex = hoveredIndex;
        this->rebuildCatalogueHighlightOverlay(this->catalogueHoverOverlayPoints,
                                               this->catalogueHoverOverlayCells,
                                               this->catalogueHoverOverlayData,
                                               this->hoveredCatalogueSourceIndex);
    }

    if (fromClick) {
        qDebug().noquote() << QStringLiteral("[catalogue:cube] select index=%1").arg(hoveredIndex);
        // Cmd-click (Ctrl elsewhere) adds the source to the ones picked together (#974), as in the
        // image window; with a pointer tool armed the click is the tool's. One that misses every
        // source leaves the picked set as it is.
        const bool toolArmed = this->m_pointerGroup && this->m_pointerGroup->checkedAction();
        if (visivo::overlays::picksSeveralSources(
                    this->catalogueAddKeyHeld(), toolArmed)) {
            if (hoveredIndex >= 0)
                this->toggleCataloguePicked(hoveredIndex);
        } else {
            this->setSelectedCatalogueSourceIndex(hoveredIndex);
        }
    }

    this->updateCatalogueOverlayLabels();
}

int vtkWindowCube::catalogueSourceIndexNearDisplayPosition(int displayX, int displayY,
                                                           vtkRenderer *renderer,
                                                           double *distancePx) const
{
    if (distancePx) {
        *distancePx = std::numeric_limits<double>::quiet_NaN();
    }
    if (!renderer) {
        return -1;
    }

    vtkNew<vtkCoordinate> coordinate;
    coordinate->SetCoordinateSystemToWorld();
    int nearestIndex = -1;
    double nearestDistance2 = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < this->catalogueOverlayPixels.size(); ++i) {
        // Off the projection: nowhere to pick. A hidden source is not picked or hovered (#967).
        if (!visivo::catalogue::sourcePlaced(this->catalogueOverlayPixels[i])
            || this->catalogueOverlayHidden.contains(static_cast<int>(i)))
            continue;
        coordinate->SetValue(this->catalogueOverlayPixels[i][0], this->catalogueOverlayPixels[i][1], 0.0);
        int *display = coordinate->GetComputedDisplayValue(renderer);
        if (!display) {
            continue;
        }
        const double dx = static_cast<double>(display[0] - displayX);
        const double dy = static_cast<double>(display[1] - displayY);
        const double dist2 = dx * dx + dy * dy;
        if (dist2 < nearestDistance2) {
            nearestDistance2 = dist2;
            nearestIndex = static_cast<int>(i);
        }
    }

    if (nearestDistance2 > catalogueHoverDisplayThresholdPx * catalogueHoverDisplayThresholdPx) {
        nearestIndex = -1;
    }
    if (distancePx) {
        *distancePx = nearestIndex >= 0 ? std::sqrt(nearestDistance2) : std::numeric_limits<double>::quiet_NaN();
    }
    return nearestIndex;
}

void vtkWindowCube::rebuildCatalogueHighlightOverlay(vtkPoints *points, vtkCellArray *cells, vtkPolyData *data,
                                                     int sourceIndex, const QSet<int> &also)
{
    if (!points || !cells || !data) {
        return;
    }
    points->Reset();
    cells->Reset();

    QList<int> rings{ sourceIndex };
    for (const int i : also)
        if (i != sourceIndex)
            rings.append(i);
    for (const int ring : rings) {
        // A hidden source has no ring either (#967).
        if (!visivo::overlays::canHighlight(ring, this->catalogueOverlayEntries.size(),
                                            this->catalogueOverlayHidden)
            || static_cast<std::size_t>(ring) >= this->catalogueOverlaySourceFirstPolyline.size()
            || static_cast<std::size_t>(ring) >= this->catalogueOverlaySourcePolylineCount.size())
            continue;
        const int first = this->catalogueOverlaySourceFirstPolyline[ring];
        const int count = this->catalogueOverlaySourcePolylineCount[ring];
        for (int polylineIndex = first; polylineIndex < first + count; ++polylineIndex) {
            if (polylineIndex < 0
                || static_cast<std::size_t>(polylineIndex) >= this->catalogueOverlayPolylines.size()) {
                continue;
            }
            const auto &polyline = this->catalogueOverlayPolylines[polylineIndex];
            if (polyline.size() < 2) {
                continue;
            }
            cells->InsertNextCell(static_cast<vtkIdType>(polyline.size()));
            for (const auto &point : polyline) {
                const vtkIdType id = points->InsertNextPoint(point[0], point[1], 0.0);
                cells->InsertCellPoint(id);
            }
        }
    }

    data->SetPoints(points);
    data->SetLines(cells);
    data->Modified();
}

void vtkWindowCube::updateCatalogueInfoPanel()
{
    if (!this->catalogueInfoLabel) {
        return;
    }
    if (this->selectedCatalogueSourceIndex < 0
        || static_cast<std::size_t>(this->selectedCatalogueSourceIndex) >= this->catalogueOverlayEntries.size()) {
        this->catalogueInfoLabel->setVisible(false);
        return;
    }

    const QString summary = this->catalogueSourceSummary(this->selectedCatalogueSourceIndex);
    this->catalogueInfoLabel->setText(summary);
    this->catalogueInfoLabel->setToolTip(summary);
    this->catalogueInfoLabel->setVisible(true);
}

QString vtkWindowCube::catalogueSourceSummary(int sourceIndex) const
{
    if (sourceIndex < 0 || static_cast<std::size_t>(sourceIndex) >= this->catalogueOverlayEntries.size()
        || static_cast<std::size_t>(sourceIndex) >= this->catalogueOverlayPixels.size()) {
        return QStringLiteral("Source: none");
    }

    const CatalogueOverlayEntry &entry = this->catalogueOverlayEntries[sourceIndex];
    const auto &pixel = this->catalogueOverlayPixels[sourceIndex];
    QString summary = u"Source %1"_s.arg(sourceIndex + 1);
    if (!entry.label.trimmed().isEmpty()) {
        summary += u" [%1]"_s.arg(entry.label.trimmed());
    }
    summary += visivo::catalogue::sourcePlaced(pixel)
            ? u" | %1 | %2 | x=%3 y=%4"_s.arg(catalogueShapeName(entry.shape),
                                              catalogueFrameName(entry.frame))
                      .arg(pixel[0], 0, 'f', 2)
                      .arg(pixel[1], 0, 'f', 2)
            : u" | %1 | %2 | off this cube's projection"_s.arg(catalogueShapeName(entry.shape),
                                                              catalogueFrameName(entry.frame));
    if (entry.frame == CatalogueOverlayEntry::Frame::Sky) {
        summary += u" | RA=%1 deg DEC=%2 deg"_s.arg(entry.raDeg, 0, 'f', 6).arg(entry.decDeg, 0, 'f', 6);
    }
    if (entry.shape == CatalogueOverlayEntry::Shape::Ellipse) {
        summary += u" | rx=%1 ry=%2 ang=%3"_s.arg(entry.radiusX, 0, 'f', 2)
                           .arg(entry.radiusY, 0, 'f', 2)
                           .arg(entry.angleDeg, 0, 'f', 1);
    }
    return summary;
}

void vtkWindowCube::ensureCatalogueDock()
{
    if (this->catalogueDock) {
        return;
    }

    this->catalogueDock = new QDockWidget(u"Catalogue"_s, this);
    this->catalogueDock->setObjectName(u"CatalogueDockCube"_s);
    this->catalogueTableView = new QTreeView(this->catalogueDock);
    this->catalogueTableModel = new CatalogueTableModel(this->catalogueDock);
    this->catalogueTableView->setModel(this->catalogueTableModel);
    this->catalogueTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    this->catalogueTableView->setSelectionMode(QAbstractItemView::ExtendedSelection);   // Cmd/Shift-click picks several (#967)
    this->catalogueTableView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    this->catalogueTableView->setSortingEnabled(false);
        this->catalogueTableView->header()->setStretchLastSection(true);
    this->catalogueTableView->setUniformRowHeights(true);
    this->catalogueTableView->setAllColumnsShowFocus(true);
    // Save VOTable above the table, shown while the table holds a catalogue
    // classified in the headset (issue #279).
    auto *box = new QWidget(this->catalogueDock);
    auto *boxLayout = new QVBoxLayout(box);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(2);
    this->m_saveClassificationButton = new QPushButton(u"Save VOTable…"_s, box);
    this->m_saveClassificationButton->setToolTip(
            u"Save the catalogue classified in the headset as a VOTable: every original column "
            u"and row, the flag column, the note and the sources found by eye."_s);
    this->m_saveClassificationButton->setVisible(!this->m_headsetClassificationFile.isEmpty());
    QObject::connect(this->m_saveClassificationButton, &QPushButton::clicked, this,
                     &vtkWindowCube::saveHeadsetClassification);
    boxLayout->addWidget(this->m_saveClassificationButton, 0, Qt::AlignLeft);
    boxLayout->addWidget(this->catalogueTableView, 1);
    this->catalogueDock->setWidget(box);
    // Bottom, not right: docks in one area share their width, so in the right
    // column this table was squeezed to the rail width whenever the Inspector
    // was collapsed - and a table wants width anyway.
    this->addDockWidget(Qt::BottomDockWidgetArea, this->catalogueDock);
    this->catalogueDock->hide();

    QObject::connect(this, &vtkWindowCube::catalogueSourceSelectionChanged, this,
                     &vtkWindowCube::syncCatalogueTableSelection);
    QObject::connect(this->catalogueTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                     this, [this](const QModelIndex &current) {
        if (this->syncingCatalogueSelection) {
            return;
        }
        // The click came from the table: the sync below must not redo it as a single selection.
        const QScopedValueRollback<bool> fromTable(this->m_catalogueSelectionFromTable, true);
        this->setSelectedCatalogueSourceIndex(
                this->catalogueTableModel->entryIndexFor(current));
    });
    // A Cmd-click that takes the current row out of the selection leaves no source selected.
    QObject::connect(this->catalogueTableView->selectionModel(), &QItemSelectionModel::selectionChanged,
                     this, [this]() {
        if (this->syncingCatalogueSelection)
            return;
        // Several rows (Cmd/Shift-click here, Cmd-click on the slice) are ringed on the slice (#974).
        const QSet<int> rows = this->tableSelectedCatalogueEntries();
        const QSet<int> picked = rows.size() > 1 ? rows : QSet<int>{};
        if (picked != this->m_cataloguePicked) {
            this->m_cataloguePicked = picked;
            this->rebuildCatalogueHighlightOverlay(this->catalogueSelectionOverlayPoints,
                                                   this->catalogueSelectionOverlayCells,
                                                   this->catalogueSelectionOverlayData,
                                                   this->selectedCatalogueSourceIndex, picked);
            this->sliceCatalogueSelectionOverlayActor->SetVisibility(
                    (this->catalogueSelectionDrawn() || !picked.isEmpty()) ? 1 : 0);
            this->momentCatalogueSelectionOverlayActor->SetVisibility(
                    (this->catalogueSelectionDrawn() || !picked.isEmpty()) ? 1 : 0);
            this->sliceWin->Render();
            this->momentWin->Render();
        }
        this->syncChosenCatalogueRows();
        const QSet<int> selected = this->tableSelectedCatalogueEntries();
        const int wanted = visivo::overlays::sourceForTableSelection(
                this->selectedCatalogueSourceIndex,
                this->catalogueTableModel->entryIndexFor(
                        this->catalogueTableView->selectionModel()->currentIndex()),
                selected);
        if (wanted != this->selectedCatalogueSourceIndex) {
            // Cmd-click the current row off and on again fires no currentRowChanged, so the
            // chosen source is also taken from here (#1016).
            const QScopedValueRollback<bool> fromTable(this->m_catalogueSelectionFromTable, true);
            this->setSelectedCatalogueSourceIndex(wanted);
        }
    });
    QObject::connect(this->catalogueTableView, &QTreeView::doubleClicked, this,
                     [this](const QModelIndex &index) {
        const int entry = this->catalogueTableModel->entryIndexFor(index);
        if (entry >= 0) {
            this->setSelectedCatalogueSourceIndex(entry);
            this->centerViewOnCatalogueSource(entry);
        }
    });

    // Right-click: keep, hide or bring back sources (#967), as in the image window.
    this->catalogueTableView->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(this->catalogueTableView, &QWidget::customContextMenuRequested, this,
                     [this](const QPoint &pos) {
        if (!this->catalogueTableView || !this->catalogueTableModel)
            return;
        const QModelIndex index = this->catalogueTableView->indexAt(pos);
        const int entry = this->catalogueTableModel->entryIndexFor(index);
        if (entry < 0)
            return;
        // A right-click on a row outside the selection picks that row alone, as in any list.
        QSet<int> chosen = this->tableSelectedCatalogueEntries();
        if (!chosen.contains(entry)) {
            this->catalogueTableView->selectionModel()->setCurrentIndex(
                    index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            chosen = { entry };
        }
        // Counted in sources: the bands of a VLKB source are one. A source row of a grouped
        // catalogue stands for its bands too.
        const int picked = visivo::overlays::distinctSources(this->catalogueOverlayEntries, chosen);
        chosen = this->catalogueTableModel->withChildren(chosen);
        // On the heap and parented to nothing: menu.exec() runs an event loop, and a window
        // closed meanwhile would delete a stack menu through its parent (#1016).
        const std::unique_ptr<QMenu> menuOwner(new QMenu);
        QMenu &menu = *menuOwner;
        // Hide, do not delete: the sources stay in the table, greyed, and in the session.
        QAction *only = menu.addAction(u"Show only selected (%1)"_s.arg(picked));
        QAction *hide = menu.addAction(u"Hide selected (%1)"_s.arg(picked));
        QAction *all = menu.addAction(u"Show all sources"_s);
        all->setEnabled(!this->catalogueOverlayHidden.isEmpty());
        QAction *zoom = nullptr;
        if (picked == 1) {
            menu.addSeparator();
            zoom = menu.addAction(u"Zoom to this source"_s);
            zoom->setEnabled(!this->catalogueOverlayHidden.contains(entry));
        }
        // What the menu acts on is kept as it was when it opened: a catalogue read again while
        // it is open replaces the entries, and the indices are of the old ones.
        const std::vector<CatalogueOverlayEntry> entriesAtOpen = this->catalogueOverlayEntries;
        QPointer<vtkWindowCube> self(this);
        QAction *chosenAction = menu.exec(this->catalogueTableView->viewport()->mapToGlobal(pos));
        if (!self || !chosenAction)
            return;
        chosen = visivo::overlays::carryHiddenEntries(entriesAtOpen, chosen,
                                                      this->catalogueOverlayEntries);
        // None of them is in the replacement: showing only "nothing" would hide every source.
        if (chosen.isEmpty() && (chosenAction == only || chosenAction == hide))
            return;
        const QSet<int> clicked = visivo::overlays::carryHiddenEntries(
                entriesAtOpen, { entry }, this->catalogueOverlayEntries);
        if (chosenAction == only) {
            this->showOnlyCatalogueSources(chosen);
        } else if (chosenAction == hide) {
            this->hideCatalogueSources(chosen);
        } else if (chosenAction == all) {
            this->showAllCatalogueSources();
        } else if (chosenAction == zoom && !clicked.isEmpty()) {
            this->setSelectedCatalogueSourceIndex(*clicked.cbegin());
            this->centerViewOnCatalogueSource(*clicked.cbegin());
        }
    });
    this->refreshCatalogueTable();
}

QSet<int> vtkWindowCube::tableSelectedCatalogueEntries() const
{
    QSet<int> entries;
    if (!this->catalogueTableView || !this->catalogueTableView->selectionModel()
        || !this->catalogueTableModel)
        return entries;
    for (const QModelIndex &row : this->catalogueTableView->selectionModel()->selectedRows()) {
        const int entry = this->catalogueTableModel->entryIndexFor(row);
        if (entry >= 0)
            entries.insert(entry);
    }
    return entries;
}

void vtkWindowCube::showOnlyCatalogueSources(const QSet<int> &keep)
{
    this->catalogueOverlayHidden = visivo::overlays::hiddenExcept(
            static_cast<int>(this->catalogueOverlayEntries.size()), keep);
    this->catalogueHiddenSourcesChanged();
}

void vtkWindowCube::hideCatalogueSources(const QSet<int> &hide)
{
    for (const int i : hide)
        if (i >= 0 && static_cast<std::size_t>(i) < this->catalogueOverlayEntries.size())
            this->catalogueOverlayHidden.insert(i);
    this->catalogueHiddenSourcesChanged();
}

void vtkWindowCube::showAllCatalogueSources()
{
    this->catalogueOverlayHidden.clear();
    this->catalogueHiddenSourcesChanged();
}

void vtkWindowCube::catalogueHiddenSourcesChanged()
{
    // A hidden source is neither hovered nor the one the info panel describes.
    if (this->hoveredCatalogueSourceIndex >= 0
        && this->catalogueOverlayHidden.contains(this->hoveredCatalogueSourceIndex))
        this->hoveredCatalogueSourceIndex = -1;
    if (this->selectedCatalogueSourceIndex >= 0
        && this->catalogueOverlayHidden.contains(this->selectedCatalogueSourceIndex))
        this->setSelectedCatalogueSourceIndex(-1);
    this->rebuildCatalogueOverlay();
    this->updateCatalogueInfoPanel();
    if (this->catalogueTableModel) {
        this->catalogueTableModel->hiddenEntriesChanged();
        // "(hidden)" widens the first column.
        if (this->catalogueTableView)
            this->catalogueTableView->resizeColumnToContents(0);
    }
    this->refreshCatalogueLayerLabel();
    this->sliceWin->Render();
    this->momentWin->Render();
    this->syncCatalogueFilterToHeadset(true);   // the headset drops the same sources (#974)
}

void vtkWindowCube::refreshCatalogueLayerLabel()
{
    if (!this->m_catalogueLayerCheck)
        return;
    const int total = visivo::overlays::distinctSources(this->catalogueOverlayEntries);
    const int hidden = visivo::overlays::hiddenSourceCount(this->catalogueOverlayEntries,
                                                           this->catalogueOverlayHidden);
    this->m_catalogueLayerCheck->setText(
            hidden > 0 ? u"Catalogue sources (%1)"_s.arg(visivo::overlays::catalogueCountText(total, hidden))
                       : u"Catalogue sources"_s);
}

void vtkWindowCube::refreshCatalogueTable()
{
    if (!this->catalogueTableModel) {
        return;
    }
    {
        // Resetting the model empties the view's current row, which is not the user
        // choosing no source.
        const QScopedValueRollback<bool> resetting(this->syncingCatalogueSelection, true);
        this->catalogueTableModel->setExtraFields(this->catalogueOverlayExtraFields);
        this->catalogueTableModel->setEntries(&this->catalogueOverlayEntries);
        this->catalogueTableModel->setHiddenEntries(&this->catalogueOverlayHidden);
    }
    this->syncChosenCatalogueRows();
    this->refreshCatalogueLayerLabel();
    if (this->catalogueDock) {
        this->catalogueDock->setVisible(!this->catalogueOverlayEntries.empty());
    }
    if (this->catalogueTableView) {
        const bool grouped = this->catalogueTableModel->isGrouped();
        this->catalogueTableView->setRootIsDecorated(grouped);
        this->catalogueTableView->setIndentation(grouped ? 16 : 0);
        for (int c = 0; c < this->catalogueTableModel->columnCount(); ++c)
            this->catalogueTableView->resizeColumnToContents(c);
    }
    this->syncCatalogueTableSelection(this->selectedCatalogueSourceIndex);
}

bool vtkWindowCube::catalogueAddKeyHeld() const
{
    auto *window = this->active2dWin();
    return visivo::overlays::addKeyHeld(window ? window->GetInteractor() : nullptr);
}

void vtkWindowCube::syncChosenCatalogueRows()
{
    if (!this->catalogueTableModel)
        return;
    // Exactly the sources ringed on the slice: the one chosen and the ones picked together.
    this->catalogueTableModel->setChosenEntries(
            visivo::overlays::tintedSources(this->m_cataloguePicked, this->selectedCatalogueSourceIndex));
}

void vtkWindowCube::setSelectedCatalogueSourceIndex(int index)
{
    if (index < 0 || static_cast<std::size_t>(index) >= this->catalogueOverlayEntries.size()) {
        index = -1;
    }
    // A plain selection is one source: the ones picked together are let go (#974), also when it
    // is the source already chosen (plain click on it) or none (plain click on empty sky).
    const bool plain = !this->m_catalogueSelectionFromTable && !this->m_catalogueCmdPick;
    const bool lettingGo = plain && !this->m_cataloguePicked.isEmpty();
    if (lettingGo)
        this->m_cataloguePicked.clear();
    if (this->selectedCatalogueSourceIndex == index) {
        if (lettingGo) {
            this->rebuildCatalogueHighlightOverlay(this->catalogueSelectionOverlayPoints,
                                                   this->catalogueSelectionOverlayCells,
                                                   this->catalogueSelectionOverlayData,
                                                   this->selectedCatalogueSourceIndex, this->m_cataloguePicked);
            this->sliceCatalogueSelectionOverlayActor->SetVisibility(this->catalogueSelectionDrawn() ? 1 : 0);
            this->momentCatalogueSelectionOverlayActor->SetVisibility(this->catalogueSelectionDrawn() ? 1 : 0);
            this->sliceWin->Render();
            this->momentWin->Render();
        }
        this->syncChosenCatalogueRows();
        this->updateCatalogueInfoPanel();
        emit this->catalogueSourceSelectionChanged(index);
        return;
    }

    this->selectedCatalogueSourceIndex = index;
    this->syncChosenCatalogueRows();
    this->rebuildCatalogueHighlightOverlay(this->catalogueSelectionOverlayPoints,
                                           this->catalogueSelectionOverlayCells,
                                           this->catalogueSelectionOverlayData,
                                           this->selectedCatalogueSourceIndex, this->m_cataloguePicked);
    this->updateCatalogueInfoPanel();
    this->updateCatalogueOverlayLabels();
    this->sliceWin->Render();
    this->momentWin->Render();
    emit this->catalogueSourceSelectionChanged(index);
}

void vtkWindowCube::toggleCataloguePicked(int index)
{
    if (!this->catalogueTableView || !this->catalogueTableModel || !this->catalogueTableView->selectionModel()
        || this->catalogueOverlayHidden.contains(index))
        return;
    const QModelIndex row = this->catalogueTableModel->indexForEntry(index);
    if (!row.isValid())
        return;
    if (row.parent().isValid())
        this->catalogueTableView->expand(row.parent());
    // The table's selection is what Show only / Hide selected act on: the click toggles the
    // source's row in it, the rest of the set stays.
    const QScopedValueRollback<bool> cmd(this->m_catalogueCmdPick, true);
    auto *model = this->catalogueTableView->selectionModel();
    const bool added = !model->isRowSelected(row.row(), row.parent());
    model->select(row, QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
    if (added) {
        const QScopedValueRollback<bool> fromTable(this->m_catalogueSelectionFromTable, true);
        this->setSelectedCatalogueSourceIndex(index);
    }
    this->syncChosenCatalogueRows();
    const int n = this->tableSelectedCatalogueEntries().size();
    this->statusBar()->showMessage(
            n > 1 ? u"%1 sources picked: right-click in the Catalogue table to keep or hide them."_s.arg(n)
                  : u"Cmd-click another source to pick several."_s,
            4000);
    this->sliceWin->Render();
    this->momentWin->Render();
}

bool vtkWindowCube::catalogueSelectionDrawn() const
{
    return visivo::overlays::canHighlight(this->selectedCatalogueSourceIndex,
                                          this->catalogueOverlayEntries.size(),
                                          this->catalogueOverlayHidden);
}

void vtkWindowCube::centerViewOnCatalogueSource(int index, double zoomFactor)
{
    // A hidden source is not on the slice: there is nothing to centre on (#967).
    if (this->catalogueOverlayHidden.contains(index)) {
        this->statusBar()->showMessage(u"This source is hidden: show it first (Show all sources)."_s, 4000);
        return;
    }
    // A source the projection rejects has no place to centre on.
    const auto centre = visivo::catalogue::centreOf(this->catalogueOverlayPixels, index);
    if (!centre) {
        this->statusBar()->showMessage(
                u"This source is off the cube's projection: there is nowhere to centre on."_s, 4000);
        return;
    }

    // §3.2 B3: route to the active interactive 2-D window — a moment product pane is a
    // display-only Pane2DView, folded to the slice by viewingSlice(); never the now-dead
    // moment window.
    vtkGenericOpenGLRenderWindow *window = this->viewingSlice() ? this->sliceWin : this->momentWin;
    vtkRenderer *renderer = window->GetRenderers()->GetFirstRenderer();
    auto *camera = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!renderer || !camera || !window) {
        return;
    }

    const auto &pixel = *centre;
    double focal[3];
    double position[3];
    camera->GetFocalPoint(focal);
    camera->GetPosition(position);
    const double dz = position[2] - focal[2];
    camera->SetFocalPoint(pixel[0], pixel[1], 0.0);
    camera->SetPosition(pixel[0], pixel[1], dz);
    if (camera->GetParallelProjection() && zoomFactor > 1.0) {
        camera->SetParallelScale(camera->GetParallelScale() / zoomFactor);
    }
    renderer->ResetCameraClippingRange();
    // The frame drawn here shows the slice camera moved, so the linked views follow the
    // centring (issue #358: onSliceCameraFrame).
    window->Render();
}

void vtkWindowCube::syncCatalogueTableSelection(int index)
{
    if (!this->catalogueTableView || !this->catalogueTableView->selectionModel()
        || !this->catalogueTableModel) {
        return;
    }
    // A click in the table is already what the table shows: redoing it as a single selection
    // would drop the rows picked together with Cmd or Shift.
    if (this->m_catalogueSelectionFromTable)
        return;

    this->syncingCatalogueSelection = true;
    const QModelIndex modelIndex =
            index < 0 ? QModelIndex() : this->catalogueTableModel->indexForEntry(index);
    if (!modelIndex.isValid()) {
        this->catalogueTableView->clearSelection();
    } else {
        if (modelIndex.parent().isValid())
            this->catalogueTableView->expand(modelIndex.parent());
        this->catalogueTableView->selectionModel()->setCurrentIndex(
                modelIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        // Only if it is not already in view, and never centred: recentring under
        // the pointer is what made the row move away between the two clicks of a
        // double-click in the image viewer.
        const QRect rowRect = this->catalogueTableView->visualRect(modelIndex);
        if (!rowRect.isValid()
            || !this->catalogueTableView->viewport()->rect().contains(rowRect.center()))
            this->catalogueTableView->scrollTo(modelIndex, QAbstractItemView::EnsureVisible);
    }
    this->syncingCatalogueSelection = false;
}

bool vtkWindowCube::catalogueWorldToPixel(double raDeg, double decDeg, std::array<double, 2> &pixel) const
{
    if (!std::isfinite(raDeg) || !std::isfinite(decDeg)) {
        return false;
    }

    if (!this->remoteHasCelestialAxes()) {
        return false;
    }

    // FK4-NO-E is never converted (skyFrameConvertible), as on the axes.
    if (!visivo::skyFrameConvertible(this->remoteNativeSkyFrame()))
        return false;
    double nativeX = raDeg;
    double nativeY = decDeg;
    const int nativeFrame = this->remoteNativeCelestialFrame();
    if (nativeFrame < 0) {
        return false;
    }
    if (nativeFrame != WCS_J2000) {
        wcscon(WCS_J2000, nativeFrame, 2000.0, 2000.0, &nativeX, &nativeY, 2000.0);
    }
    // Through the file's own projection (issue #741): SFL, SIN, TAN and CAR alike.
    return this->remoteNativePixelAt(nativeX, nativeY, pixel[0], pixel[1]);
}
