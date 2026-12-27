#include "vtkWindowImage.h"
#include "DrawingToolInteractorStyle.h"
#include "FileSheet.h"
#include "OverlayFilePicker.h"
#include "CubeWcsUtil.h"

#include "VlkbQueryComposer.h"
#include "ui_vtkWindowImage.h"
#include "CubeViewportGeometry.h"

#include "app/BackendClient.h"
#include "app/DiagnosticsManager.h"
#include "app/ThemeManager.h"
#include "CatalogueOverlayPolicy.h"
#include "CatalogueTableModel.h"
#include "CrossmatchOverlay.h"
#include "OverlayTreeRows.h"
#include "VlkbBandColours.h"
#include "WorkspaceChrome.h"
#include "InspectorPanel.h"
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
#include "SedBuilder.h"
#include "ToolRunStrip.h"
#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"
#include "SedWindow.h"
#include "qcustomplot.h"
#include "SidebarPanel.h"
#include "theme/SegmentedToggle.h"
#include "app/ThumbnailCache.h"
#include "theme/VisivoTheme.h"
#include "ToolResultDialog.h"
#include "vtkInteractorStyleProfile.h"
#include "vtkLegendScaleActorWCS.h"
#include "wcs.h"
#include "Settings.h"

#include <QGuiApplication>
#include <QMenu>

#include <vtkCamera.h>
#include <vtkActor2D.h>
#include <vtkAxisActor2D.h>
#include <vtkCommand.h>
#include <vtkPlane.h>
#include <vtkPolyDataMapper2D.h>
#include <vtkContourTriangulator.h>
#include <vtkCoordinate.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageSlice.h>
#include <vtkImageStack.h>
#include <vtkInteractorObserver.h>
#include <vtkInteractorStyleImage.h>
#include <vtkLineSource.h>
#include <vtkLookupTable.h>
#include <vtkMath.h>
#include <vtkNew.h>
#include <vtkPoints.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkUnsignedCharArray.h>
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
#include <QHash>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QPointer>
#include "app/ProductRegistry.h"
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
#include <QSaveFile>
#include <QTextStream>
#include <QFileInfo>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QtConcurrent>
#include <QInputDialog>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <QUrl>
#include <QUrlQuery>
#include <QSettings>
#include <QDir>
#include <QTimer>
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
#include "ColourSheet.h"
#include <QScopedValueRollback>
#include <QTabBar>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>
#include <QWidget>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>
#include <vector>
#include <cmath>
#include <cstring>
#include <sstream>

using namespace Qt::StringLiterals;
using namespace CubeGeom;  // shared viewport-geometry helpers (deduplicated)
namespace vo = visivo::overlays;

// ── Catalogue overlay ────────────────────────────────────────────────────────
// Extracted verbatim from vtkWindowImage.cpp. DS9/CSV/CRTF source catalogues as
// an interactive overlay (table, labels, hover, selection). Geometry helpers
// (computeVisibleImageBounds2D, pointInVisibleBounds) come from CubeGeom.

#ifdef __APPLE__
#include <malloc/malloc.h>
#elif defined(__linux__)
#include <malloc.h>
#endif

namespace {
/// What the program has allocated and not freed (not the resident size, which the allocator
/// keeps above it after a free): with VISIVO_CATALOGUE_DEBUG=1 removing an overlay logs it,
/// so memory the allocator merely keeps is told from memory the program still holds (#889).
std::size_t heapInUseBytes()
{
#ifdef __APPLE__
    malloc_statistics_t s;
    malloc_zone_statistics(nullptr, &s);
    return s.size_in_use;
#elif defined(__linux__) && defined(__GLIBC__)
    return static_cast<std::size_t>(mallinfo().uordblks);
#else
    return 0;
#endif
}
constexpr double catalogueMarkerHalfSize = 3.0;
constexpr int maxCatalogueLabelCount = 200;
constexpr int smartCatalogueLabelMaxVisible = 24;
constexpr double smartCatalogueLabelMinPixelsPerUnit = 2.5;
constexpr double catalogueHoverDisplayThresholdPx = 10.0;

/// The label of a source: the overlay's own colour, or - for the source selected
/// in the table or on the image - the colour of its selection ring, bold, on a
/// dark plate. The selected label used to look like any other, so a name that
/// appeared with "Show catalogue labels" off read as that switch being ignored.
void styleCatalogueLabel(vtkTextActor *actor, bool selected, const QColor &overlayColour)
{
    vtkTextProperty *text = actor->GetTextProperty();
    if (selected) {
        text->SetColor(0.15, 0.95, 1.0);   // the selection ring's colour (Setup.cpp)
        text->SetBold(true);
        text->SetBackgroundColor(0.05, 0.08, 0.12);
        text->SetBackgroundOpacity(0.78);
        CubeWcs::applyOverlayFont(text);   // the bold weight is a font file of its own (#877)
        return;
    }
    if (overlayColour.isValid())
        text->SetColor(overlayColour.redF(), overlayColour.greenF(), overlayColour.blueF());
    else
        text->SetColor(1.0, 0.65, 0.25);
    text->SetBold(false);
    text->SetBackgroundOpacity(0.0);
    CubeWcs::applyOverlayFont(text);
}

QString catalogueFrameName(CatalogueOverlayEntry::Frame frame)
{
    return frame == CatalogueOverlayEntry::Frame::Image ? QStringLiteral("image")
                                                        : QStringLiteral("sky");
}

QString catalogueShapeName(CatalogueOverlayEntry::Shape shape)
{
    switch (shape) {
    case CatalogueOverlayEntry::Shape::Ellipse:  return QStringLiteral("ellipse");
    case CatalogueOverlayEntry::Shape::Polyline: return QStringLiteral("polyline");
    default:                                     return QStringLiteral("marker");
    }
}

std::vector<std::array<double, 2>> buildEllipsePolyline(double centerX, double centerY, double radiusX,
                                                        double radiusY, double angleDeg, int samples = 96)
{
    std::vector<std::array<double, 2>> polyline;
    if (radiusX <= 0.0 || radiusY <= 0.0 || samples < 8) {
        return polyline;
    }
    polyline.reserve(static_cast<std::size_t>(samples + 1));
    const double angleRad = angleDeg * vtkMath::Pi() / 180.0;
    const double cosA = std::cos(angleRad);
    const double sinA = std::sin(angleRad);
    for (int i = 0; i <= samples; ++i) {
        const double t = (2.0 * vtkMath::Pi() * static_cast<double>(i)) / static_cast<double>(samples);
        const double ex = radiusX * std::cos(t);
        const double ey = radiusY * std::sin(t);
        polyline.push_back(
                { centerX + ex * cosA - ey * sinA, centerY + ex * sinA + ey * cosA });
    }
    return polyline;
}

// tanSkyToPix duplicated (also kept in main for the master-layer WCS code).

void tanSkyToPix(double lonDeg, double latDeg,
                        const std::array<double, 3> &crpix,
                        const std::array<double, 3> &crval,
                        const std::array<double, 3> &cdelt,
                        double &pixX, double &pixY)
{
    const double deg2rad = vtkMath::Pi() / 180.0;

    const double lon   = lonDeg  * deg2rad;
    const double lat   = latDeg  * deg2rad;
    const double lon0  = crval[0] * deg2rad;
    const double lat0  = crval[1] * deg2rad;

    const double dlon  = lon - lon0;
    const double denom = std::sin(lat0) * std::sin(lat)
                       + std::cos(lat0) * std::cos(lat) * std::cos(dlon);
    const double xi_r  = std::cos(lat) * std::sin(dlon) / denom;
    const double eta_r = (std::cos(lat0) * std::sin(lat)
                        - std::sin(lat0) * std::cos(lat) * std::cos(dlon)) / denom;

    const double rad2deg = 180.0 / vtkMath::Pi();
    pixX = xi_r  * rad2deg / cdelt[0] + (crpix[0] - 1.0);
    pixY = eta_r * rad2deg / cdelt[1] + (crpix[1] - 1.0);
}

// Project a native-frame world coordinate to pixels honouring the projection:
// gnomonic (TAN) for CTYPE "…-TAN", else the app's LINEAR model (crval + …·cdelt),
// which is exact for CAR — the projection the Hi-GAL cutouts use — and matches the
// displayed axes (remoteVoxelToWcs is linear).
void nativeWorldToPixel(const QString &ctype0, double nx, double ny,
                        const std::array<double, 3> &crpix,
                        const std::array<double, 3> &crval,
                        const std::array<double, 3> &cdelt,
                        double &pixX, double &pixY)
{
    if (ctype0.contains(u"-TAN"_s, Qt::CaseInsensitive)) {
        tanSkyToPix(nx, ny, crpix, crval, cdelt, pixX, pixY);
    } else {
        pixX = (nx - crval[0]) / cdelt[0] + (crpix[0] - 1.0);
        pixY = (ny - crval[1]) / cdelt[1] + (crpix[1] - 1.0);
    }
}


}  // namespace

/// What to call the catalogue in a message. Singular is the noun minus its "s",
/// which is true for all three.
QString vtkWindowImage::vlkbCatalogueNoun(VlkbOverlayKind kind)
{
    switch (kind) {
    case VlkbOverlayKind::Filaments: return QStringLiteral("filaments");
    case VlkbOverlayKind::Bubbles:   return QStringLiteral("bubbles");
    case VlkbOverlayKind::Sources:   break;
    }
    return QStringLiteral("sources");
}

void vtkWindowImage::loadCatalogueOverlay()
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
    // region list through the backend (issue #342), which reads every shape
    // and frame with the image's full WCS and reports what it cannot read.
    // The overlay's own ds9 reader skipped galactic and physical frames,
    // sexagesimal positions and image-frame shapes, and drew sky circles as
    // crosses without their size.
    if (path.endsWith(u".reg"_s, Qt::CaseInsensitive)
        || path.endsWith(u".crtf"_s, Qt::CaseInsensitive)) {
        this->importRegionsFromFile(
                path, u"Region files are read as regions (Tools \u25b8 Regions \u25b8 Import "
                      u"Region); the catalogue overlay takes tables."_s);
        return;
    }
    CatalogueOverlayParseResult parsed = CatalogueOverlayUtils::parseFile(path);
    if (!parsed.valid) {
        QMessageBox::warning(this, u"Catalogue Overlay"_s, parsed.errorMessage);
        return;
    }
    // Told apart by where the file is, not by its copy in a temporary folder, so loading the
    // same file again replaces its overlay.
    parsed.sourcePath = picked.identity();
    this->applyCatalogueOverlayResult(parsed);
}

// Project a parsed/queried catalogue onto the current image WCS and display it —
// the shared back end for both file overlays and the catalogue cross-match.
CatalogueOverlayLayer *vtkWindowImage::applyCatalogueOverlayResult(const CatalogueOverlayParseResult &parsed)
{
    // However this returns, the overlays block ends up showing the count that
    // is actually on screen.
    const QScopeGuard overlaysGuard([this]() { this->refreshOverlaysBlock(); });
    // An overlay is drawn on the view the user has: whatever the load touches, the camera
    // ends where it was (#855). The label and axis observers see the restored pose.
    const LinkedCameraSync::Pose cameraBefore = this->imageCameraPose();
    const QScopeGuard cameraGuard([this, cameraBefore]() {
        if (this->restoreImageCameraPose(cameraBefore))
            this->vtkRender();   // the frame the load drew was at the wrong camera
    });
    // Image-frame entries need no sky; any other is placed through it.
    if (std::any_of(parsed.entries.cbegin(), parsed.entries.cend(),
                    [](const CatalogueOverlayEntry &entry) {
                        return entry.frame != CatalogueOverlayEntry::Frame::Image;
                    })
        && this->catalogueBlockedByFrame(u"Catalogue Overlay"_s))
        return nullptr;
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
        return nullptr;
        }
    }

    // Built apart and put on the image only when something landed on it: the overlays
    // already there stay as they are until this one is ready.
    std::unique_ptr<CatalogueOverlayLayer> built = CatalogueOverlayLayer::create();
    CatalogueOverlayLayer &L = *built;
    L.name = parsed.sourceLabel.isEmpty() ? u"Catalogue"_s : parsed.sourceLabel;
    // The same file again replaces its overlay; a file of the same name from another
    // folder is another overlay and is told apart by its folder.
    L.sourceKey = parsed.sourcePath.isEmpty() ? L.name : parsed.sourcePath;
    int skippedProjection = 0;
    // Sky-frame markers are drawn as a small cross in full-res world units. A fixed
    // 3-px cross is invisible on a multi-thousand-pixel image (and on a decimated LOD
    // the world span is the full-res width, e.g. ~16000), so scale the cross to a small
    // fraction of the image so markers are actually visible. Keep a sensible floor for
    // tiny images. Uses full-res world extent (extent * spacing) so it is correct on
    // both decimated and full-res images.
    double markerHalfSize = catalogueMarkerHalfSize;
    if (this->layers) {
        if (auto *img = this->layers->getImageData(this->layers->getMasterIndex())) {
            int ext[6]; double sp[3];
            img->GetExtent(ext);
            img->GetSpacing(sp);
            const double worldW = (ext[1] - ext[0]) * sp[0];
            const double worldH = (ext[3] - ext[2]) * sp[1];
            markerHalfSize = std::max(catalogueMarkerHalfSize, 0.004 * std::max(worldW, worldH));
        }
    }
    for (const CatalogueOverlayEntry &entry : parsed.entries) {
        CatalogueOverlayEntry storedEntry = entry;
        std::array<double, 2> anchor{ 0.0, 0.0 };
        const int firstPolyline = static_cast<int>(L.polylines.size());
        if (entry.frame == CatalogueOverlayEntry::Frame::Image) {
            anchor = { entry.pixelX, entry.pixelY };
            if (entry.shape == CatalogueOverlayEntry::Shape::Ellipse) {
                auto ellipse = buildEllipsePolyline(entry.pixelX, entry.pixelY, entry.radiusX, entry.radiusY,
                                                    entry.angleDeg);
                if (ellipse.empty()) {
                    ++skippedProjection;
                    continue;
                }
                L.polylines.push_back(std::move(ellipse));
            } else if (entry.shape == CatalogueOverlayEntry::Shape::Polyline) {
                if (entry.polyline.size() < 2) {
                    ++skippedProjection;
                    continue;
                }
                // Anchor at the polyline centroid so the label/pick lands on it.
                double cx = 0.0, cy = 0.0;
                for (const auto &p : entry.polyline) { cx += p[0]; cy += p[1]; }
                anchor = { cx / entry.polyline.size(), cy / entry.polyline.size() };
                L.polylines.push_back(entry.polyline);
            }
        } else {
            if (!this->catalogueWorldToPixel(entry.raDeg, entry.decDeg, anchor)) {
                ++skippedProjection;
                continue;
            }

            L.polylines.push_back(
                    { { anchor[0] - markerHalfSize, anchor[1] },
                      { anchor[0] + markerHalfSize, anchor[1] } });
            L.polylines.push_back(
                    { { anchor[0], anchor[1] - markerHalfSize },
                      { anchor[0], anchor[1] + markerHalfSize } });
        }
        storedEntry.pixelX = anchor[0];
        storedEntry.pixelY = anchor[1];
        L.entries.push_back(storedEntry);
        L.pixels.push_back(anchor);
        L.sourceFirstPolyline.push_back(firstPolyline);
        L.sourcePolylineCount.push_back(
                static_cast<int>(L.polylines.size()) - firstPolyline);
        L.labelTexts.push_back(entry.label);
        // Per-polyline colour + band tag (parallel to catalogueOverlayPolylines).
        const bool custom = entry.color[0] >= 0.0;
        const std::array<unsigned char, 3> rgb = custom
                ? visivo::vlkb::toBytes({ entry.color[0], entry.color[1], entry.color[2] })
                : std::array<unsigned char, 3>{ 255, 115, 38 };   // default overlay orange
        for (int p = firstPolyline;
             p < static_cast<int>(L.polylines.size()); ++p) {
            L.polylineColors.push_back(rgb);
            L.polylineBand.push_back(entry.band);
        }
    }

    if (L.pixels.empty()) {
        // Nothing landed on the image: the overlay of the same name this load would have
        // replaced goes as well. Leaving it drawn beside a message that says nothing was
        // found is the one state that says two things at once.
        for (const auto &other : this->m_catalogueLayers) {
            if (other->sourceKey == L.sourceKey) {
                this->removeCatalogueLayer(other->id);
                break;
            }
        }
        QMessageBox::warning(this, u"Catalogue Overlay"_s,
                             u"No sources could be projected onto the current image WCS."_s);
        return nullptr;
    }

    L.frameLabel = parsed.frameLabel;
    L.extraFields = parsed.extraFields;
    L.summary = u"%1 sources from %2 (%3)"_s.arg(L.pixels.size()).arg(parsed.sourceLabel,
                                                                       parsed.frameLabel);
    L.computeBounds();
    const bool replacing = std::any_of(this->m_catalogueLayers.cbegin(), this->m_catalogueLayers.cend(),
                                       [&](const auto &other) { return other->sourceKey == L.sourceKey; });
    if (!replacing) {
        QStringList taken;
        for (const auto &other : this->m_catalogueLayers)
            taken << other->name;
        const QString folder = parsed.sourcePath.isEmpty()
                ? QString()
                : QFileInfo(parsed.sourcePath).absoluteDir().dirName();
        L.name = vo::uniqueOverlayName(taken, L.name, folder);
    }
    CatalogueOverlayLayer *placed = this->installCatalogueLayer(std::move(built));
    this->rebuildCatalogueOverlay(*placed);
    placed->actor->SetVisibility(placed->visible ? 1 : 0);
    // A load shows the table; switching between overlays later does not reopen a dock the
    // user closed.
    if (this->catalogueDock && placed->visible)
        this->catalogueDock->show();
    // The table, the Tools entries and the Inspector block are about the overlay just
    // loaded; its band panel (VLKB sources only) is mounted by that caller.
    this->setActiveCatalogue(placed->id);
    this->updateCatalogueOverlayLabels();
    // One message, caveat included: a warning shown before this line was
    // overwritten by it in the same synchronous flow.
    const QString loaded =
            u"Catalogue overlay loaded: %1 sources (%2)."_s
                    .arg(placed->pixels.size())
                    .arg(parsed.frameLabel);
    this->showPersistentStatusMessage(
            parsed.errorMessage.isEmpty() ? loaded : loaded + u" "_s + parsed.errorMessage,
            parsed.errorMessage.isEmpty() ? 3000 : 8000);
    if (skippedProjection > 0 || parsed.skippedEntries > 0) {
        qDebug().noquote() << QStringLiteral("[catalogue] loaded=%1 skipped_parse=%2 skipped_wcs=%3")
                                          .arg(L.pixels.size())
                                          .arg(parsed.skippedEntries)
                                          .arg(skippedProjection);
    }
    ui->vtk->renderWindow()->Render();
    return placed;
}

void vtkWindowImage::crossmatchCatalogue()
{
    if (this->m_crossmatchWatcher.isRunning())
        return;
    if (!this->remoteHasCelestialAxes()) {
        QMessageBox::warning(this, u"Cross-match"_s,
                             u"Cross-match requires celestial WCS information."_s);
        return;
    }
    if (this->remoteDatasetId.isEmpty())
        return;

    // Parameter dialog: which external catalogue + search radius.
    QDialog dlg(this);
    dlg.setWindowTitle(u"Cross-match with Catalogue"_s);
    auto *form = new QFormLayout(&dlg);
    auto *combo = new QComboBox(&dlg);
    combo->addItems({ u"simbad"_s, u"2MASS"_s, u"NVSS"_s, u"FIRST"_s });
    form->addRow(u"Catalogue"_s, combo);
    auto *spin = new QDoubleSpinBox(&dlg);
    spin->setRange(1.0, 3600.0);
    spin->setValue(60.0);
    spin->setSuffix(u" arcsec"_s);
    form->addRow(u"Search radius"_s, spin);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;

    // Query off the GUI thread — external catalogue services can be slow. The
    // worker converts the result into a CatalogueOverlayParseResult (valid/error
    // encoded there) so the finished handler just projects it like a file overlay.
    const QString url = this->remoteBackendUrl;
    const QString token = this->remoteBackendToken;
    const QString sid = this->remoteSessionId;
    const QString dsid = this->remoteDatasetId;
    const QString catalogue = combo->currentText();
    const double radius = spin->value();

    if (this->actionCrossmatch)
        this->actionCrossmatch->setEnabled(false);
    // The result handler is generic (it just projects a parse result), so the
    // parameters that produced it have to be kept here or the product could only
    // say "some catalogue, some radius".
    this->m_crossmatchCatalogue = catalogue;
    this->m_crossmatchRadiusArcsec = radius;
    this->statusBar()->showMessage(u"Cross-matching against %1…"_s.arg(catalogue));

    this->m_crossmatchWatcher.setFuture(QtConcurrent::run(
            [url, token, sid, dsid, radius, catalogue]() -> CatalogueOverlayParseResult {
                CatalogueOverlayParseResult out;
                try {
                    BackendClient c(url, token);
                    if (!sid.isEmpty())
                        c.setSessionId(sid);
                    const BackendCrossmatchResult r = c.requestCrossmatch(dsid, radius, catalogue);
                    if (!r.valid) {
                        out.errorMessage = r.error.isEmpty() ? QStringLiteral("Cross-match failed.")
                                                             : r.error;
                        return out;
                    }
                    out = vo::crossmatchOverlay(r, catalogue);
                } catch (const std::exception &e) {
                    out.valid = false;
                    out.errorMessage = QString::fromUtf8(e.what());
                } catch (...) {
                    out.valid = false;
                    out.errorMessage = QStringLiteral("unknown error during cross-match");
                }
                return out;
            }));
}

void vtkWindowImage::onCrossmatchReady()
{
    if (this->actionCrossmatch)
        this->actionCrossmatch->setEnabled(true);
    this->statusBar()->clearMessage();
    const CatalogueOverlayParseResult parsed = this->m_crossmatchWatcher.result();
    if (!parsed.valid) {
        QMessageBox::warning(this, u"Cross-match"_s,
                             u"Cross-match failed:\n%1"_s.arg(parsed.errorMessage));
        return;
    }
    if (parsed.entries.empty()) {
        this->showPersistentStatusMessage(
                u"Cross-match: no catalogue sources in this image footprint."_s, 4000);
        // Still a result, and one worth keeping: "nothing within 60 arcsec of
        // this field" is an answer, and without a row the run left no trace at
        // all once the status message timed out.
        this->recordCrossmatch(0);
        return;
    }
    this->applyCatalogueOverlayResult(parsed);
    this->recordCrossmatch(static_cast<int>(parsed.entries.size()));
}

void vtkWindowImage::recordCrossmatch(int matches)
{
    const QString label = u"Cross-match with %1"_s.arg(
            m_crossmatchCatalogue.isEmpty() ? u"catalogue"_s : m_crossmatchCatalogue);
    QVariantMap params;
    params.insert(u"Catalogue"_s, m_crossmatchCatalogue);
    params.insert(u"Search radius"_s, u"%1 arcsec"_s.arg(m_crossmatchRadiusArcsec, 0, 'g', 4));
    params.insert(u"Matches"_s, QString::number(matches));
    params.insert(u"Scope"_s, u"this image's footprint"_s);

    const QVariantMap record = ToolResultDialog::makeRecord(
            u"Cross-match"_s,
            u"%1, within %2 arcsec of this image's footprint"_s.arg(m_crossmatchCatalogue)
                    .arg(m_crossmatchRadiusArcsec, 0, 'g', 4),
            { { u"Result"_s,
                { { u"Catalogue"_s, m_crossmatchCatalogue },
                  { u"Search radius"_s,
                    u"%1 arcsec"_s.arg(m_crossmatchRadiusArcsec, 0, 'g', 4) },
                  { u"Sources matched"_s, QString::number(matches) } } } });

    // One row per run, not one per catalogue: two radii against the same
    // catalogue are two different answers.
    this->registerAnalysisProduct(u"crossmatch"_s, label, params,
                                  this->scopedProductId(u"crossmatch-%1"_s.arg(
                                          ++this->m_crossmatchRunCount)),
                                  record);
}

CatalogueOverlayLayer *vtkWindowImage::catalogueLayerById(int id) const
{
    for (const auto &layer : this->m_catalogueLayers)
        if (layer->id == id)
            return layer.get();
    return nullptr;
}

CatalogueOverlayLayer *vtkWindowImage::activeCatalogue() const
{
    return this->catalogueLayerById(this->m_activeCatalogueId);
}

CatalogueOverlayLayer *vtkWindowImage::catalogueLayerOfKey(const QString &key) const
{
    return this->catalogueLayerById(vo::catalogueIdOfKey(key));
}

CatalogueOverlayLayer *vtkWindowImage::installCatalogueLayer(
        std::unique_ptr<CatalogueOverlayLayer> layer)
{
    auto *renderer = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer();
    // The table reads the entries of the active overlay: it lets go before they go.
    this->detachCatalogueTable();
    CatalogueOverlayLayer *placed = nullptr;
    const auto same = std::find_if(this->m_catalogueLayers.begin(), this->m_catalogueLayers.end(),
                                   [&](const auto &other) { return other->sourceKey == layer->sourceKey; });
    if (same != this->m_catalogueLayers.end()) {
        // The same catalogue again (a new query, the file reloaded): it takes the place, the
        // row, the colour, the visibility, the labels and the bands switched off of the one
        // on the image.
        CatalogueOverlayLayer &old = **same;
        layer->id = old.id;
        layer->name = old.name;
        layer->colour = old.colour;
        layer->visible = old.visible;
        layer->labels = old.labels;
        layer->hiddenBands = old.hiddenBands;
        // The sources the user hid stay hidden when the same catalogue is read again.
        layer->hiddenEntries = vo::carryHiddenEntries(old.entries, old.hiddenEntries,
                                                      layer->entries);
        layer->replacedExisting = true;
        old.removeFrom(renderer);
        old.release();
        *same = std::move(layer);
        placed = same->get();
    } else {
        layer->id = this->m_nextCatalogueId++;
        QStringList inUse;
        for (const auto &other : this->m_catalogueLayers)
            inUse << other->colour.name();
        layer->colour = QColor(vo::nextCatalogueColour(inUse));
        this->m_catalogueLayers.push_back(std::move(layer));
        placed = this->m_catalogueLayers.back().get();
    }
    placed->actor->GetProperty()->SetColor(placed->colour.redF(), placed->colour.greenF(),
                                           placed->colour.blueF());
    placed->addTo(renderer);
    // Inside the frame of the axes, as the others are.
    if (m_catalogueClipOn)
        placed->setClippingPlanes(m_catalogueClip);
    this->m_cataloguePickStamp[0] = std::numeric_limits<double>::quiet_NaN();
    return placed;
}

void vtkWindowImage::removeCatalogueLayer(int id)
{
    const auto it = std::find_if(this->m_catalogueLayers.begin(), this->m_catalogueLayers.end(),
                                 [id](const auto &layer) { return layer->id == id; });
    if (it == this->m_catalogueLayers.end())
        return;
    // However this returns, the overlays block ends up showing the count that
    // is actually on screen.
    const QScopeGuard overlaysGuard([this]() { this->refreshOverlaysBlock(); });
    this->detachCatalogueTable();   // before the entries go
    this->m_cataloguePickStamp[0] = std::numeric_limits<double>::quiet_NaN();
    const bool memoryDebug = qEnvironmentVariableIntValue("VISIVO_CATALOGUE_DEBUG") != 0;
    const std::size_t heapBefore = memoryDebug ? heapInUseBytes() : 0;
    const QString removedName = (*it)->name;
    auto *renderer = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer();
    (*it)->removeFrom(renderer);
    // Removing the overlay frees what it held, not only its length (#861): a catalogue
    // of a few hundred thousand sources keeps its capacity after clear().
    (*it)->release();
    this->m_catalogueLayers.erase(it);
    if (memoryDebug)
        qInfo().noquote() << QStringLiteral("[catalogue] removed '%1': heap in use %2 MB -> %3 MB")
                                     .arg(removedName)
                                     .arg(double(heapBefore) / 1e6, 0, 'f', 1)
                                     .arg(double(heapInUseBytes()) / 1e6, 0, 'f', 1);
    if (this->m_activeCatalogueId == id) {
        this->m_activeCatalogueId = this->m_catalogueLayers.empty()
                ? -1
                : this->m_catalogueLayers.back()->id;
    }
    this->setActiveCatalogue(this->m_activeCatalogueId);
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::clipCatalogueOverlays(const std::array<double, 4> *worldFrame)
{
    if (!worldFrame) {
        if (!m_catalogueClipOn)
            return;
        m_catalogueClipOn = false;
        for (const auto &layer : m_catalogueLayers)
            layer->setClippingPlanes(nullptr);
        return;
    }
    const auto planes = visivo::frameClipPlanes((*worldFrame)[0], (*worldFrame)[1],
                                                (*worldFrame)[2], (*worldFrame)[3]);
    if (!m_catalogueClip) {
        m_catalogueClip = vtkSmartPointer<vtkPlaneCollection>::New();
        for (std::size_t i = 0; i < planes.size(); ++i)
            m_catalogueClip->AddItem(vtkSmartPointer<vtkPlane>::New());
    }
    m_catalogueClip->InitTraversal();
    for (const auto &p : planes) {
        vtkPlane *plane = m_catalogueClip->GetNextItem();
        plane->SetOrigin(p.originX, p.originY, 0.0);
        plane->SetNormal(p.normalX, p.normalY, 0.0);
    }
    m_catalogueClip->Modified();
    if (!m_catalogueClipOn) {
        m_catalogueClipOn = true;
        for (const auto &layer : m_catalogueLayers)
            layer->setClippingPlanes(m_catalogueClip);
    }
}

void vtkWindowImage::clearCatalogueOverlay()
{
    if (const CatalogueOverlayLayer *active = this->activeCatalogue())
        this->removeCatalogueLayer(active->id);
}

void vtkWindowImage::clearAllCatalogueOverlays()
{
    std::vector<int> ids;
    for (const auto &layer : this->m_catalogueLayers)
        ids.push_back(layer->id);
    for (const int id : ids)
        this->removeCatalogueLayer(id);
    // The tool rows and the table under the image go with the overlays and the view changes
    // size; the axes are asked for again for the size it has now (#916).
    this->requestWcsOverlayRender();
}

void vtkWindowImage::setActiveCatalogue(int id)
{
    if (!this->catalogueLayerById(id) && !this->m_catalogueLayers.empty())
        id = this->m_catalogueLayers.back()->id;
    this->m_activeCatalogueId = this->m_catalogueLayers.empty() ? -1 : id;
    // The picked sources are those of the overlay the table shows.
    this->clearMarkedCatalogueSources(this->activeCatalogue());
    this->refreshCatalogueTabs();
    this->refreshCatalogueTable();
    this->syncCatalogueActions();
    this->refreshCatalogueSettings();
    this->updateCatalogueInfoPanel();
    this->refreshOverlaysBlock();
}

void vtkWindowImage::syncCatalogueActions()
{
    const CatalogueOverlayLayer *active = this->activeCatalogue();
    // Without the signals: the toggles only show the state, the overlay holds it.
    const auto show = [&](QAction *action, bool enabled, bool checked, bool checkable) {
        if (!action)
            return;
        const QSignalBlocker blocker(action);
        action->setEnabled(enabled);
        if (checkable)
            action->setChecked(checked);
    };
    show(this->actionShowCatalogueOverlay, active != nullptr, active && active->visible, true);
    show(this->actionShowCatalogueLabels, active != nullptr, active && active->labels, true);
    show(this->actionClearCatalogueOverlay, active != nullptr, false, false);
    show(this->actionClearAllCatalogueOverlays, !this->m_catalogueLayers.empty(), false, false);
    this->refreshOverlaysBlock();
}

QColor vtkWindowImage::askOverlayColour(const QColor &initial, const QString &title)
{
    // The one place a catalogue colour is asked: the overlay's and each VLKB band's.
    return visivo::runColourSheet(this, initial, title);
}

void vtkWindowImage::setCatalogueOverlayColour(CatalogueOverlayLayer &layer, const QColor &colour)
{
    if (!colour.isValid())
        return;
    layer.colour = colour;
    layer.actor->GetProperty()->SetColor(colour.redF(), colour.greenF(), colour.blueF());
    // The labels take the colour at the next update (the selected one keeps its own).
    this->updateCatalogueOverlayLabels();
    this->refreshOverlaysBlock();
    if (ui && ui->vtk && ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::setCatalogueLayerVisible(CatalogueOverlayLayer &layer, bool visible)
{
    layer.visible = visible;
    layer.actor->SetVisibility(visible ? 1 : 0);
    if (!visible) {
        // Hidden at once, whether or not the labels are being updated just now.
        for (const auto &label : layer.labelActors)
            label->SetVisibility(0);
        layer.hoverActor->VisibilityOff();
        layer.selectionActor->VisibilityOff();
        // A source in a hidden overlay is not selected: the info line, the table and a
        // click that would point at it must not keep it.
        layer.hovered = -1;
        const bool hadSelection = layer.selected >= 0;
        layer.selected = -1;
        this->rebuildCatalogueHighlightOverlay(layer, layer.hoverPoints, layer.hoverCells,
                                               layer.hoverData, -1);
        this->rebuildCatalogueHighlightOverlay(layer, layer.selectionPoints, layer.selectionCells,
                                               layer.selectionData, -1);
        this->updateCatalogueInfoPanel();
        if (hadSelection && this->activeCatalogue() == &layer)
            emit this->catalogueSourceSelectionChanged(-1);
    }
    this->m_cataloguePickStamp[0] = std::numeric_limits<double>::quiet_NaN();
    // The labels and the two highlights are placed for every overlay that is shown.
    this->updateCatalogueOverlayLabels();
    if (this->activeCatalogue() == &layer)
        this->syncCatalogueActions();
    else
        this->refreshOverlaysBlock();
    if (ui && ui->vtk && ui->vtk->renderWindow()) {
        ui->vtk->renderWindow()->Render();
    }
}

void vtkWindowImage::setCatalogueLayerLabels(CatalogueOverlayLayer &layer, bool on)
{
    layer.labels = on;
    this->updateCatalogueOverlayLabels();
    if (this->activeCatalogue() == &layer)
        this->syncCatalogueActions();
    this->vtkRender();
}

void vtkWindowImage::showOnlyCatalogueSources(CatalogueOverlayLayer &layer, const QSet<int> &keep)
{
    layer.hiddenEntries = vo::hiddenExcept(layer.sourceCount(), keep);
    this->catalogueHiddenSourcesChanged(layer);
}

void vtkWindowImage::hideCatalogueSources(CatalogueOverlayLayer &layer, const QSet<int> &hide)
{
    for (const int i : hide)
        if (i >= 0 && i < layer.sourceCount())
            layer.hiddenEntries.insert(i);
    this->catalogueHiddenSourcesChanged(layer);
}

void vtkWindowImage::showAllCatalogueSources(CatalogueOverlayLayer &layer)
{
    layer.hiddenEntries.clear();
    this->catalogueHiddenSourcesChanged(layer);
}

void vtkWindowImage::catalogueHiddenSourcesChanged(CatalogueOverlayLayer &layer)
{
    // A hidden source is neither hovered nor the one the info panel describes.
    if (layer.hovered >= 0 && layer.hiddenEntries.contains(layer.hovered))
        layer.hovered = -1;
    if (layer.selected >= 0 && layer.hiddenEntries.contains(layer.selected))
        this->selectCatalogueSource(&layer, -1);
    this->m_cataloguePickStamp[0] = std::numeric_limits<double>::quiet_NaN();
    this->rebuildCatalogueOverlay(layer);
    this->updateCatalogueInfoPanel();
    if (this->activeCatalogue() == &layer && this->catalogueTableModel) {
        this->catalogueTableModel->hiddenEntriesChanged();
        // "(hidden)" widens the first column.
        if (this->catalogueTableView)
            this->catalogueTableView->resizeColumnToContents(0);
    }
    this->refreshCatalogueTabs();
    this->refreshOverlaysBlock();
    this->vtkRender();
}

void vtkWindowImage::clearMarkedCatalogueSources(const CatalogueOverlayLayer *except)
{
    for (const auto &other : this->m_catalogueLayers) {
        if (other.get() == except || other->marked.isEmpty())
            continue;
        other->marked.clear();
        this->rebuildCatalogueHighlightOverlay(*other, other->selectionPoints, other->selectionCells,
                                               other->selectionData, other->selected);
        other->selectionActor->SetVisibility(other->selected >= 0 ? 1 : 0);
    }
}

void vtkWindowImage::toggleMarkedCatalogueSource(CatalogueOverlayLayer &layer, int index)
{
    if (index < 0 || index >= layer.sourceCount())
        return;
    // One set of picked sources at a time, in whichever overlay it is.
    this->clearMarkedCatalogueSources(&layer);
    // The source that was selected is the first of the set (the rule of the cube window too).
    layer.marked = visivo::overlays::sourcesAfterClick(layer.marked, layer.selected, index, true);
    const bool added = layer.marked.contains(index);
    // The table follows (selected + marked), and the rings are drawn for all of them.
    this->selectCatalogueSource(&layer, added ? index : -1);
    this->rebuildCatalogueHighlightOverlay(layer, layer.selectionPoints, layer.selectionCells,
                                           layer.selectionData, layer.selected);
    this->updateCatalogueOverlayLabels();
    this->vtkRender();
}

QSet<int> vtkWindowImage::tableSelectedCatalogueEntries() const
{
    QSet<int> entries;
    if (!this->catalogueTableView || !this->catalogueTableView->selectionModel()
        || !this->catalogueTableModel)
        return entries;
    const QModelIndexList rows = this->catalogueTableView->selectionModel()->selectedRows();
    for (const QModelIndex &row : rows) {
        const int entry = this->catalogueTableModel->entryIndexFor(row);
        if (entry >= 0)
            entries.insert(entry);
    }
    return entries;
}

void vtkWindowImage::rebuildCatalogueOverlay(CatalogueOverlayLayer &L)
{
    L.points->Reset();
    L.cells->Reset();
    L.labelIndices.clear();
    auto cellColors = vtkSmartPointer<vtkUnsignedCharArray>::New();
    cellColors->SetNumberOfComponents(3);
    cellColors->SetName("colors");
    // Outlines of a band toggled off, or of a source the user hid, are left out.
    const std::vector<char> shown = vo::shownPolylines(
            L.sourceFirstPolyline, L.sourcePolylineCount, L.polylineBand, L.hiddenBands,
            L.hiddenEntries, L.polylines.size());
    for (std::size_t p = 0; p < L.polylines.size(); ++p) {
        const auto &polyline = L.polylines[p];
        if (polyline.size() < 2 || !shown[p]) {
            continue;
        }
        L.cells->InsertNextCell(static_cast<vtkIdType>(polyline.size()));
        for (const auto &point : polyline) {
            const vtkIdType id = L.points->InsertNextPoint(point[0], point[1], 0.0);
            L.cells->InsertCellPoint(id);
        }
        const std::array<unsigned char, 3> rgb = (p < L.polylineColors.size())
                ? L.polylineColors[p]
                : std::array<unsigned char, 3>{ 255, 115, 38 };
        cellColors->InsertNextTypedTuple(rgb.data());
    }
    // Per-cell colours are only used when the overlay carries per-band tags
    // (VLKB multi-band sources). For plain CSV/ds9 overlays and filaments the band
    // is empty, so keep the single actor property colour: their appearance is
    // unchanged. (catalogueOverlayPolylineColors is always populated with a default
    // orange, so it cannot be used to distinguish the two cases.)
    const bool usePerCellColor =
            std::any_of(L.polylineBand.cbegin(),
                        L.polylineBand.cend(),
                        [](const QString &b) { return !b.isEmpty(); });
    if (usePerCellColor) {
        L.data->GetCellData()->SetScalars(cellColors);
    } else {
        L.data->GetCellData()->SetScalars(nullptr);
    }
    if (auto *m = L.actor->GetMapper()) {
        if (usePerCellColor) {
            m->SetScalarModeToUseCellData();
            m->SetColorModeToDirectScalars();
            m->ScalarVisibilityOn();
        } else {
            m->ScalarVisibilityOff();
        }
    }
    for (std::size_t i = 0; i < L.pixels.size(); ++i) {
        if (!L.labelTexts.value(static_cast<qsizetype>(i)).trimmed().isEmpty()
            && !L.hiddenEntries.contains(static_cast<int>(i))
            && static_cast<int>(L.labelIndices.size()) < maxCatalogueLabelCount) {
            L.labelIndices.push_back(static_cast<int>(i));
        }
    }
    L.data->SetPoints(L.points);
    L.data->SetLines(L.cells);
    L.data->Modified();

    auto *renderer = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (!renderer) {
        return;
    }
    for (const auto &actor : L.labelActors) {
        renderer->RemoveViewProp(actor);
    }
    L.labelActors.clear();
    for (int index : L.labelIndices) {
        auto actor = vtkSmartPointer<vtkTextActor>::New();
        actor->SetInput(L.labelTexts.value(index).toUtf8().constData());
        actor->GetTextProperty()->SetFontSize(12);
        actor->GetTextProperty()->SetShadow(true);
        CubeWcs::applyOverlayFont(actor->GetTextProperty());
        styleCatalogueLabel(actor, index == L.selected, L.perBand() ? QColor() : L.colour);
        actor->SetVisibility(L.visible ? 1 : 0);
        renderer->AddViewProp(actor);
        L.labelActors.push_back(actor);
    }
    this->rebuildCatalogueHighlightOverlay(L, L.hoverPoints,
                                           L.hoverCells,
                                           L.hoverData,
                                           L.hovered);
    this->rebuildCatalogueHighlightOverlay(L, L.selectionPoints,
                                           L.selectionCells,
                                           L.selectionData,
                                           L.selected);
    L.hoverActor->SetVisibility(L.hovered >= 0 ? 1 : 0);
    L.selectionActor->SetVisibility(L.selected >= 0 || !L.marked.isEmpty() ? 1 : 0);
    this->updateCatalogueOverlayLabels();
}

void vtkWindowImage::updateCatalogueOverlayLabels()
{
    if (this->suspendHeavyOverlayUpdates) {
        return;
    }
    // An overlay that is not shown draws nothing: no label, no ring.
    bool anyShown = false;
    for (const auto &layer : this->m_catalogueLayers) {
        if (layer->visible) {
            anyShown = true;
            continue;
        }
        for (const auto &actor : layer->labelActors)
            actor->SetVisibility(0);
        layer->hoverActor->VisibilityOff();
        layer->selectionActor->VisibilityOff();
    }
    if (!anyShown)
        return;
    auto *renderer = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (!renderer) {
        return;
    }

    const auto visible = computeVisibleImageBounds2D(
            renderer, this->layers ? this->layers->getImageData(this->layers->getMasterIndex()) : nullptr);
    const int *size = renderer->GetSize();
    const double pixelsPerUnitX =
            (visible.valid && size && (visible.xmax - visible.xmin) > 0.0)
            ? static_cast<double>(size[0]) / (visible.xmax - visible.xmin)
            : 0.0;
    const double pixelsPerUnitY =
            (visible.valid && size && (visible.ymax - visible.ymin) > 0.0)
            ? static_cast<double>(size[1]) / (visible.ymax - visible.ymin)
            : 0.0;

    auto *interactor = ui->vtk->renderWindow()->GetInteractor();
    const int *eventPos = interactor ? interactor->GetEventPosition() : nullptr;
    vtkNew<vtkCoordinate> coordinate;
    coordinate->SetCoordinateSystemToWorld();
    // The source under the pointer, in whichever overlay it is: one hover at a time.
    const bool anyHovered = std::any_of(this->m_catalogueLayers.cbegin(), this->m_catalogueLayers.cend(),
                                        [](const auto &l) { return l->visible && l->hovered >= 0; });
    if (eventPos && !anyHovered) {
        // The pick walks every source of every overlay, on every render: when the pointer,
        // the camera and the overlays are as they were when it last found nothing, it
        // would find nothing again.
        auto *camera = renderer->GetActiveCamera();
        double focal[3] = { 0.0, 0.0, 0.0 };
        if (camera)
            camera->GetFocalPoint(focal);
        const std::array<double, 6> stamp{ double(eventPos[0]), double(eventPos[1]),
                                           camera ? camera->GetParallelScale() : 0.0, focal[0], focal[1],
                                           double(size ? size[0] : 0) };
        if (stamp != this->m_cataloguePickStamp) {
            const CataloguePick pick = this->pickCatalogueSource(eventPos[0], eventPos[1], renderer);
            if (pick.layer) {
                pick.layer->hovered = pick.index;
                this->rebuildCatalogueHighlightOverlay(*pick.layer, pick.layer->hoverPoints,
                                                       pick.layer->hoverCells, pick.layer->hoverData,
                                                       pick.index);
            } else {
                this->m_cataloguePickStamp = stamp;
            }
        }
    }

    for (const auto &layerPtr : this->m_catalogueLayers) {
        CatalogueOverlayLayer &L = *layerPtr;
        if (!L.visible)
            continue;
        int visibleSources = 0;
        for (std::size_t i = 0; i < L.pixels.size(); ++i) {
            if (pointInVisibleBounds(L.pixels[i], visible) && !L.hiddenEntries.contains(static_cast<int>(i))) {
                ++visibleSources;
            }
        }
        const bool smartVisible = L.labels && visibleSources <= smartCatalogueLabelMaxVisible
                && std::max(pixelsPerUnitX, pixelsPerUnitY) >= smartCatalogueLabelMinPixelsPerUnit;
        const bool showHoveredLabel = L.hovered >= 0;

        for (std::size_t i = 0; i < L.labelActors.size() && i < L.labelIndices.size(); ++i) {
            const int pointIndex = L.labelIndices[i];
            if (pointIndex < 0 || static_cast<std::size_t>(pointIndex) >= L.pixels.size()) {
                L.labelActors[i]->SetVisibility(0);
                continue;
            }
            // Suppress labels of sources whose band is toggled off or that the user hid.
            if (L.sourceHidden(static_cast<std::size_t>(pointIndex))) {
                L.labelActors[i]->SetVisibility(0);
                continue;
            }
            coordinate->SetValue(L.pixels[pointIndex][0], L.pixels[pointIndex][1], 0.0);
            int *display = coordinate->GetComputedDisplayValue(renderer);
            if (!display) {
                L.labelActors[i]->SetVisibility(0);
                continue;
            }
            // Counted from the corner of the panel the label is drawn in (the first renderer's).
            const int *panelOrigin = renderer->GetOrigin();
            CubeWcs::placeInViewport(L.labelActors[i], display[0] + 4 - panelOrigin[0],
                                     display[1] + 4 - panelOrigin[1]);
            const bool selectedHere = pointIndex == L.selected;
            const bool showThis = smartVisible || (showHoveredLabel && pointIndex == L.hovered)
                    || selectedHere;
            styleCatalogueLabel(L.labelActors[i], selectedHere, L.perBand() ? QColor() : L.colour);
            L.labelActors[i]->SetVisibility(showThis ? 1 : 0);
        }
        L.hoverActor->SetVisibility(L.hovered >= 0 && L.hovered != L.selected ? 1 : 0);
        L.selectionActor->SetVisibility(L.selected >= 0 || !L.marked.isEmpty() ? 1 : 0);
    }
}

void vtkWindowImage::refreshCatalogueOverlayInteraction(int displayX, int displayY, bool fromClick)
{
    const bool anyShown = std::any_of(this->m_catalogueLayers.cbegin(), this->m_catalogueLayers.cend(),
                                      [](const auto &l) { return l->visible; });
    if (!anyShown) {
        return;
    }

    auto *renderer = this->rendererAt(displayX, displayY);
    if (!renderer) {
        return;
    }

    double hoverDistance = 0.0;
    const CataloguePick pick = this->pickCatalogueSource(displayX, displayY, renderer, &hoverDistance);
    for (const auto &layerPtr : this->m_catalogueLayers) {
        CatalogueOverlayLayer &L = *layerPtr;
        const int hoveredIndex = pick.layer == &L ? pick.index : -1;
        if (hoveredIndex == L.hovered)
            continue;
        qDebug().noquote() << QStringLiteral("[catalogue:image] hover layer=%1 index=%2 distance_px=%3")
                                      .arg(L.name)
                                      .arg(hoveredIndex)
                                      .arg(hoverDistance, 0, 'f', 2);
        L.hovered = hoveredIndex;
        this->rebuildCatalogueHighlightOverlay(L, L.hoverPoints, L.hoverCells, L.hoverData, L.hovered);
    }

    if (fromClick) {
        qDebug().noquote() << QStringLiteral("[catalogue:image] select index=%1").arg(pick.index);
        // Cmd-click (Ctrl elsewhere) adds the source to the ones picked together (#950). One
        // that misses every source leaves the picked set as it is.
        auto *iren = ui && ui->vtk && ui->vtk->renderWindow() ? ui->vtk->renderWindow()->GetInteractor()
                                                               : nullptr;
        if (visivo::overlays::addKeyHeld(iren)) {
            if (pick.layer)
                this->toggleMarkedCatalogueSource(*pick.layer, pick.index);
        } else {
            this->clearMarkedCatalogueSources(nullptr);
            this->selectCatalogueSource(pick.layer, pick.index);
        }
    }

    this->updateCatalogueOverlayLabels();
}

vtkWindowImage::CataloguePick vtkWindowImage::pickCatalogueSource(int displayX, int displayY,
                                                                  vtkRenderer *renderer,
                                                                  double *distancePx) const
{
    CataloguePick best;
    double bestDistance = std::numeric_limits<double>::quiet_NaN();
    for (const auto &layer : this->m_catalogueLayers) {
        if (!layer->visible)
            continue;
        double distance = 0.0;
        const int index = this->catalogueSourceIndexNearDisplayPosition(*layer, displayX, displayY,
                                                                        renderer, &distance);
        if (index < 0)
            continue;
        // Where overlays lie over one another the nearest source wins, the later overlay
        // (drawn on top) when two are as near.
        if (!best.layer || distance <= bestDistance) {
            best = { layer.get(), index };
            bestDistance = distance;
        }
    }
    if (distancePx)
        *distancePx = bestDistance;
    return best;
}

int vtkWindowImage::catalogueSourceIndexNearDisplayPosition(const CatalogueOverlayLayer &L, int displayX,
                                                            int displayY, vtkRenderer *renderer,
                                                            double *distancePx) const
{
    if (distancePx) {
        *distancePx = std::numeric_limits<double>::quiet_NaN();
    }
    if (!renderer) {
        return -1;
    }

    // An overlay the pointer is nowhere near has nothing to find: its extent, grown by the
    // reach of a hover, is compared with the pointer in the image's pixels first.
    if (L.bounds[0] <= L.bounds[1]) {
        vtkNew<vtkCoordinate> reach;
        reach->SetCoordinateSystemToDisplay();
        const double T = catalogueHoverDisplayThresholdPx;
        double lo[2], hi[2];
        reach->SetValue(displayX - T, displayY - T, 0.0);
        const double *a = reach->GetComputedWorldValue(renderer);
        lo[0] = a[0]; lo[1] = a[1];
        reach->SetValue(displayX + T, displayY + T, 0.0);
        const double *b = reach->GetComputedWorldValue(renderer);
        hi[0] = b[0]; hi[1] = b[1];
        if (std::max(lo[0], hi[0]) < L.bounds[0] || std::min(lo[0], hi[0]) > L.bounds[1]
            || std::max(lo[1], hi[1]) < L.bounds[2] || std::min(lo[1], hi[1]) > L.bounds[3])
            return -1;
    }
    vtkNew<vtkCoordinate> coordinate;
    coordinate->SetCoordinateSystemToWorld();
    int nearestIndex = -1;
    double nearestDistance2 = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < L.pixels.size(); ++i) {
        // Sources of a band toggled off, or hidden by the user, are not pickable/hoverable.
        if (L.sourceHidden(i))
            continue;
        coordinate->SetValue(L.pixels[i][0], L.pixels[i][1], 0.0);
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

void vtkWindowImage::rebuildCatalogueHighlightOverlay(const CatalogueOverlayLayer &L, vtkPoints *points, vtkCellArray *cells, vtkPolyData *data,
                                                      int sourceIndex)
{
    if (!points || !cells || !data) {
        return;
    }
    points->Reset();
    cells->Reset();

    const auto addOutline = [&](int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= L.entries.size()
            || static_cast<std::size_t>(index) >= L.sourceFirstPolyline.size()
            || static_cast<std::size_t>(index) >= L.sourcePolylineCount.size()) {
            return;
        }
        // Do not highlight a source whose band is toggled off or that the user hid.
        if (L.sourceHidden(static_cast<std::size_t>(index)))
            return;
        const int first = L.sourceFirstPolyline[index];
        const int count = L.sourcePolylineCount[index];
        for (int polylineIndex = first; polylineIndex < first + count; ++polylineIndex) {
            if (polylineIndex < 0
                || static_cast<std::size_t>(polylineIndex) >= L.polylines.size()) {
                continue;
            }
            const auto &polyline = L.polylines[polylineIndex];
            if (polyline.size() < 2) {
                continue;
            }
            cells->InsertNextCell(static_cast<vtkIdType>(polyline.size()));
            for (const auto &point : polyline) {
                const vtkIdType id = points->InsertNextPoint(point[0], point[1], 0.0);
                cells->InsertCellPoint(id);
            }
        }
    };
    addOutline(sourceIndex);
    // The selection ring is also drawn on every source picked together (#950).
    if (data == L.selectionData.Get()) {
        for (const int index : L.marked)
            if (index != sourceIndex)
                addOutline(index);
    }

    data->SetPoints(points);
    data->SetLines(cells);
    data->Modified();
}

void vtkWindowImage::updateCatalogueInfoPanel()
{
    if (!this->catalogueInfoLabel) {
        return;
    }
    const CataloguePick selected = this->selectedCatalogueSource();
    if (!selected.layer) {
        this->catalogueInfoLabel->setText(u"Source: none"_s);
        this->catalogueInfoLabel->setToolTip(u"No source selected"_s);
        return;
    }

    QString summary = this->catalogueSourceSummary(*selected.layer, selected.index);
    // With several overlays on the image, which one the source is in.
    if (this->m_catalogueLayers.size() > 1)
        summary = selected.layer->name + u" | "_s + summary;
    this->catalogueInfoLabel->setText(summary);
    this->catalogueInfoLabel->setToolTip(summary);
}

vtkWindowImage::CataloguePick vtkWindowImage::selectedCatalogueSource() const
{
    // The active overlay first: it is the one the table shows.
    if (const CatalogueOverlayLayer *active = this->activeCatalogue();
        active && active->visible && active->selected >= 0)
        return { const_cast<CatalogueOverlayLayer *>(active), active->selected };
    for (const auto &layer : this->m_catalogueLayers)
        if (layer->visible && layer->selected >= 0)
            return { layer.get(), layer->selected };
    return {};
}

QString vtkWindowImage::catalogueSourceSummary(const CatalogueOverlayLayer &L, int sourceIndex) const
{
    if (sourceIndex < 0 || static_cast<std::size_t>(sourceIndex) >= L.entries.size()
        || static_cast<std::size_t>(sourceIndex) >= L.pixels.size()) {
        return QStringLiteral("Source: none");
    }

    const CatalogueOverlayEntry &entry = L.entries[sourceIndex];
    const auto &pixel = L.pixels[sourceIndex];
    QString summary = u"Source %1"_s.arg(sourceIndex + 1);
    if (!entry.label.trimmed().isEmpty()) {
        summary += u" [%1]"_s.arg(entry.label.trimmed());
    }
    summary += u" | %1 | %2 | x=%3 y=%4"_s.arg(catalogueShapeName(entry.shape),
                                               catalogueFrameName(entry.frame))
                       .arg(pixel[0], 0, 'f', 2)
                       .arg(pixel[1], 0, 'f', 2);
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

void vtkWindowImage::ensureCatalogueDock()
{
    if (this->catalogueDock) {
        return;
    }

    // BOTTOM dock, not the right column. A table wants width, and Qt gives every
    // dock in an area the same width: sharing the right column with the
    // Inspector meant collapsing the Inspector squeezed this to the rail width
    // (user report on the layout). The bottom area spans the window and is what
    // the 3-D catalogue viewer already does with its own table.
    this->catalogueDock = new QDockWidget(u"Catalogue"_s, this);
    this->catalogueDock->setObjectName(u"CatalogueDockImage"_s);
    // A TREE, because a VLKB source and its per-band detections are one thing
    // with parts: the band-merged row carries the arrow, the bands sit under it.
    // For a catalogue with no such relation the model stays flat and this looks
    // and behaves exactly like the table it replaces.
    // One tab per catalogue overlay (#889), above the one table: the table shows the
    // sources of the overlay whose tab is current.
    auto *container = new QWidget(this->catalogueDock);
    auto *containerLayout = new QVBoxLayout(container);
    containerLayout->setContentsMargins(0, 0, 0, 0);
    containerLayout->setSpacing(0);
    this->catalogueTabs = new QTabBar(container);
    this->catalogueTabs->setExpanding(false);
    this->catalogueTabs->setDrawBase(true);
    this->catalogueTabs->setTabsClosable(true);   // closing a tab removes that overlay
    this->catalogueTabs->setUsesScrollButtons(true);
    containerLayout->addWidget(this->catalogueTabs);
    this->catalogueTableView = new QTreeView(container);
    this->catalogueTableModel = new CatalogueTableModel(this->catalogueDock);
    this->catalogueTableView->setModel(this->catalogueTableModel);
    this->catalogueTableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    this->catalogueTableView->setSelectionMode(QAbstractItemView::ExtendedSelection);   // Cmd/Shift-click picks several (#950)
    this->catalogueTableView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    this->catalogueTableView->setSortingEnabled(false);
    this->catalogueTableView->setRootIsDecorated(true);
    this->catalogueTableView->setUniformRowHeights(true);
    this->catalogueTableView->setAllColumnsShowFocus(true);
    this->catalogueTableView->setExpandsOnDoubleClick(false);   // double-click zooms
    // The columns are as wide as their contents and the free width stays empty after
    // the last one: stretching it put the numbers of "Length (arcmin)" flush at the far
    // edge of the window (#889).
    this->catalogueTableView->header()->setStretchLastSection(false);
    containerLayout->addWidget(this->catalogueTableView, 1);
    this->catalogueDock->setWidget(container);
    this->addDockWidget(Qt::BottomDockWidgetArea, this->catalogueDock);
    this->catalogueDock->hide();   // shown when a catalogue loads

    QObject::connect(this->catalogueTabs, &QTabBar::currentChanged, this, [this](int tab) {
        const int id = this->catalogueTabs->tabData(tab).toInt();
        if (id > 0 && id != this->m_activeCatalogueId)
            this->setActiveCatalogue(id);
    });
    QObject::connect(this->catalogueTabs, &QTabBar::tabCloseRequested, this, [this](int tab) {
        const int id = this->catalogueTabs->tabData(tab).toInt();
        if (id > 0)
            this->removeCatalogueLayer(id);
    });
    QObject::connect(this, &vtkWindowImage::catalogueSourceSelectionChanged, this,
                     &vtkWindowImage::syncCatalogueTableSelection);
    QObject::connect(this->catalogueTableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
                     this, [this](const QModelIndex &current) {
        if (this->syncingCatalogueSelection) {
            return;
        }
        // Mark the origin so the sync below does not scroll the row out from
        // under the pointer that just clicked it.
        this->m_catalogueSelectionFromTable = true;
        this->setSelectedCatalogueSourceIndex(
                this->catalogueTableModel->entryIndexFor(current));
        this->m_catalogueSelectionFromTable = false;
    });
    // The rows picked together are the sources "Show only selected" and "Hide selected" act
    // on, and each has its ring on the image.
    QObject::connect(this->catalogueTableView->selectionModel(), &QItemSelectionModel::selectionChanged,
                     this, [this]() {
        if (this->syncingCatalogueSelection)
            return;
        CatalogueOverlayLayer *active = this->activeCatalogue();
        if (!active)
            return;
        // The table shows this overlay: no other overlay keeps rings of its own.
        this->clearMarkedCatalogueSources(active);
        active->marked = this->tableSelectedCatalogueEntries();
        // A Cmd-click that takes the current row out of the selection leaves no source selected,
        // and one that puts it back (no currentRowChanged for that) chooses it again.
        const int wanted = visivo::overlays::sourceForTableSelection(
                active->selected,
                this->catalogueTableModel->entryIndexFor(
                        this->catalogueTableView->selectionModel()->currentIndex()),
                active->marked);
        if (wanted != active->selected) {
            const QScopedValueRollback<bool> fromTable(this->m_catalogueSelectionFromTable, true);
            this->selectCatalogueSource(active, wanted);
        }
        this->rebuildCatalogueHighlightOverlay(*active, active->selectionPoints, active->selectionCells,
                                               active->selectionData, active->selected);
        active->selectionActor->SetVisibility(
                active->selected >= 0 || !active->marked.isEmpty() ? 1 : 0);
        this->syncChosenCatalogueRows();
        this->vtkRender();
    });
    QObject::connect(this->catalogueTableView, &QTableView::doubleClicked, this,
                     [this](const QModelIndex &index) {
        const int entry = this->catalogueTableModel->entryIndexFor(index);
        if (entry >= 0) {
            this->setSelectedCatalogueSourceIndex(entry);
            if (const CatalogueOverlayLayer *active = this->activeCatalogue())
                this->centerViewOnCatalogueSource(*active, entry);
        }
    });

    // Right-click a source to fit its SED. The action lives on the row rather
    // than in a menu because "which source" is the first thing a SED needs, and
    // a menu entry would have to guess it from the selection.
    this->catalogueTableView->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(this->catalogueTableView, &QWidget::customContextMenuRequested, this,
                     [this](const QPoint &pos) {
        if (!this->catalogueTableView || !this->catalogueTableModel)
            return;
        const QModelIndex index = this->catalogueTableView->indexAt(pos);
        const int entry = this->catalogueTableModel->entryIndexFor(index);
        CatalogueOverlayLayer *active = this->activeCatalogue();
        if (entry < 0 || !active)
            return;
        // A right-click on a row outside the selection picks that row alone, as in any list.
        QSet<int> chosen = this->tableSelectedCatalogueEntries();
        if (!chosen.contains(entry)) {
            this->catalogueTableView->selectionModel()->setCurrentIndex(
                    index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            chosen = { entry };
        }
        // Counted in sources: the bands of a VLKB source are one.
        const int picked = vo::distinctSources(active->entries, chosen);
        // A source row of a grouped catalogue stands for its bands too.
        chosen = this->catalogueTableModel->withChildren(chosen);
        QMenu menu(this->catalogueTableView);
        // Hide, do not delete: the sources stay in the table, greyed, and in the export.
        QAction *only = menu.addAction(u"Show only selected (%1)"_s.arg(picked));
        QAction *hide = menu.addAction(u"Hide selected (%1)"_s.arg(picked));
        QAction *all = menu.addAction(u"Show all sources"_s);
        all->setEnabled(active->hiddenCount() > 0);
        QAction *sed = nullptr;
        QAction *zoom = nullptr;
        if (picked == 1) {
            menu.addSeparator();
            sed = menu.addAction(u"Fit SED of this source…"_s);
            zoom = menu.addAction(u"Zoom to this source"_s);
            // A hidden source is not on the image: nowhere to zoom to.
            zoom->setEnabled(!active->sourceHidden(static_cast<std::size_t>(entry)));
        }
        const int overlayId = active->id;
        // What the menu acts on is kept as it was when it opened: a cross-match that finishes
        // meanwhile replaces the overlay under the same id, and the indices are of the old one.
        const std::vector<CatalogueOverlayEntry> entriesAtOpen = active->entries;
        QAction *chosenAction = menu.exec(this->catalogueTableView->viewport()->mapToGlobal(pos));
        if (!chosenAction)
            return;
        // The overlay may have been replaced while the menu was open: the sources it was about
        // are found again in the new one (the same indices when nothing changed).
        CatalogueOverlayLayer *layer = this->catalogueLayerById(overlayId);
        if (!layer)
            return;
        chosen = vo::carryHiddenEntries(entriesAtOpen, chosen, layer->entries);
        // None of them is in the replacement: showing only "nothing" would hide every source.
        if (chosen.isEmpty() && (chosenAction == only || chosenAction == hide))
            return;
        const QSet<int> clicked = vo::carryHiddenEntries(entriesAtOpen, { entry }, layer->entries);
        const int entryNow = clicked.isEmpty() ? -1 : *clicked.cbegin();
        if (chosenAction == only) {
            this->showOnlyCatalogueSources(*layer, chosen);
        } else if (chosenAction == hide) {
            this->hideCatalogueSources(*layer, chosen);
        } else if (chosenAction == all) {
            this->showAllCatalogueSources(*layer);
        } else if (entryNow < 0) {
            return;   // the source is no longer in the catalogue
        } else if (chosenAction == sed) {
            this->showCatalogueSourceSed(entryNow);
        } else if (chosenAction == zoom) {
            this->setSelectedCatalogueSourceIndex(entryNow);
            this->centerViewOnCatalogueSource(*layer, entryNow);
        }
    });
    this->refreshCatalogueTable();
}

void vtkWindowImage::detachCatalogueTable()
{
    if (!this->catalogueTableModel)
        return;
    QScopedValueRollback<bool> resetting(this->syncingCatalogueSelection, true);
    this->catalogueTableModel->setEntries(nullptr);
    this->catalogueTableModel->setHiddenEntries(nullptr);
}

void vtkWindowImage::refreshCatalogueTabs()
{
    if (!this->catalogueTabs)
        return;
    const QSignalBlocker blocker(this->catalogueTabs);
    const int wanted = static_cast<int>(this->m_catalogueLayers.size());
    while (this->catalogueTabs->count() > wanted)
        this->catalogueTabs->removeTab(this->catalogueTabs->count() - 1);
    int current = -1;
    for (int i = 0; i < wanted; ++i) {
        const CatalogueOverlayLayer &layer = *this->m_catalogueLayers[static_cast<std::size_t>(i)];
        const QString title = layer.hiddenSources() > 0
                ? u"%1 (%2 of %3)"_s.arg(layer.name).arg(layer.sourceTotal() - layer.hiddenSources())
                          .arg(layer.sourceTotal())
                : u"%1 (%2)"_s.arg(layer.name).arg(layer.sourceTotal());
        if (i >= this->catalogueTabs->count())
            this->catalogueTabs->addTab(title);
        else
            this->catalogueTabs->setTabText(i, title);
        this->catalogueTabs->setTabData(i, layer.id);
        this->catalogueTabs->setTabToolTip(i, layer.summary);
        if (layer.id == this->m_activeCatalogueId)
            current = i;
    }
    if (current >= 0)
        this->catalogueTabs->setCurrentIndex(current);
    // One overlay needs no tab strip: the dock's title and the table say what it is.
    this->catalogueTabs->setVisible(wanted > 1);
}

void vtkWindowImage::refreshCatalogueTable()
{
    if (!this->catalogueTableModel) {
        return;
    }
    const CatalogueOverlayLayer *active = this->activeCatalogue();
    {
        // Resetting the model empties the view's current row, which is not the user
        // choosing no source: the selection of the overlay stays.
        QScopedValueRollback<bool> resetting(this->syncingCatalogueSelection, true);
        this->catalogueTableModel->setFrameLabel(active ? active->frameLabel : QString());
        this->catalogueTableModel->setExtraFields(active ? active->extraFields : QStringList());
        this->catalogueTableModel->setEntries(active ? &active->entries : nullptr);
        this->catalogueTableModel->setHiddenEntries(active ? &active->hiddenEntries : nullptr);
    }
    // Shown by a load (applyCatalogueOverlayResult), hidden when nothing is left; a switch
    // between overlays leaves it as the user has it.
    if (this->catalogueDock && (!active || active->entries.empty()))
        this->catalogueDock->hide();
    if (this->catalogueTableView) {
        // No expander column for a catalogue without children: a plain CSV or
        // ds9 file must look exactly like the flat table it always was.
        const bool grouped = this->catalogueTableModel->isGrouped();
        this->catalogueTableView->setRootIsDecorated(grouped);
        this->catalogueTableView->setIndentation(grouped ? 16 : 0);
        for (int c = 0; c < this->catalogueTableModel->columnCount(); ++c)
            this->catalogueTableView->resizeColumnToContents(c);
    }
    this->syncCatalogueTableSelection(active ? active->selected : -1);
}

void vtkWindowImage::setSelectedCatalogueSourceIndex(int index)
{
    this->selectCatalogueSource(this->activeCatalogue(), index);
}

void vtkWindowImage::selectCatalogueSource(CatalogueOverlayLayer *layer, int index)
{
    if (layer && (index < 0 || static_cast<std::size_t>(index) >= layer->entries.size()))
        index = -1;
    // One source is selected at a time, in whichever overlay it is.
    for (const auto &other : this->m_catalogueLayers) {
        if (other.get() == layer || other->selected < 0)
            continue;
        other->selected = -1;
        this->rebuildCatalogueHighlightOverlay(*other, other->selectionPoints, other->selectionCells,
                                               other->selectionData, -1);
    }
    // The table shows the overlay the source is in.
    if (layer && layer != this->activeCatalogue())
        this->setActiveCatalogue(layer->id);
    if (!layer) {
        this->updateCatalogueInfoPanel();
        this->updateCatalogueOverlayLabels();
        if (ui && ui->vtk && ui->vtk->renderWindow())
            ui->vtk->renderWindow()->Render();
        emit this->catalogueSourceSelectionChanged(-1);
        return;
    }
    if (layer->selected == index) {
        this->updateCatalogueInfoPanel();
        emit this->catalogueSourceSelectionChanged(index);
        return;
    }

    layer->selected = index;
    this->rebuildCatalogueHighlightOverlay(*layer, layer->selectionPoints, layer->selectionCells,
                                           layer->selectionData, layer->selected);
    this->updateCatalogueInfoPanel();
    this->updateCatalogueOverlayLabels();
    if (ui && ui->vtk && ui->vtk->renderWindow()) {
        ui->vtk->renderWindow()->Render();
    }
    emit this->catalogueSourceSelectionChanged(index);
}

void vtkWindowImage::showCatalogueSourceSed(int entryIndex)
{
    const CatalogueOverlayLayer *active = this->activeCatalogue();
    if (!active || entryIndex < 0 || static_cast<std::size_t>(entryIndex) >= active->entries.size()) {
        return;
    }

    // A band-merged source is several overlay rows; a flat catalogue's source
    // is one row with several flux columns. SedBuilder knows both shapes.
    const std::vector<int> group =
            visivo::SedBuilder::sourceGroupIndices(active->entries, entryIndex);
    const visivo::SedBuildResult sed =
            visivo::SedBuilder::buildSed(active->entries, group);
    if (!sed.valid) {
        QMessageBox::information(this, u"SED"_s, sed.errorMessage);
        return;
    }

    // The SED of a source is one tab of the Results row: asking again for the source shows it
    // (or brings it back from where its Session Data box put it) instead of a second copy.
    const QString key = visivo::resultrow::productTabKey(u"sed"_s,
                                                         visivo::SedBuilder::contentKey(sed));
    if (m_plotRow && (m_plotRow->plotForKey(key) || m_plotRow->isParked(key))) {
        if (QWidget *open = m_plotRow->plotForKey(key))
            m_plotRow->raisePlot(open);
        else
            m_plotRow->restoreKey(key);
        return;
    }
    this->openSedTab(sed);
}

void vtkWindowImage::openSedTab(const visivo::SedBuildResult &sed)
{
    const QString key = visivo::resultrow::productTabKey(u"sed"_s,
                                                         visivo::SedBuilder::contentKey(sed));
    auto *window = new SedWindow(sed, this->remoteBackendUrl, this->remoteBackendToken, this);
    // The SED's fits are products of THIS viewer's dataset: the window does not
    // know the dataset key, the window scope or the backend session, and should
    // not have to.
    QPointer<vtkWindowImage> self(this);
    QObject::connect(window, &SedWindow::fitProduced, this,
                     [self, key, sed](
                             const QString &productLabel, const QVariantMap &params) {
        if (!self)
            return;
        const QString fitId = self->scopedProductId(
                u"sedfit:%1:%2"_s.arg(sed.sourceLabel, params.value(u"model"_s).toString()));
        // The rows of the source's fits share the tab: it is the SED with its fits, so its X
        // puts it away (the rows bring it back) and Remove of the last row deletes it. A tab
        // that was deleted anyway is built again from the photometry (without the fit curves).
        self->m_resultTabs.bind(fitId, key, [self, sed]() {
            if (self)
                self->openSedTab(sed);
        });
        self->registerAnalysisProduct(u"sedfit"_s, productLabel, params, fitId);
    });
    // Its X puts it away from the start (the photometry and any fits stay): showing the source
    // again, or a fit's row, brings it back. Removing the last fit row, or closing this window,
    // deletes it.
    window->setProperty(ResultPlotRow::kParkOnCloseProperty, true);
    this->addResultPlot(window, u"SED: %1"_s.arg(sed.sourceLabel), key);
}

void vtkWindowImage::exportCatalogueOverlay()
{
    // The overlay of the active tab: one file per catalogue, which is what a table is.
    const CatalogueOverlayLayer *chosen = this->activeCatalogue();
    if (!chosen || chosen->entries.empty()) {
        statusBar()->showMessage(u"No catalogue overlay to export."_s, 4000);
        return;
    }
    // Only the id outlives the dialog: a query of the same catalogue that
    // finishes while it is open replaces the overlay (same id, new object), and
    // a removal deletes it. It is looked up again once the dialog closes.
    const int overlayId = chosen->id;
    const QString overlayName = chosen->name;
    // With sources hidden (#950), by the user or by a band switched off, the file may be the
    // ones on the image (what the figure draws) or the whole catalogue.
    bool shownOnly = false;
    QSet<int> shownNow;
    for (int i = 0; i < chosen->sourceCount(); ++i)
        if (!chosen->sourceHidden(static_cast<std::size_t>(i)))
            shownNow.insert(i);
    if (static_cast<int>(shownNow.size()) < chosen->sourceCount()) {
        QMessageBox ask(QMessageBox::Question, u"Export Catalogue"_s,
                        u"Some sources of this catalogue are hidden. Which ones should the file hold?"_s,
                        QMessageBox::NoButton, this);
        QPushButton *shownButton = ask.addButton(
                u"Shown sources only (%1)"_s.arg(vo::distinctSources(chosen->entries, shownNow)),
                QMessageBox::AcceptRole);
        QPushButton *allButton = ask.addButton(u"All sources (%1)"_s.arg(chosen->sourceTotal()),
                                               QMessageBox::AcceptRole);
        ask.addButton(QMessageBox::Cancel);
        ask.exec();
        if (ask.clickedButton() == shownButton)
            shownOnly = true;
        else if (ask.clickedButton() != allButton)
            return;
    }
    const QString path = visivo::runFileSheet(this, visivo::FileSheetKind::SaveFile,
            u"Export Catalogue"_s,
            QFileInfo(this->filepath).completeBaseName() + u"_"_s
                    + QString(overlayName).replace(QRegularExpression(u"[^A-Za-z0-9_.-]+"_s), u"_"_s)
                    + u"_catalogue.csv"_s,
            u"CSV (*.csv);;All files (*)"_s);
    if (path.isEmpty())
        return;
    const CatalogueOverlayLayer *activeLayer = this->catalogueLayerById(overlayId);
    if (!activeLayer || activeLayer->entries.empty()) {
        statusBar()->showMessage(u"The catalogue overlay was removed: nothing exported."_s, 4000);
        return;
    }

    // Written to a temporary and renamed into place: a failure halfway (a full
    // disk) must not leave a truncated catalogue where a good one was, and must
    // not be announced as a successful export.
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, u"Export Catalogue"_s,
                             u"Could not write %1: %2"_s.arg(path, f.errorString()));
        return;
    }
    QTextStream out(&f);
    // Quote on CR/LF too, not only commas and quotes: a value with a newline was
    // written as two records, which silently corrupts the file downstream. Used
    // for headers as well - a field name can carry anything a catalogue had.
    const auto csv = [](QString v) {
        const bool needsQuotes = v.contains(u',') || v.contains(u'"') || v.contains(u'\n')
                || v.contains(u'\r');
        v.replace(u'"', u"\"\""_s);
        return needsQuotes ? u"\""_s + v + u"\""_s : v;
    };

    // The frame is in the HEADER, not implied: these columns are Galactic for a
    // VLKB overlay and equatorial for a loaded catalogue, and a file that does
    // not say which is a file nobody can use later.
    const QString frame = activeLayer->frameLabel.isEmpty()
            ? u"unknown"_s : activeLayer->frameLabel;
    const bool galactic = frame.compare(u"Galactic"_s, Qt::CaseInsensitive) == 0;
    out << u"# catalogue exported from VisIVO Visual Analytics\n"_s
        << u"# dataset: "_s << this->filepath << u"\n"_s
        << u"# overlay: "_s << activeLayer->summary << u"\n"_s
        << u"# sky frame: "_s << frame << u"\n"_s;
    // A point catalogue (a cross-match) has no radii, angle or outline to write: the columns
    // are left out, as the table leaves out Size and Angle.
    QSet<int> notExported;
    if (shownOnly) {
        for (int i = 0; i < activeLayer->sourceCount(); ++i)
            if (activeLayer->sourceHidden(static_cast<std::size_t>(i)))
                notExported.insert(i);
    }
    const bool geometry = vo::exportHasGeometry(activeLayer->entries, notExported);
    out << (galactic ? u"name,type,band,glon_deg,glat_deg,"_s : u"name,type,band,ra_deg,dec_deg,"_s)
        << u"x_pix,y_pix"_s;
    if (geometry)
        out << u",radius_x_pix,radius_y_pix,angle_deg_or_vertices"_s;
    for (const QString &field : activeLayer->extraFields)
        out << u',' << csv(field);
    out << u'\n';

    int n = 0;
    for (std::size_t i = 0; i < activeLayer->entries.size(); ++i) {
        if (shownOnly && activeLayer->sourceHidden(i))
            continue;
        const CatalogueOverlayEntry &e = activeLayer->entries[i];
        const QString name = activeLayer->labelTexts.value(static_cast<qsizetype>(i)).trimmed();
        out << csv(name.isEmpty() ? u"source %1"_s.arg(i + 1) : name) << u','
            << (e.shape == CatalogueOverlayEntry::Shape::Ellipse    ? u"ellipse"_s
                : e.shape == CatalogueOverlayEntry::Shape::Polyline ? u"polyline"_s
                                                                   : u"marker"_s)
            << u',' << csv(e.band) << u',';
        if (e.frame == CatalogueOverlayEntry::Frame::Sky || e.hasSkyPosition)
            out << QString::number(e.raDeg, 'f', 6) << u',' << QString::number(e.decDeg, 'f', 6);
        else
            out << u","_s;
        out << u',' << QString::number(e.pixelX, 'f', 3)
            << u',' << QString::number(e.pixelY, 'f', 3);
        // Radii/angle whenever the source HAS them - a VLKB ellipse is drawn as a
        // sampled polyline but is still an ellipse - and the vertex count for a
        // genuine outline, so a filament is not exported as a bare centroid.
        if (geometry) {
            if (e.radiusX > 0.0 || e.radiusY > 0.0)
                out << u',' << QString::number(e.radiusX, 'f', 3) << u','
                    << QString::number(e.radiusY, 'f', 3) << u','
                    << QString::number(e.angleDeg, 'f', 2);
            else if (e.shape == CatalogueOverlayEntry::Shape::Polyline)
                out << u",,,"_s << QString::number(static_cast<int>(e.polyline.size()));
            else
                out << u",,,"_s;
        }
        // …and the catalogue's own fields, in the same order as the header.
        for (const QString &field : activeLayer->extraFields) {
            QString value;
            for (const auto &kv : e.extra) {
                if (kv.first == field) { value = kv.second; break; }
            }
            out << u',' << csv(value);
        }
        out << u'\n';
        ++n;
    }
    out.flush();
    if (out.status() != QTextStream::Ok || !f.commit()) {
        QMessageBox::warning(this, u"Export Catalogue"_s,
                             u"The catalogue could not be written completely to %1: %2"_s
                                     .arg(path, f.errorString()));
        return;
    }
    statusBar()->showMessage(u"Exported %1 catalogue entries to %2"_s.arg(n).arg(
                                     QFileInfo(path).fileName()),
                             5000);
}

void vtkWindowImage::zoomToCatalogueSourceUnderCursor()
{
    if (!this->hasCatalogueOverlays() || this->regionMode != RegionMode::None)
        return;
    auto *iren = ui && ui->vtk && ui->vtk->renderWindow()
            ? ui->vtk->renderWindow()->GetInteractor() : nullptr;
    const int *pos = iren ? iren->GetEventPosition() : nullptr;
    if (!pos)
        return;
    // Pick under the cursor exactly as a single click does, then act only if it
    // actually landed on a source: a double-click on empty sky must not fling
    // the camera somewhere.
    // Clear first: with the overlay hidden the pick returns without touching the
    // selection, and a double-click on empty sky would zoom to whatever was
    // selected before - looking like a pick that never happened.
    const CataloguePick before = this->selectedCatalogueSource();
    this->selectCatalogueSource(nullptr, -1);
    this->refreshCatalogueOverlayInteraction(pos[0], pos[1], true);
    const CataloguePick now = this->selectedCatalogueSource();
    if (!now.layer) {
        this->selectCatalogueSource(before.layer, before.index);   // nothing hit: leave it as it was
        return;
    }
    this->centerViewOnCatalogueSource(*now.layer, now.index);
    const QString name = now.layer->labelTexts.value(now.index).trimmed();
    this->statusBar()->showMessage(
            name.isEmpty() ? u"Zoomed to the selected source."_s
                           : u"Zoomed to %1"_s.arg(name),
            4000);
}

void vtkWindowImage::centerViewOnCatalogueSource(const CatalogueOverlayLayer &L, int index,
                                                 double zoomFactor)
{
    if (index < 0 || static_cast<std::size_t>(index) >= L.pixels.size()
        || L.sourceHidden(static_cast<std::size_t>(index))) {
        return;
    }
    auto *renderer = ui && ui->vtk && ui->vtk->renderWindow()
            ? ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer()
            : nullptr;
    auto *camera = renderer ? renderer->GetActiveCamera() : nullptr;
    if (!renderer || !camera) {
        return;
    }

    const auto &pixel = L.pixels[index];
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
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::selectMarkedCatalogueRows()
{
    const CatalogueOverlayLayer *active = this->activeCatalogue();
    if (!active || !this->catalogueTableView || !this->catalogueTableModel)
        return;
    for (const int entry : active->marked) {
        const QModelIndex row = this->catalogueTableModel->indexForEntry(entry);
        if (!row.isValid())
            continue;
        if (row.parent().isValid())
            this->catalogueTableView->expand(row.parent());
        this->catalogueTableView->selectionModel()->select(
                row, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
}

void vtkWindowImage::syncChosenCatalogueRows()
{
    if (!this->catalogueTableModel)
        return;
    // Exactly the sources ringed on the image: the one chosen and the ones picked together.
    const CatalogueOverlayLayer *active = this->activeCatalogue();
    this->catalogueTableModel->setChosenEntries(
            active ? visivo::overlays::tintedSources(active->marked, active->selected) : QSet<int>{});
}

void vtkWindowImage::syncCatalogueTableSelection(int index)
{
    if (!this->catalogueTableView || !this->catalogueTableView->selectionModel()
        || !this->catalogueTableModel) {
        return;
    }

    // The chosen rows are tinted whoever chose them (image, table, Cmd-click, clear), as in the
    // cube window: this runs for every change of the choice and on every table refresh.
    this->syncChosenCatalogueRows();
    // A click in the table is already what the table shows: redoing it as a single selection
    // would drop the rows picked together with Cmd or Shift.
    if (this->m_catalogueSelectionFromTable)
        return;
    this->syncingCatalogueSelection = true;
    if (index < 0 || !this->catalogueTableModel->indexForEntry(index).isValid()) {
        this->catalogueTableView->clearSelection();
        this->selectMarkedCatalogueRows();
    } else {
        const QModelIndex modelIndex = this->catalogueTableModel->indexForEntry(index);
        if (!modelIndex.isValid()) {
            this->syncingCatalogueSelection = false;
            return;
        }
        // Open the parent, or selecting a band would highlight a row inside a
        // collapsed group and look like nothing happened.
        if (modelIndex.parent().isValid())
            this->catalogueTableView->expand(modelIndex.parent());
        this->catalogueTableView->selectionModel()->setCurrentIndex(
                modelIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        this->selectMarkedCatalogueRows();
        // A selection from the image scrolls only if the row is not already in view -
        // EnsureVisible, not PositionAtCenter, so the table stops jumping. (One from the
        // table never gets here: see above.)
        const QRect rowRect = this->catalogueTableView->visualRect(modelIndex);
        const QRect viewport = this->catalogueTableView->viewport()->rect();
        if (!rowRect.isValid() || !viewport.contains(rowRect.center()))
            this->catalogueTableView->scrollTo(modelIndex, QAbstractItemView::EnsureVisible);
    }
    this->syncingCatalogueSelection = false;
}

bool vtkWindowImage::catalogueWorldToPixel(double raDeg, double decDeg, std::array<double, 2> &pixel) const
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
    if (std::abs(this->remoteDatasetCdelt[0]) <= std::numeric_limits<double>::epsilon()
        || std::abs(this->remoteDatasetCdelt[1]) <= std::numeric_limits<double>::epsilon()) {
        return false;
    }
    // Projection-aware: gnomonic for TAN images, linear for CAR (Hi-GAL cutouts)
    // and other linear WCS — so the overlay lands on the data on both.
    nativeWorldToPixel(this->remoteDatasetCtype[0], nativeX, nativeY,
                       this->remoteDatasetCrpix, this->remoteDatasetCrval,
                       this->remoteDatasetCdelt, pixel[0], pixel[1]);
    return std::isfinite(pixel[0]) && std::isfinite(pixel[1]);
}

// ── VLKB catalogue overlays (compact sources / filaments over the footprint) ──
namespace {

// Blocking HTTP GET on a worker thread (spins a local event loop).
QByteArray vlkbGet(const QString &url, QString &err)
{
    QNetworkAccessManager nam;
    QEventLoop loop;
    QNetworkRequest req{ QUrl(url) };
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);   // don't leave the worker (and the buttons) stuck
    QNetworkReply *reply = nam.get(req);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    QByteArray body;
    if (reply->error() != QNetworkReply::NoError)
        err = reply->errorString();
    else
        body = reply->readAll();
    reply->deleteLater();
    return body;
}

// The band-merged column suffix in compactsources.sed_view_final (glonft/glatft,
// fwhmaft/fwhmbft/paft). This is the reference "band-merged" source shown by default.
const QString kVlkbMergedBand = u"ft"_s;

// Every band whose ellipse (fwhma{b},fwhmb{b},pa{b}) exists in sed_view_final,
// ordered merged-first then by ascending wavelength (µm). One query fetches them
// all; the band panel only exposes bands that actually returned a detection, and
// each band can be toggled on/off. Verified against TAP_SCHEMA.columns.
const QStringList kVlkbBands = {
    u"ft"_s,                                             // band-merged (default)
    u"21"_s, u"22"_s, u"24"_s,                           // MSX 21, WISE 22, MIPSGAL 24
    u"70"_s, u"160"_s, u"250"_s, u"350"_s, u"500"_s,     // Herschel Hi-GAL
    u"870"_s, u"1100"_s,                                 // ATLASGAL 870, BGPS 1.1mm
};

/// The colours the user chose for the bands over the defaults, as saved by an earlier
/// session or this one (#887).
visivo::vlkb::BandColours loadVlkbBandColours()
{
    QSettings settings;
    return visivo::vlkb::BandColours::load(settings);
}

QColor vlkbBandQColor(const visivo::vlkb::BandColours &colours, const QString &band)
{
    const visivo::vlkb::Rgb c = colours.colour(band);
    return QColor::fromRgbF(c[0], c[1], c[2]);
}

// Human-readable label for a band tag, used on the toggle panel checkboxes.
QString vlkbBandLabel(const QString &band)
{
    if (band == u"ft"_s) return u"Band-merged"_s;
    return u"Band %1 µm"_s.arg(band);
}

// Read the configured VLKB base URL straight from the Settings.ini key, WITHOUT
// constructing a Settings object (whose ctor probes python3 synchronously).
QString vlkbBaseUrl()
{
    const QString ini = QDir(QDir::home().absoluteFilePath(qApp->applicationName()))
                                .absoluteFilePath(u"Settings.ini"_s);
    const QString url = QSettings(ini, QSettings::IniFormat)
                                .value(u"VLKB/url"_s).toString().trimmed();
    return url.isEmpty() ? u"https://vlkb.ia2.inaf.it"_s : url;
}

QString vlkbTapUrl(const QString &base, const QString &adql)
{
    QUrl url(base + QStringLiteral("/tap/sync"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("REQUEST"), QStringLiteral("doQuery"));
    q.addQueryItem(QStringLiteral("LANG"), QStringLiteral("ADQL"));
    q.addQueryItem(QStringLiteral("FORMAT"), QStringLiteral("csv"));
    q.addQueryItem(QStringLiteral("QUERY"), adql);
    url.setQuery(q);
    return url.toString(QUrl::FullyEncoded);
}

// Worker: compact sources for EVERY band in one query. The ADQL selects
// glonft,glatft (band-merged position, used as fallback) then, per band in `bands`
// order, (glon{b},glat{b},fwhma{b},fwhmb{b},pa{b}). Each row yields one ellipse per
// band it was detected in (fwhm>0), positioned at that band's OWN centroid (the
// legacy client used per-band positions — the merged centroid can sit a couple of
// pixels off the actual per-band peak, and one merged source can group several
// distinct per-band detections). Dedup is therefore on band + per-band position.
VlkbCatalogueRaw fetchVlkbSources(const QString &base, const QString &adql,
                                  const QStringList &bands)
{
    VlkbCatalogueRaw out;
    out.sourceLabel = QStringLiteral("VLKB compact sources");
    QString err;
    const QByteArray csv = vlkbGet(vlkbTapUrl(base, adql), err);
    if (!err.isEmpty()) { out.error = err; return out; }
    const QList<QByteArray> lines = csv.split('\n');
    if (lines.isEmpty()) { out.error = QStringLiteral("Empty VLKB response."); return out; }
    const int nb = bands.size();

    // Parse by NAME, from the response's own header, not by position: the SELECT
    // is now built from the view's real column list, so positions are whatever
    // the service returns - and the columns we do not interpret become fields of
    // the source rather than being skipped.
    // The response header obeys the same quoting rules as its rows.
    int headerEnd = 0;
    QString headerRecord = QString::fromUtf8(lines[0]);
    while (CatalogueOverlayUtils::csvRecordIsIncomplete(headerRecord)
           && headerEnd + 1 < lines.size())
        headerRecord += u'\n' + QString::fromUtf8(lines[++headerEnd]);
    if (CatalogueOverlayUtils::csvRecordIsIncomplete(headerRecord)) {
        out.error = QStringLiteral("The VLKB response header ends inside a quoted field.");
        return out;
    }
    const QStringList header =
            CatalogueOverlayUtils::splitSimpleCsvLine(headerRecord.trimmed());
    QHash<QString, int> col;
    for (int i = 0; i < header.size(); ++i)
        col.insert(header[i].trimmed().toLower(), i);
    const auto idx = [&col](const QString &name) { return col.value(name.toLower(), -1); };
    const auto num = [](const QStringList &c, int i, bool *ok) {
        if (i < 0 || i >= c.size()) { *ok = false; return 0.0; }
        return c[i].trimmed().toDouble(ok);
    };
    // Which band does a column belong to? Longest suffix wins, so fint1100 is
    // not read as band "00".
    QStringList bandsByLength = bands;
    std::sort(bandsByLength.begin(), bandsByLength.end(),
              [](const QString &a, const QString &b) { return a.size() > b.size(); });
    // A suffix alone does not make a column band-specific: `shift` ends with the
    // band tag "ft" and `quality2024` with "24". What DOES distinguish them is
    // that a real per-band column has siblings - fint70, fint160, fint250 … - so
    // a stem is only treated as banded when the header carries it for at least
    // two bands. Everything else describes the source and belongs to every band.
    QSet<QString> bandedStems;
    {
        QHash<QString, int> stemCount;
        for (const QString &name : header) {
            const QString n = name.trimmed();
            for (const QString &b : bandsByLength) {
                if (n.size() > b.size() && n.endsWith(b, Qt::CaseInsensitive)) {
                    stemCount[n.left(n.size() - b.size()).toLower()] += 1;
                    break;
                }
            }
        }
        for (auto it = stemCount.cbegin(); it != stemCount.cend(); ++it) {
            if (it.value() >= 2)
                bandedStems.insert(it.key());
        }
    }
    const auto bandOfColumn = [&bandsByLength, &bandedStems](const QString &name) {
        for (const QString &b : bandsByLength) {
            if (name.size() > b.size() && name.endsWith(b, Qt::CaseInsensitive)
                && bandedStems.contains(name.left(name.size() - b.size()).toLower()))
                return b;
        }
        return QString();
    };
    static const QStringList kGeometryStems = { u"glon"_s, u"glat"_s, u"fwhma"_s, u"fwhmb"_s,
                                                u"pa"_s };
    const auto isGeometry = [&bandOfColumn](const QString &name) {
        const QString band = bandOfColumn(name);
        const QString stem = band.isEmpty() ? name : name.left(name.size() - band.size());
        return kGeometryStems.contains(stem, Qt::CaseInsensitive);
    };

    const int iGlonFt = idx(u"glonft"_s), iGlatFt = idx(u"glatft"_s);
    // Dedupe the SED view's repeated rows by band + position, remembering every
    // row a detection was seen on: a row is one branch of the band-merged tree,
    // and the SED draws its links from them.
    QHash<QString, std::size_t> seen;
    for (int i = headerEnd + 1; i < lines.size(); ++i) {   // after the header record
        QString line = QString::fromUtf8(lines[i]);
        // Same rule as the file parser: a text column returned by SELECT * can
        // contain a newline inside quotes, and that is still one record.
        while (CatalogueOverlayUtils::csvRecordIsIncomplete(line) && i + 1 < lines.size())
            line += u'\n' + QString::fromUtf8(lines[++i]);
        if (CatalogueOverlayUtils::csvRecordIsIncomplete(line)) {
            // Truncated response: stop rather than read fields out of a fragment.
            qWarning().noquote()
                    << QStringLiteral("[vlkb] response ends inside a quoted field; "
                                      "the last record was dropped");
            break;
        }
        line = line.trimmed();
        if (line.isEmpty()) continue;
        const QStringList c = CatalogueOverlayUtils::splitSimpleCsvLine(line);
        if (c.size() < 2) continue;
        bool okXft = false, okYft = false;
        const double glonft = num(c, iGlonFt, &okXft), glatft = num(c, iGlatFt, &okYft);
        for (int b = 0; b < nb; ++b) {
            const QString suffix = bands[b];
            bool gx = false, gy = false, a = false, bb = false, p = false;
            double glon = num(c, idx(u"glon"_s + suffix), &gx);
            double glat = num(c, idx(u"glat"_s + suffix), &gy);
            const double fa = num(c, idx(u"fwhma"_s + suffix), &a);
            const double fb = num(c, idx(u"fwhmb"_s + suffix), &bb);
            const double pa = num(c, idx(u"pa"_s + suffix), &p);
            if (!a || !bb || !p || fa <= 0.0 || fb <= 0.0) continue;   // not in this band
            // Fall back to the band-merged centroid if this band lacks its own.
            if (!gx || !gy || glon <= -9990.0 || glat <= -9990.0) {
                if (!okXft || !okYft) continue;
                glon = glonft; glat = glatft;
            }
            // Identity of the SOURCE this detection belongs to: the band-merged
            // designation, or idcss when the view publishes no designation.
            const int iDesignation = idx(u"designationft"_s);
            const QString published = (iDesignation >= 0 && iDesignation < c.size())
                    ? c[iDesignation].trimmed()
                    : QString();
            const int iIdcss = idx(u"idcss"_s);
            QString group = published;
            if (group.isEmpty() && iIdcss >= 0 && iIdcss < c.size())
                group = c[iIdcss].trimmed();

            // The group is part of the identity: the SED view can hand the same
            // per-band detection to two different band-merged sources, and a key
            // of band+position alone gave it to whichever row came first - the
            // other source silently lost that band from its tree.
            const QString key = QStringLiteral("%1_%2_%3_%4").arg(bands[b])
                    .arg(glon, 0, 'f', 5).arg(glat, 0, 'f', 5).arg(group);
            const int row = i;
            if (const auto found = seen.constFind(key); found != seen.cend()) {
                out.ellipses[*found].rows.push_back(row);
                continue;
            }
            seen.insert(key, out.ellipses.size());
            // A NAME, not "Source 64": the published designation when there is
            // one, otherwise the standard Galactic designation written from the
            // position (G039.884-0.163), plus the band, since one physical source
            // yields one ellipse per band. This is also what makes "Show
            // Catalogue Labels" draw anything - it only draws non-empty labels.
            const QString designation = !published.isEmpty()
                    ? QStringLiteral("%1 (%2)").arg(published, vlkbBandLabel(bands[b]))
                    : QStringLiteral("G%1%2%3 (%4)")
                            .arg(glon, 7, 'f', 3, QLatin1Char('0'))
                            .arg(glat < 0 ? QLatin1Char('-') : QLatin1Char('+'))
                            .arg(std::abs(glat), 6, 'f', 3, QLatin1Char('0'))
                            .arg(vlkbBandLabel(bands[b]));
            // Everything else this row carries: the columns of THIS band, plus
            // the ones that belong to no band (they describe the source).
            QList<QPair<QString, QString>> fields;
            for (int k = 0; k < header.size() && k < c.size(); ++k) {
                const QString name = header[k].trimmed();
                if (name.isEmpty() || isGeometry(name))
                    continue;
                const QString owner = bandOfColumn(name);
                if (!owner.isEmpty() && owner != suffix)
                    continue;   // another band's column
                const QString value = c[k].trimmed();
                if (value.isEmpty() || value == u"-9999"_s || value == u"-9999.0"_s)
                    continue;
                fields.append({ name, value });
            }
            out.ellipses.push_back({ glon, glat, fa, fb, pa, bands[b], designation, fields,
                                     group, { row } });
        }
    }
    out.valid = true;
    return out;
}

// Worker: filament outlines. Each row is "idfil,\"glon1_..._,glat1_..._\"".
/// Contour catalogues — filaments and bubbles — which differ only in the table
/// they come from and in whether the contour closes on itself.
VlkbCatalogueRaw fetchVlkbContours(const QString &base, const QString &adql,
                                   const QString &noun, bool closed)
{
    VlkbCatalogueRaw out;
    out.sourceLabel = QStringLiteral("VLKB ") + noun;
    QString err;
    const QByteArray csv = vlkbGet(vlkbTapUrl(base, adql), err);
    if (!err.isEmpty()) { out.error = err; return out; }
    const QString all = QString::fromUtf8(csv);
    const QStringList rows = all.split(u'\n');
    for (int i = 1; i < rows.size(); ++i) {          // skip header
        const QString row = rows[i];
        const int firstComma = row.indexOf(u',');
        if (firstComma < 0) continue;
        const QString id = row.left(firstComma).trimmed();
        QString contour = row.mid(firstComma + 1).trimmed();
        if (contour.startsWith(u'"')) contour = contour.mid(1);
        if (contour.endsWith(u'"')) contour.chop(1);
        // contour = "glonlist , glatlist" with each list underscore-separated.
        const int sep = contour.indexOf(u',');
        if (sep < 0) continue;
        const auto glons = contour.left(sep).split(u'_', Qt::SkipEmptyParts);
        const auto glats = contour.mid(sep + 1).split(u'_', Qt::SkipEmptyParts);
        const int n = std::min(glons.size(), glats.size());
        if (n < 2) continue;
        VlkbCatalogueRaw::Polyline poly;
        poly.label = QStringLiteral("%1 %2").arg(noun.chopped(1), id);
        poly.closed = closed;
        poly.pts.reserve(n);
        for (int k = 0; k < n; ++k) {
            bool a = false, b = false;
            const double g = glons[k].toDouble(&a), l = glats[k].toDouble(&b);
            if (a && b) poly.pts.push_back({ g, l });
        }
        // A bubble is a rim: without the closing segment it is drawn as a C.
        if (closed && poly.pts.size() >= 3 && poly.pts.front() != poly.pts.back())
            poly.pts.push_back(poly.pts.front());
        if (poly.pts.size() >= 2) out.polylines.push_back(std::move(poly));
    }
    out.valid = true;
    return out;
}

}  // namespace

bool vtkWindowImage::galacticToImagePixel(double glon, double glat, std::array<double, 2> &pixel) const
{
    if (!this->remoteHasCelestialAxes()) return false;
    if (!visivo::skyFrameConvertible(this->remoteNativeSkyFrame())) return false;
    const int nf = this->remoteNativeCelestialFrame();
    if (nf < 0) return false;
    double nx = glon, ny = glat;
    if (nf != WCS_GALACTIC)
        wcscon(WCS_GALACTIC, nf, 2000.0, 2000.0, &nx, &ny, 2000.0);   // Galactic → native
    if (std::abs(this->remoteDatasetCdelt[0]) <= std::numeric_limits<double>::epsilon()
        || std::abs(this->remoteDatasetCdelt[1]) <= std::numeric_limits<double>::epsilon())
        return false;
    // Projection-aware (TAN gnomonic / CAR linear), consistent with the displayed
    // axes and with catalogueWorldToPixel.
    nativeWorldToPixel(this->remoteDatasetCtype[0], nx, ny,
                       this->remoteDatasetCrpix, this->remoteDatasetCrval,
                       this->remoteDatasetCdelt, pixel[0], pixel[1]);
    return std::isfinite(pixel[0]) && std::isfinite(pixel[1]);
}

bool vtkWindowImage::imageGalacticFootprint(double &glonMin, double &glonMax,
                                            double &glatMin, double &glatMax) const
{
    if (!this->remoteHasCelestialAxes()) return false;
    if (!visivo::skyFrameConvertible(this->remoteNativeSkyFrame())) return false;
    const int nf = this->remoteNativeCelestialFrame();
    if (nf < 0) return false;
    if (!this->layers) return false;
    auto *img = this->layers->getImageData(this->layers->getMasterIndex());
    if (!img) return false;
    int ext[6]; double sp[3], org[3];
    img->GetExtent(ext); img->GetSpacing(sp); img->GetOrigin(org);
    // The four image corners in the overlay's (full-res-pixel) world coordinates.
    const double xs[2] = { org[0] + ext[0] * sp[0], org[0] + ext[1] * sp[0] };
    const double ys[2] = { org[1] + ext[2] * sp[1], org[1] + ext[3] * sp[1] };
    double lmin = 1e30, lmax = -1e30, bmin = 1e30, bmax = -1e30;
    for (double x : xs) {
        for (double y : ys) {
            bool okx = false, oky = false;
            // remoteVoxelToWcs is the app's own (linear) pixel→world — using it keeps
            // the query box centred on the ACTUAL image, not on a CRVAL that (for a
            // mosaic-referenced cutout) can sit far off the cutout.
            double glon = this->remoteVoxelToWcs(0, x, &okx);
            double glat = this->remoteVoxelToWcs(1, y, &oky);
            if (!okx || !oky) continue;
            if (nf != WCS_GALACTIC)
                wcscon(nf, WCS_GALACTIC, 2000.0, 2000.0, &glon, &glat, 2000.0);
            lmin = std::min(lmin, glon); lmax = std::max(lmax, glon);
            bmin = std::min(bmin, glat); bmax = std::max(bmax, glat);
        }
    }
    if (lmax < lmin || bmax < bmin) return false;
    const double ml = 0.1 * (lmax - lmin) + 0.01;   // small margin
    const double mb = 0.1 * (bmax - bmin) + 0.01;
    glonMin = lmin - ml; glonMax = lmax + ml;
    glatMin = bmin - mb; glatMax = bmax + mb;
    return true;
}

void vtkWindowImage::overlayVlkbSources()
{
    // The action is checked while the pick is armed: when this returns without arming it
    // (a refusal, a query still running), the button goes back off.
    // (The window can be closed while the warning is up: the guard asks it by pointer.)
    const QPointer<vtkWindowImage> self(this);
    const QScopeGuard unlessArmed([self]() {
        if (self)
            self->releaseVlkbPickIfNotArmed();
    });
    if (this->m_vlkbCatWatcher.isRunning() || this->m_vlkbSelectActive) return;
    if (this->catalogueBlockedByFrame(u"VLKB sources"_s))
        return;
    if (!this->remoteHasCelestialAxes()) {
        QMessageBox::warning(this, u"VLKB sources"_s,
                             u"This image has no celestial WCS to place sources on."_s);
        return;
    }
    // Query ALL Hi-GAL bands in one go; per-band visibility is toggled afterwards.
    this->beginVlkbRegionSelect(VlkbOverlayKind::Sources);
}

void vtkWindowImage::overlayVlkbFilaments()
{
    // The action is checked while the pick is armed: when this returns without arming it
    // (a refusal, a query still running), the button goes back off.
    // (The window can be closed while the warning is up: the guard asks it by pointer.)
    const QPointer<vtkWindowImage> self(this);
    const QScopeGuard unlessArmed([self]() {
        if (self)
            self->releaseVlkbPickIfNotArmed();
    });
    if (this->m_vlkbCatWatcher.isRunning() || this->m_vlkbSelectActive) return;
    if (this->catalogueBlockedByFrame(u"VLKB filaments"_s))
        return;
    if (!this->remoteHasCelestialAxes()) {
        QMessageBox::warning(this, u"VLKB filaments"_s,
                             u"This image has no celestial WCS to place filaments on."_s);
        return;
    }
    this->beginVlkbRegionSelect(VlkbOverlayKind::Filaments);
}

void vtkWindowImage::overlayVlkbBubbles()
{
    // The action is checked while the pick is armed: when this returns without arming it
    // (a refusal, a query still running), the button goes back off.
    // (The window can be closed while the warning is up: the guard asks it by pointer.)
    const QPointer<vtkWindowImage> self(this);
    const QScopeGuard unlessArmed([self]() {
        if (self)
            self->releaseVlkbPickIfNotArmed();
    });
    // The legacy had a bubble button, a selector and an importer — and no query
    // for them: generateQuery() had no bubble branch, so the mode ran the
    // compact-source query and drew sources. The query is in the backend now
    // (app/vlkb_tap.py) and this is the mode that uses it.
    if (this->m_vlkbCatWatcher.isRunning() || this->m_vlkbSelectActive) return;
    if (this->catalogueBlockedByFrame(u"VLKB bubbles"_s))
        return;
    if (!this->remoteHasCelestialAxes()) {
        QMessageBox::warning(this, u"VLKB bubbles"_s,
                             u"This image has no celestial WCS to place bubbles on."_s);
        return;
    }
    this->beginVlkbRegionSelect(VlkbOverlayKind::Bubbles);
}

void vtkWindowImage::openVlkbQueryComposer()
{
    if (this->catalogueBlockedByFrame(u"VLKB catalogue"_s))
        return;
    auto *composer = new VlkbQueryComposer(this->remoteBackendUrl, this->remoteBackendToken,
                                           this);
    composer->setAttribute(Qt::WA_DeleteOnClose);
    // Prefill with what this window is looking at — the legacy made you type
    // the box, or drag one and lose the dialog's other settings.
    double glonMin = 0.0, glonMax = 0.0, glatMin = 0.0, glatMax = 0.0;
    if (this->imageGalacticFootprint(glonMin, glonMax, glatMin, glatMax))
        composer->setBox(glonMin, glonMax, glatMin, glatMax);
    QPointer<vtkWindowImage> self(this);
    QObject::connect(composer, &VlkbQueryComposer::catalogueReady, this,
                     [this, self](const QString &path) {
                         if (!self)
                             return;
                         // The result is a catalogue file; only the host opens
                         // one in the 3-D viewer.
                         emit this->openInOwnWindowRequested(path);
                     });
    composer->open();
}


// The query runs in a thread that cannot be interrupted, so Cancel stops waiting:
// the answer is dropped when it arrives (onVlkbCatalogueReady).
void vtkWindowImage::beginVlkbRun(const QString &what)
{
    if (!this->m_vlkbRun) {
        this->m_vlkbRun = new ToolRun(this);
        ToolRunStrip::inStatusBar(this, this->m_vlkbRun, ToolRunStrip::Role::Primary);
    }
    ToolRunOptions options;
    options.onCancel = [this]() {
        // Let go of the thread's future: its late answer is never delivered, so a new query
        // can start at once and supersede it.
        this->m_vlkbCatWatcher.setFuture(QFuture<std::shared_ptr<VlkbCatalogueRaw>>());
        this->statusBar()->clearMessage();
        this->refreshDataNeedGates();
    };
    this->m_vlkbRunId = this->m_vlkbRun->begin(what, options);
}

// Build the ADQL for the current mode over the given Galactic box and run the query.
void vtkWindowImage::runVlkbCatalogueQuery(double glonMin, double glonMax,
                                           double glatMin, double glatMax)
{
    if (this->m_vlkbCatWatcher.isRunning()) return;
    const QString vlkbUrl = vlkbBaseUrl();
    if (this->vlkbCatIsContour()) {
        // Filaments and bubbles are the same shape from two tables. The bubble
        // contour closes on itself — it is a rim, not a spine — which is the
        // only difference in the drawing.
        const bool bubbles = this->m_vlkbCatKind == VlkbOverlayKind::Bubbles;
        const QString adql =
                (bubbles ? QStringLiteral(
                         "SELECT idbubble,contour FROM bubbles.bubbles "
                         "WHERE glon_cen BETWEEN %1 AND %2 AND glat_cen BETWEEN %3 AND %4")
                         : QStringLiteral(
                                 "SELECT idfil,contour FROM filaments.filaments "
                                 "WHERE glon BETWEEN %1 AND %2 AND glat BETWEEN %3 AND %4"))
                        .arg(glonMin, 0, 'f', 6).arg(glonMax, 0, 'f', 6)
                        .arg(glatMin, 0, 'f', 6).arg(glatMax, 0, 'f', 6);
        const QString noun = vlkbCatalogueNoun(this->m_vlkbCatKind);
        this->statusBar()->showMessage(u"Querying VLKB %1…"_s.arg(noun));
        this->beginVlkbRun(u"Querying the VLKB for %1"_s.arg(noun));
        this->m_vlkbCatWatcher.setFuture(QtConcurrent::run(
                [vlkbUrl, adql, noun, bubbles]() {
                    return std::make_shared<VlkbCatalogueRaw>(
                            fetchVlkbContours(vlkbUrl, adql, noun, bubbles));
                }));
    } else {
        // One query returns every band's position + ellipse columns; toggled per
        // band later. Per-band glon/glat centre each band's ellipse on its own peak.
        // SELECT *: the whole row, which is what the table and the export want -
        // the SED (fluxes per band) is the reason this catalogue exists, and the
        // parser below reads the response BY NAME from its own header, so it does
        // not care what the service returns or in which order.
        //
        // The two roads not taken: naming 203 columns explicitly needs a
        // TAP_SCHEMA round trip and breaks on `distance`, a column here whose
        // name is an ADQL reserved word (unquoted it makes the service answer
        // 400); and guessing a subset would silently omit whatever the schema
        // gains next.
        const QStringList bands = kVlkbBands;
        const QString adql =
                QStringLiteral("SELECT * FROM compactsources.sed_view_final "
                               "WHERE glonft BETWEEN %1 AND %2 AND glatft BETWEEN %3 AND %4")
                        .arg(glonMin, 0, 'f', 6).arg(glonMax, 0, 'f', 6)
                        .arg(glatMin, 0, 'f', 6).arg(glatMax, 0, 'f', 6);
        this->statusBar()->showMessage(u"Querying VLKB compact sources (all bands)…"_s);
        this->beginVlkbRun(u"Querying the VLKB for compact sources"_s);
        this->m_vlkbCatWatcher.setFuture(QtConcurrent::run(
                [vlkbUrl, adql, bands]() {
                    return std::make_shared<VlkbCatalogueRaw>(fetchVlkbSources(vlkbUrl, adql, bands));
                }));
    }
}

void vtkWindowImage::runVlkbCatalogueQueryWholeImage(VlkbOverlayKind kind)
{
    this->m_vlkbCatKind = kind;
    double glonMin, glonMax, glatMin, glatMax;
    if (!this->imageGalacticFootprint(glonMin, glonMax, glatMin, glatMax)) {
        QMessageBox::warning(this, u"VLKB catalogue"_s, u"Could not determine the image footprint."_s);
        return;
    }
    this->runVlkbCatalogueQuery(glonMin, glonMax, glatMin, glatMax);
}

// ── Rubber-band region selection over the image ─────────────────────────────

void vtkWindowImage::beginVlkbRegionSelect(VlkbOverlayKind kind)
{
    auto *iren = ui->vtk && ui->vtk->renderWindow()
            ? ui->vtk->renderWindow()->GetInteractor() : nullptr;
    if (!iren) { this->runVlkbCatalogueQueryWholeImage(kind); return; }
    this->m_vlkbCatKind = kind;
    this->m_vlkbSelectActive = true;
    this->m_vlkbSelectDragging = false;
    // The left drag draws the rectangle instead of window-levelling; wheel and
    // middle-drag still frame the image. The EXACT prior style is restored in
    // endVlkbRegionSelect() so profile/region/measurement modes survive.
    this->m_vlkbPrevStyle = iren->GetInteractorStyle();
    vtkNew<DrawingToolInteractorStyle> drawing;
    iren->SetInteractorStyle(drawing);
    if (!this->m_vlkbPressTag)
        this->m_vlkbPressTag = iren->AddObserver(vtkCommand::LeftButtonPressEvent, this,
                                                 &vtkWindowImage::onVlkbSelectPress, 1.0);
    if (!this->m_vlkbMoveTag)
        this->m_vlkbMoveTag = iren->AddObserver(vtkCommand::MouseMoveEvent, this,
                                                &vtkWindowImage::onVlkbSelectMove, 1.0);
    if (!this->m_vlkbReleaseTag)
        this->m_vlkbReleaseTag = iren->AddObserver(vtkCommand::LeftButtonReleaseEvent, this,
                                                   &vtkWindowImage::onVlkbSelectRelease, 1.0);
    if (ui->vtk) ui->vtk->setCursor(Qt::CrossCursor);
    this->statusBar()->showMessage(
            u"Drag a rectangle to query %1 in that area (or click once for the whole image)."_s
                    .arg(vlkbCatalogueNoun(kind)), 0);
    this->syncModeStrip();   // the strip's hint and the prompt over the image say the same
}

void vtkWindowImage::releaseVlkbPickIfNotArmed()
{
    if (this->m_vlkbPressTag)
        return;   // armed: the button stays on
    for (QAction *pick : { m_actVlkbSources.data(), m_actVlkbFilaments.data(),
                           m_actVlkbBubbles.data() })
        if (pick && pick->isChecked())
            pick->setChecked(false);   // toggled(false) finds nothing armed and does no more
}

void vtkWindowImage::endVlkbRegionSelect(bool immediate)
{
    auto *iren = ui->vtk && ui->vtk->renderWindow()
            ? ui->vtk->renderWindow()->GetInteractor() : nullptr;
    if (iren) {
        if (this->m_vlkbPressTag)   { iren->RemoveObserver(this->m_vlkbPressTag);   this->m_vlkbPressTag = 0; }
        if (this->m_vlkbMoveTag)    { iren->RemoveObserver(this->m_vlkbMoveTag);    this->m_vlkbMoveTag = 0; }
        if (this->m_vlkbReleaseTag) { iren->RemoveObserver(this->m_vlkbReleaseTag); this->m_vlkbReleaseTag = 0; }
        if (this->m_vlkbPrevStyle) {
            iren->SetInteractorStyle(this->m_vlkbPrevStyle);
        } else {
            iren->SetInteractorStyle(this->makeImageInteractorStyle());
        }
    }
    this->m_vlkbPrevStyle = nullptr;
    if (this->m_vlkbRubberActor) {
        if (auto *ren = ui->vtk && ui->vtk->renderWindow()
                ? ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer() : nullptr)
            ren->RemoveActor2D(this->m_vlkbRubberActor);
        this->m_vlkbRubberActor = nullptr;
    }
    this->m_vlkbSelectDragging = false;
    // Clear the "active" flag only AFTER the current event turn, so the permanent
    // lower-priority release observers (endImageInteraction / finishRegionInteraction)
    // still see it true and stay suppressed for the release that ended the selection.
    // When the pick is turned off from a button or by another tool there is no release in
    // flight to protect, and a pick of another kind may be armed right after.
    if (immediate)
        this->m_vlkbSelectActive = false;
    else
        QTimer::singleShot(0, this, [this]() { this->m_vlkbSelectActive = false; });
    if (ui->vtk) ui->vtk->setCursor(Qt::ArrowCursor);
    this->statusBar()->clearMessage();
    // The button that armed it goes off. Not when it is being turned off from its own
    // toggled(false) (immediate): the group has then already checked the next pick, and
    // unchecking that one here would leave it armed with its button off.
    if (!immediate)
        this->releaseVlkbPickIfNotArmed();
    this->syncModeStrip();               // and the hint, the Esc key and the prompt with it
    if (ui->vtk && ui->vtk->renderWindow()) ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::onVlkbSelectPress()
{
    auto *iren = ui->vtk->renderWindow()->GetInteractor();
    const int *p = iren->GetEventPosition();
    this->m_vlkbSelStart[0] = p[0]; this->m_vlkbSelStart[1] = p[1];
    this->m_vlkbSelEnd[0] = p[0];   this->m_vlkbSelEnd[1] = p[1];
    this->m_vlkbSelectDragging = true;
}

void vtkWindowImage::onVlkbSelectMove()
{
    if (!this->m_vlkbSelectDragging) return;
    auto *iren = ui->vtk->renderWindow()->GetInteractor();
    const int *p = iren->GetEventPosition();
    this->m_vlkbSelEnd[0] = p[0]; this->m_vlkbSelEnd[1] = p[1];
    auto *ren = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (!ren) return;
    // Draw the rubber band as a display-space rectangle. A display position of an
    // actor is counted from the corner of the panel it is drawn in: from the one
    // the drag began in (the origin is 0,0 when the window has no panels).
    const int *origin = this->rendererAt(this->m_vlkbSelStart[0], this->m_vlkbSelStart[1])->GetOrigin();
    const double x0 = this->m_vlkbSelStart[0] - origin[0], y0 = this->m_vlkbSelStart[1] - origin[1];
    const double x1 = this->m_vlkbSelEnd[0] - origin[0], y1 = this->m_vlkbSelEnd[1] - origin[1];
    auto pts = vtkSmartPointer<vtkPoints>::New();
    const double z = 0.0;
    pts->InsertNextPoint(x0, y0, z);
    pts->InsertNextPoint(x1, y0, z);
    pts->InsertNextPoint(x1, y1, z);
    pts->InsertNextPoint(x0, y1, z);
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    lines->InsertNextCell(5);
    for (vtkIdType i = 0; i < 4; ++i) lines->InsertCellPoint(i);
    lines->InsertCellPoint(0);
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(pts); pd->SetLines(lines);
    auto mapper = vtkSmartPointer<vtkPolyDataMapper2D>::New();
    mapper->SetInputData(pd);
    auto coord = vtkSmartPointer<vtkCoordinate>::New();
    coord->SetCoordinateSystemToViewport();   // the points are counted from the panel's corner
    mapper->SetTransformCoordinate(coord);
    if (!this->m_vlkbRubberActor) {
        this->m_vlkbRubberActor = vtkSmartPointer<vtkActor2D>::New();
        ren->AddActor2D(this->m_vlkbRubberActor);
    }
    this->m_vlkbRubberActor->SetMapper(mapper);
    this->m_vlkbRubberActor->GetProperty()->SetColor(0.2, 0.9, 1.0);
    this->m_vlkbRubberActor->GetProperty()->SetLineWidth(1.5);
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::onVlkbSelectRelease()
{
    if (!this->m_vlkbSelectActive) return;
    if (auto *iren = ui->vtk && ui->vtk->renderWindow()
            ? ui->vtk->renderWindow()->GetInteractor() : nullptr) {
        const int *p = iren->GetEventPosition();   // use the actual release corner
        this->m_vlkbSelEnd[0] = p[0]; this->m_vlkbSelEnd[1] = p[1];
    }
    const VlkbOverlayKind kind = this->m_vlkbCatKind;
    const int dx = std::abs(this->m_vlkbSelEnd[0] - this->m_vlkbSelStart[0]);
    const int dy = std::abs(this->m_vlkbSelEnd[1] - this->m_vlkbSelStart[1]);
    auto *ren = ui->vtk && ui->vtk->renderWindow()
            ? this->rendererAt(this->m_vlkbSelStart[0], this->m_vlkbSelStart[1]) : nullptr;
    // Snapshot the two display corners before endVlkbRegionSelect() clears state.
    const int s0 = this->m_vlkbSelStart[0], s1 = this->m_vlkbSelStart[1];
    const int e0 = this->m_vlkbSelEnd[0],   e1 = this->m_vlkbSelEnd[1];
    this->endVlkbRegionSelect();

    if (dx < 5 || dy < 5 || !ren) {          // a click, not a drag → whole image
        this->runVlkbCatalogueQueryWholeImage(kind);
        return;
    }
    // Display corners → world (full-res pixel) → native lon/lat → Galactic box.
    const int nf = this->remoteNativeCelestialFrame();
    double lmin = 1e30, lmax = -1e30, bmin = 1e30, bmax = -1e30;
    const int xs[2] = { s0, e0 }, ys[2] = { s1, e1 };
    bool any = false;
    for (int xi = 0; xi < 2; ++xi) {
        for (int yi = 0; yi < 2; ++yi) {
            double w[3];
            if (!displayToWorldIn(ren, xs[xi], ys[yi], w)) continue;
            bool okx = false, oky = false;
            double glon = this->remoteVoxelToWcs(0, w[0], &okx);
            double glat = this->remoteVoxelToWcs(1, w[1], &oky);
            if (!okx || !oky) continue;
            if (nf >= 0 && nf != WCS_GALACTIC)
                wcscon(nf, WCS_GALACTIC, 2000.0, 2000.0, &glon, &glat, 2000.0);
            lmin = std::min(lmin, glon); lmax = std::max(lmax, glon);
            bmin = std::min(bmin, glat); bmax = std::max(bmax, glat);
            any = true;
        }
    }
    this->m_vlkbCatKind = kind;
    if (!any || lmax < lmin) { this->runVlkbCatalogueQueryWholeImage(kind); return; }
    this->runVlkbCatalogueQuery(lmin, lmax, bmin, bmax);
}

void vtkWindowImage::onVlkbCatalogueReady()
{
    // Moved out of the future, which would keep the whole answer (every column of every row)
    // until the next query, long after the overlay made from it was removed.
    const bool memoryDebug = qEnvironmentVariableIntValue("VISIVO_CATALOGUE_DEBUG") != 0;
    const std::size_t heapAtAnswer = memoryDebug ? heapInUseBytes() : 0;
    const QScopeGuard loadedLog([this, memoryDebug, heapAtAnswer]() {
        if (memoryDebug)
            qInfo().noquote() << QStringLiteral("[catalogue] query answer handled: heap in use %1 MB -> %2 MB (%3 overlays)")
                                         .arg(double(heapAtAnswer) / 1e6, 0, 'f', 1)
                                         .arg(double(heapInUseBytes()) / 1e6, 0, 'f', 1)
                                         .arg(this->m_catalogueLayers.size());
    });
    const std::shared_ptr<VlkbCatalogueRaw> held = this->m_vlkbCatWatcher.result();
    const VlkbCatalogueRaw raw = held ? std::move(*held) : VlkbCatalogueRaw{};
    // Cancelled while the thread was still fetching: the answer is dropped.
    if (!this->m_vlkbRun || !this->m_vlkbRun->owns(this->m_vlkbRunId))
        return;
    this->statusBar()->clearMessage();
    if (!raw.valid) {
        this->m_vlkbRun->finish(this->m_vlkbRunId, ToolRun::End::Failed, u"The VLKB query failed."_s);
        QMessageBox::warning(this, u"VLKB catalogue"_s,
                             u"VLKB query failed:\n\n%1"_s.arg(raw.error));
        return;
    }
    this->m_vlkbRun->finish(this->m_vlkbRunId, ToolRun::End::Done);
    CatalogueOverlayParseResult parsed;
    parsed.valid = true;
    parsed.frameLabel = u"Galactic"_s;
    parsed.sourceLabel = raw.sourceLabel;

    // Draw each source as its FWHM ellipse. Project only the source CENTRE to
    // pixels, then build the ellipse in PIXEL space: semi-major (fwhma/2) along the
    // pixel +X axis, semi-minor (fwhmb/2) along +Y, rotated counter-clockwise by the
    // catalogue position angle. This replicates the legacy VLKB client (vtkEllipse)
    // exactly and was confirmed against the 250 µm cutout data (θ = +PA gave ~0°
    // residual). A sky-space "PA from North" build is rotated wrong on these GLON-TAN
    // cutouts whose tangent point sits far off the image.
    constexpr double kDeg2Rad = 3.14159265358979323846 / 180.0;
    constexpr int kEllipseSamples = 48;
    const double arcpix = 0.5
            * (std::abs(this->remoteDatasetCdelt[0]) + std::abs(this->remoteDatasetCdelt[1]))
            * 3600.0;   // arcsec per pixel
    const visivo::vlkb::BandColours bandColours = loadVlkbBandColours();
    for (const auto &e : raw.ellipses) {
        if (e.fwhmaArcsec <= 0.0 || e.fwhmbArcsec <= 0.0 || arcpix <= 0.0) {
            ++parsed.skippedEntries;
            continue;
        }
        std::array<double, 2> c{ 0.0, 0.0 };
        if (!this->galacticToImagePixel(e.glon, e.glat, c)) { ++parsed.skippedEntries; continue; }
        const double aPx = 0.5 * e.fwhmaArcsec / arcpix;   // semi-major in pixels (along +X)
        const double bPx = 0.5 * e.fwhmbArcsec / arcpix;   // semi-minor in pixels (along +Y)
        // Kept on the entry even though the SHAPE is a sampled polyline: without
        // them the table's Size/Angle columns were empty for every VLKB source
        // and the export wrote a catalogue with no shape at all.
        const double th = e.paDeg * kDeg2Rad;
        const double cth = std::cos(th), sth = std::sin(th);
        CatalogueOverlayEntry ce;
        ce.frame = CatalogueOverlayEntry::Frame::Image;
        ce.shape = CatalogueOverlayEntry::Shape::Polyline;
        // The SHAPE is in pixels (that is how the ellipse is built), but the
        // source still has a sky position, and the table had nothing to show in
        // its two sky columns because nobody carried it across.
        ce.raDeg = e.glon;
        ce.decDeg = e.glat;
        ce.hasSkyPosition = true;
        ce.band = e.band;
        ce.radiusX = aPx;
        ce.radiusY = bPx;
        // The angular size survives the conversion to pixels: the SED fit needs
        // arcsec, and the FWHM columns are filtered out of `extra` as geometry.
        ce.sizeArcsec = std::sqrt(e.fwhmaArcsec * e.fwhmbArcsec);
        ce.angleDeg = e.paDeg;
        ce.extra = e.fields;
        ce.groupKey = e.groupKey;
        ce.sedRows = e.rows;
        for (const auto &kv : e.fields) {
            if (!parsed.extraFields.contains(kv.first))
                parsed.extraFields.append(kv.first);
        }
        ce.color = bandColours.colour(e.band);
        ce.label = e.label;
        for (int i = 0; i <= kEllipseSamples; ++i) {
            const double t = (2.0 * 3.14159265358979323846 * i) / kEllipseSamples;
            const double ex = aPx * std::cos(t);
            const double ey = bPx * std::sin(t);
            ce.polyline.push_back({ c[0] + ex * cth - ey * sth,
                                    c[1] + ey * cth + ex * sth });
        }
        if (ce.polyline.size() >= 3) parsed.entries.push_back(std::move(ce));
        else ++parsed.skippedEntries;
    }
    for (const auto &p : raw.polylines) {
        CatalogueOverlayEntry ce;
        ce.frame = CatalogueOverlayEntry::Frame::Image;
        ce.shape = CatalogueOverlayEntry::Shape::Polyline;
        ce.label = p.label;
        // The outline is all the archive gives, so the sky position the table
        // and the export need is worked out from it: the centroid, and for a
        // spine its length. (A bubble's rim has a centre, not a length.)
        const auto summary = CatalogueOverlayUtils::summariseSkyPolyline(p.pts);
        if (summary.valid) {
            ce.raDeg = summary.lonDeg;
            ce.decDeg = summary.latDeg;
            ce.hasSkyPosition = true;
            if (!p.closed && summary.lengthDeg > 0.0) {
                const QString lengthField = u"Length (arcmin)"_s;
                ce.extra.append({ lengthField, QString::number(summary.lengthDeg * 60.0, 'f', 2) });
                if (!parsed.extraFields.contains(lengthField))
                    parsed.extraFields.append(lengthField);
            }
        }
        ce.polyline.reserve(p.pts.size());
        for (const auto &g : p.pts) {
            std::array<double, 2> px{ 0.0, 0.0 };
            if (this->galacticToImagePixel(g[0], g[1], px)) ce.polyline.push_back(px);
        }
        if (ce.polyline.size() >= 2) parsed.entries.push_back(std::move(ce));
        else ++parsed.skippedEntries;
    }

    if (parsed.entries.empty()) {
        QMessageBox::information(this, u"VLKB catalogue"_s,
                                 u"No %1 found in this image footprint."_s.arg(
                                         vlkbCatalogueNoun(this->m_vlkbCatKind)));
        return;
    }
    CatalogueOverlayLayer *placed = this->applyCatalogueOverlayResult(parsed);
    if (!placed)
        return;
    if (placed->perBand()) {
        // Legacy behaviour: show only the band-merged sources by default; the user
        // enables individual bands from the panel. Hide every present band except
        // the merged one - for a new overlay: a query made again keeps the bands the
        // user had switched on.
        if (!placed->replacedExisting) {
            for (const QString &band : placed->polylineBand) {
                if (!band.isEmpty() && band != kVlkbMergedBand)
                    placed->hiddenBands.insert(band);
            }
        }
        this->rebuildCatalogueOverlay(*placed);
        if (ui && ui->vtk && ui->vtk->renderWindow())
            ui->vtk->renderWindow()->Render();
        this->ensureVlkbBandPanel(/*reveal=*/true);
    }
}

// The Catalogue overlay block of the Inspector: for the active overlay, when it is
// drawn by band, one row per band present - a check box to show the band and its colour,
// which a click changes (#887) - and a button to take the default colours back.
// Bands are the VLKB Hi-GAL/companion bands collected from the overlay polylines.
void vtkWindowImage::ensureVlkbBandPanel(bool reveal)
{
    // Collect the bands actually present, in the canonical order.
    const CatalogueOverlayLayer *L = this->activeCatalogue();
    QStringList present;
    if (L) {
        for (const QString &band : L->polylineBand) {
            if (!band.isEmpty() && !present.contains(band))
                present.append(band);
        }
    }
    QStringList ordered;
    for (const QString &qb : kVlkbBands) {
        if (present.contains(qb)) ordered.append(qb);
    }
    for (const QString &b : present)   // any extra bands not in the canonical list
        if (!ordered.contains(b)) ordered.append(b);

    // Which bands are drawn is a PARAMETER of the catalogue overlay, so it goes
    // where every other tool's parameters go - the Inspector's Parameters tab -
    // and not in a third dock sharing the right column with the Inspector and
    // the source table.
    if (ordered.isEmpty()) {
        releaseToolSettings(u"Catalogue overlay"_s);
        refreshToolSettingsPanel(/*reveal=*/false);
        // The Inspector only parks a block it no longer shows; this one has no one left to
        // reuse it, so it goes now and not at the next band overlay.
        if (this->m_vlkbBandContent) {
            this->m_vlkbBandContent->deleteLater();
            this->m_vlkbBandContent = nullptr;
        }
        return;
    }

    auto *content = new QWidget(this);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(4, 4, 4, 4);
    // The rows were 4 px apart with the box hard against the label: nine bands
    // read as one block. Give them room to be nine separate switches.
    layout->setSpacing(8);

    const visivo::vlkb::BandColours colours = loadVlkbBandColours();
    for (const QString &band : ordered) {
        auto *row = new QWidget(content);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(8);
        auto *cb = new QCheckBox(row);
        cb->setChecked(!L->hiddenBands.contains(band));
        cb->setToolTip(u"Show or hide this band's sources."_s);
        QObject::connect(cb, &QCheckBox::toggled, this,
                         [this, band](bool on) { this->toggleVlkbBand(band, on); });
        rowLayout->addWidget(cb);
        // The colour: a swatch and the band's name on one button, so a click on either
        // opens the picker.
        const QColor col = vlkbBandQColor(colours, band);
        auto *pick = new QToolButton(row);
        pick->setAutoRaise(true);
        // One icon per colour, kept: a new pixmap on every rebuild leaves its painted copies
        // (each size, mode and screen scale) in Qt's pixmap cache under a key nothing asks for
        // again, about 1.4 MB for each query (#889).
        auto swatchIcon = this->m_bandSwatchIcons.find(col.rgba());
        if (swatchIcon == this->m_bandSwatchIcons.end()) {
            QPixmap swatch(16, 16);
            swatch.fill(col);
            swatchIcon = this->m_bandSwatchIcons.insert(col.rgba(), QIcon(swatch));
        }
        pick->setIcon(swatchIcon.value());
        pick->setText(vlkbBandLabel(band));
        pick->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        pick->setToolTip(colours.isCustom(band)
                                 ? u"Click to change the colour of this band (changed from the default)."_s
                                 : u"Click to change the colour of this band."_s);
        QObject::connect(pick, &QToolButton::clicked, this, [this, band, col]() {
            const QPointer<vtkWindowImage> self(this);
            const QColor chosen = this->askOverlayColour(col, u"%1 colour"_s.arg(vlkbBandLabel(band)));
            if (self && chosen.isValid())
                this->setVlkbBandColour(band, chosen);
        });
        rowLayout->addWidget(pick, 1);
        layout->addWidget(row);
    }
    auto *reset = new QPushButton(u"Reset colours"_s, content);
    reset->setToolTip(u"Give every band the colour it had before you changed it."_s);
    reset->setEnabled(colours.hasCustom());
    QObject::connect(reset, &QPushButton::clicked, this, [this]() { this->resetVlkbBandColours(); });
    layout->addWidget(reset, 0, Qt::AlignLeft);
    layout->addStretch(1);
    // Rebuilt on every refresh (the band list can change), so the previous one
    // is retired rather than left to accumulate hidden.
    QWidget *oldContent = this->m_vlkbBandContent;
    this->m_vlkbBandContent = content;
    // Brought to the front only when a query has just loaded the bands; a tab switch or a
    // colour change keeps the Inspector tab the user is on.
    m_toolSettings.claim(u"Catalogue overlay"_s, content, reveal);
    if (oldContent && oldContent != content)
        oldContent->deleteLater();
}

void vtkWindowImage::refreshCatalogueSettings()
{
    this->ensureVlkbBandPanel();   // empty for an overlay that is not drawn by band
}

void vtkWindowImage::setVlkbBandColour(const QString &band, const QColor &colour)
{
    if (!colour.isValid())
        return;
    QSettings settings;
    visivo::vlkb::BandColours colours = visivo::vlkb::BandColours::load(settings);
    colours.set(band, { colour.redF(), colour.greenF(), colour.blueF() });
    colours.save(settings);
    this->applyVlkbBandColours();
}

void vtkWindowImage::resetVlkbBandColours()
{
    QSettings settings;
    visivo::vlkb::BandColours colours = visivo::vlkb::BandColours::load(settings);
    colours.reset();
    colours.save(settings);
    this->applyVlkbBandColours();
}

void vtkWindowImage::applyVlkbBandColours()
{
    const visivo::vlkb::BandColours colours = loadVlkbBandColours();
    for (const auto &layerPtr : this->m_catalogueLayers) {
        CatalogueOverlayLayer &L = *layerPtr;
        if (!L.perBand())
            continue;
        // The colour of a polyline and of the source behind it follow its band.
        for (std::size_t p = 0; p < L.polylines.size() && p < L.polylineBand.size(); ++p) {
            if (L.polylineBand[p].isEmpty())
                continue;
            if (p < L.polylineColors.size())
                L.polylineColors[p] = visivo::vlkb::toBytes(colours.colour(L.polylineBand[p]));
        }
        for (CatalogueOverlayEntry &e : L.entries) {
            if (e.band.isEmpty())
                continue;
            const visivo::vlkb::Rgb c = colours.colour(e.band);
            e.color = { c[0], c[1], c[2] };
        }
        this->rebuildCatalogueOverlay(L);
    }
    this->ensureVlkbBandPanel();   // the swatches show the new colours
    if (ui && ui->vtk && ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

// Show/hide all sources of a given band and re-render.
void vtkWindowImage::toggleVlkbBand(const QString &band, bool visible)
{
    CatalogueOverlayLayer *L = this->activeCatalogue();
    if (!L)
        return;
    if (visible)
        L->hiddenBands.remove(band);
    else
        L->hiddenBands.insert(band);
    this->rebuildCatalogueOverlay(*L);   // rebuilds geometry only — does NOT render
    // "N of M shown" follows the bands switched off.
    this->refreshCatalogueTabs();
    this->refreshOverlaysBlock();
    if (ui && ui->vtk && ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

// ── Inventory footprint ──────────────────────────────────────────────────────
//
// Clicking a row in the VLKB inventory outlines that dataset's sky coverage on
// the image, so its position is visible before anything is downloaded. The
// legacy did this and it was lost in the port.
//
// The corners are projected with catalogueWorldToPixel — the same call the
// catalogue overlay uses — rather than a gnomonic transform: the Hi-GAL cutouts
// are CAR, and projecting them as TAN puts the outline in the wrong place. The
// actor draws in world coordinates because for this viewer world IS the image
// pixel grid, which is what the source markers already rely on.
void vtkWindowImage::showInventoryFootprint(const QVector<QPointF> &skyCorners)
{
    if (skyCorners.size() < 3) {
        clearInventoryFootprint();
        return;
    }
    if (!ui->vtk || !ui->vtk->renderWindow())
        return;
    auto *ren = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer();
    if (!ren)
        return;

    auto pts = vtkSmartPointer<vtkPoints>::New();
    for (const QPointF &sky : skyCorners) {
        std::array<double, 2> pixel{ 0.0, 0.0 };
        if (!this->catalogueWorldToPixel(sky.x(), sky.y(), pixel)) {
            // One corner that will not project means the outline would be a
            // wrong shape rather than a missing one — worse than nothing.
            clearInventoryFootprint();
            return;
        }
        pts->InsertNextPoint(pixel[0], pixel[1], 0.0);
    }

    auto lines = vtkSmartPointer<vtkCellArray>::New();
    lines->InsertNextCell(static_cast<vtkIdType>(skyCorners.size()) + 1);
    for (vtkIdType i = 0; i < skyCorners.size(); ++i)
        lines->InsertCellPoint(i);
    lines->InsertCellPoint(0);          // closed

    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(pts);
    pd->SetLines(lines);
    auto mapper = vtkSmartPointer<vtkPolyDataMapper2D>::New();
    mapper->SetInputData(pd);
    auto coord = vtkSmartPointer<vtkCoordinate>::New();
    coord->SetCoordinateSystemToWorld();
    mapper->SetTransformCoordinate(coord);

    if (!this->m_inventoryFootprintActor) {
        this->m_inventoryFootprintActor = vtkSmartPointer<vtkActor2D>::New();
        ren->AddActor2D(this->m_inventoryFootprintActor);
    }
    this->m_inventoryFootprintActor->SetMapper(mapper);
    // Amber, like the other "this is the region you are about to act on"
    // outlines in the cube viewer, and dashed so it reads as a preview rather
    // than as data.
    this->m_inventoryFootprintActor->GetProperty()->SetColor(0.94, 0.66, 0.24);
    this->m_inventoryFootprintActor->GetProperty()->SetLineWidth(2.0);
    this->m_inventoryFootprintActor->VisibilityOn();
    ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::clearInventoryFootprint()
{
    if (!this->m_inventoryFootprintActor)
        return;
    if (ui->vtk && ui->vtk->renderWindow()) {
        if (auto *ren = ui->vtk->renderWindow()->GetRenderers()->GetFirstRenderer())
            ren->RemoveActor2D(this->m_inventoryFootprintActor);
    }
    this->m_inventoryFootprintActor = nullptr;
    if (ui->vtk && ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}
