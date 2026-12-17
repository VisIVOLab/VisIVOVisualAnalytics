// A 2-D map from another file in the cube's Session Data (issue #584) — partial
// class of vtkWindowCube.
//
// Data > Add 2-D Map to Session... takes FITS images from the backend's files
// (the same picker as the image viewer's Add Image Layer), and the backend
// reprojects each onto the sky grid of the cube (/v1/astrometry/reproject, with
// the cube as the reference), so the map has the cube's width and height and
// its pixel (x, y) is the sky of the cube's pixel (x, y). It is then one more
// product like a moment map (addImageProduct): shown in a pane, a region drawn
// on it is a region of the cube (live spectrum, statistics), a PV path drawn on
// it is a cut of the cube, and nothing about it needs a transform of its own
// (RegionPanePlacement.h). The reprojection runs where the data are, so it
// works the same on a remote backend, and nothing but the cube-sized plane
// comes back.
//
// Its contours are a source of the cube's Contours tool (vtkWindowCube_Contours.cpp,
// Target::Kind::AddedMap): the tool's box starts, hides, edits, exports and
// deletes them like any map's. The set is one ContourLayer that holds the levels
// and colours (detached, built on the map's pixels, which are the cube's) and
// one more per view it is drawn in: the pane that shows the map, the other maps'
// panes and the slice, which all share the cube's sky grid.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "ContourSettings.h"
#include "ExternalMapPicker.h"
#include "Pane2DView.h"
#include "RemoteFileBrowserDialog.h"
#include "app/DiagnosticsManager.h"

#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkTransform.h>

#include <QAction>
#include <QFutureWatcher>
#include <QMenu>
#include <QMenuBar>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QtConcurrent>

#include <cmath>
#include <cstring>

using namespace Qt::StringLiterals;
namespace vc = visivo::contours;
namespace ext = visivo::externalmap;

namespace {

/// What the worker thread brings back for one file.
struct LoadedMap
{
    bool valid{ false };
    QString error;
    ext::Record record;
    QString unit;
    double coverage{ -1.0 };
    QString blankNote;   ///< how the blank pixels of the file were treated, or empty
    vtkSmartPointer<vtkImageData> image;
};

std::vector<std::string> cardsOf(const QStringList &cards)
{
    std::vector<std::string> out;
    out.reserve(static_cast<std::size_t>(cards.size()));
    for (const QString &c : cards)
        out.push_back(c.toStdString());
    return out;
}

/// The plane at most this many pixels is brought over (a 100 megapixel grid is
/// 400 MB of float32: a field that large is better measured on the backend).
constexpr qint64 kMaxPixels = 100'000'000;

LoadedMap loadOntoCube(const QString &url, const QString &token, const QString &sessionId,
                       const QString &cubePath, const QString &cubeDatasetId, int cubeWidth,
                       int cubeHeight, const QString &path)
{
    LoadedMap out;
    out.record.path = path;
    out.record.label = ext::defaultLabel(path);
    const auto fail = [&out](const QString &why) {
        out.error = why;
        return out;
    };

    BackendClient client(url, token);
    if (!sessionId.isEmpty())
        client.setSessionId(sessionId);

    // What this load leaves on the backend is taken away when it ends, whatever
    // way it ends: the file opened, the reprojected dataset and its workspace
    // file (the pixels are copied here before). Neither is a user's file.
    struct Cleanup
    {
        BackendClient &client;
        QStringList datasets;
        QString workspaceFile;
        ~Cleanup()
        {
            QString ignored;
            for (const QString &id : std::as_const(datasets))
                client.closeDataset(id, ignored);
            if (!workspaceFile.isEmpty())
                client.deleteExport(workspaceFile);
        }
    } cleanup{ client, {}, {} };

    // The headers first: a file with no sky in it is refused with that said, and
    // the pixel sizes decide how the file is resampled onto the cube's grid.
    const auto mapHeader = client.fileHeader(path);
    const auto cubeHeader = client.fileHeader(cubePath);
    if (!mapHeader.valid)
        return fail(u"Could not read the FITS header of %1."_s.arg(path));
    AstroUtils astroMap(cardsOf(mapHeader.cards));
    if (astroMap.isSimulation() || !(astroMap.getSecPix() > 0.0)
        || !std::isfinite(astroMap.getSecPix()))
        return fail(u"This file has no celestial solution in its header, so there is no way to "
                    u"place it on the sky of the cube."_s);
    double cubeArcsec = 0.0;
    if (cubeHeader.valid)
        cubeArcsec = AstroUtils(cardsOf(cubeHeader.cards)).getSecPix();
    out.record.order = ext::resampleOrder(astroMap.getSecPix(), cubeArcsec);

    const auto opened = client.openDataset(path);
    if (!opened.valid)
        return fail(opened.error.isEmpty() ? u"The backend could not open %1."_s.arg(path)
                                           : opened.error);
    cleanup.datasets << opened.datasetId;
    // A cube is not a map: refused with that said, before any work is done on it.
    if (const QString notAMap = ext::planeProblem(QFileInfo(path).fileName(), opened.activeAxes,
                                                  opened.depth);
        !notAMap.isEmpty())
        return fail(notAMap);
    const auto reprojected =
            client.requestReprojectOnto(opened.datasetId, cubeDatasetId, out.record.order);
    if (!reprojected.valid)
        return fail(reprojected.error.isEmpty()
                            ? u"The backend could not place %1 on the cube's grid."_s.arg(path)
                            : reprojected.error);
    if (!reprojected.newDatasetId.isEmpty())
        cleanup.datasets << reprojected.newDatasetId;
    if (!reprojected.outputPath.isEmpty())
        cleanup.workspaceFile = QFileInfo(reprojected.outputPath).fileName();
    bool refuse = false;
    const QString coverage = ext::coverageProblem(reprojected.finiteFraction, refuse);
    if (refuse)
        return fail(coverage);
    // The backend counts the planes of the file it reprojected: a file the open
    // did not show as a cube is refused the same way.
    if (reprojected.sourcePlanes > 1)
        return fail(ext::planeProblem(QFileInfo(path).fileName(), 3, reprojected.sourcePlanes));
    out.coverage = reprojected.finiteFraction;
    out.blankNote = ext::blankPixelsNote(reprojected.blankFraction, reprojected.blankNote);
    out.unit = reprojected.bunit;
    if (reprojected.width != cubeWidth || reprojected.height != cubeHeight)
        return fail(u"The reprojected map is %1 x %2 pixels, not the cube's %3 x %4."_s
                            .arg(reprojected.width).arg(reprojected.height).arg(cubeWidth)
                            .arg(cubeHeight));
    if (qint64(cubeWidth) * cubeHeight > kMaxPixels)
        return fail(u"The cube's field is %1 x %2 pixels: too large to bring over as a map."_s
                            .arg(cubeWidth).arg(cubeHeight));

    const auto pixels = client.requestImage(reprojected.newDatasetId);
    if (!pixels.valid)
        return fail(pixels.error.isEmpty() ? u"The reprojected map could not be read back."_s
                                           : pixels.error);
    const qint64 expected = qint64(cubeWidth) * cubeHeight * qint64(sizeof(float));
    if (pixels.scalarType != u"float32"_s || pixels.isPreview || pixels.width != cubeWidth
        || pixels.height != cubeHeight || pixels.data.size() != expected)
        return fail(u"The reprojected map came back in an unexpected form."_s);

    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, cubeWidth - 1, 0, cubeHeight - 1, 0, 0);
    image->AllocateScalars(VTK_FLOAT, 1);
    std::memcpy(image->GetScalarPointer(), pixels.data.constData(),
                static_cast<std::size_t>(expected));
    out.image = image;
    out.valid = true;
    return out;
}

/// One colour per map, so two are told apart on the same pane.
QString contourColour(int index)
{
    static const QStringList colours{ u"#00e5ff"_s, u"#ffd400"_s, u"#7cfc00"_s, u"#ff4dff"_s };
    return colours.at(index % colours.size());
}

}   // namespace

void vtkWindowCube::setupExternalMapActions()
{
    auto *menu = new QMenu(u"Data"_s, this);
    ui->menubar->insertMenu(ui->menuView->menuAction(), menu);

    m_actAddExternalMap = menu->addAction(u"Add 2-D Map to Session…"_s);
    m_actAddExternalMap->setToolTip(
            u"Add a FITS image of the same field (a radio continuum image, another band or "
            u"telescope) from the backend's files. It is placed on the cube's sky grid and "
            u"shown in a pane like a moment map: a region drawn on it gives the cube's "
            u"spectrum, a PV path drawn on it cuts the cube, and its contours are drawn from "
            u"Tools \u25b8 Contours."_s);
    m_actAddExternalMap->setStatusTip(m_actAddExternalMap->toolTip());
    QObject::connect(m_actAddExternalMap, &QAction::triggered, this,
                     [this]() { this->addExternalMapsFromPicker(); });
}

void vtkWindowCube::addExternalMapsFromPicker()
{
    if (this->remoteDatasetId.isEmpty() || !this->remoteHasCelestialAxes()) {
        this->statusBar()->showMessage(
                u"Add 2-D Map needs a cube with a celestial WCS open on the backend."_s, 7000);
        return;
    }
    // On the heap, and run through runFilePicker(): the window can close while
    // the picker is open (Qt then deletes its children), and the dialog must
    // stay alive until its selection is read.
    QPointer<vtkWindowCube> self(this);
    auto *dialog = new RemoteFileBrowserDialog(this->remoteBackendUrl, this->remoteBackendToken,
                                               this);
    dialog->setPurpose(u"Add 2-D Map to Session"_s);
    dialog->setFileTypes({ visivo::FileType::Fits }, visivo::FileType::Fits, u"image-layer"_s);
    dialog->setAllowMultiple(true);
    const auto picked = ext::runFilePicker(this, dialog);
    if (!self || !picked)
        return;
    for (const QString &path : *picked)
        if (!path.isEmpty())
            self->addExternalMap(path);
}

void vtkWindowCube::addExternalMap(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    this->statusBar()->showMessage(
            u"Placing %1 on the cube's sky grid..."_s.arg(name));
    auto *watcher = new QFutureWatcher<LoadedMap>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, name]() {
        watcher->deleteLater();
        const LoadedMap result = watcher->result();
        if (!result.valid || !result.image) {
            this->statusBar()->showMessage(u"%1 was not added: %2"_s.arg(name, result.error),
                                           12000);
            DiagnosticsManager::instance()->publish(
                    DiagnosticsLevel::Warning, DiagnosticsCategory::Backend,
                    QStringLiteral("ExternalMap"), u"%1 was not added: %2"_s.arg(name, result.error));
            return;
        }
        bool refuse = false;
        const QString note = ext::coverageProblem(result.coverage, refuse);
        this->registerExternalMap(result.record, result.image, result.unit, note, result.coverage,
                                  result.blankNote);
    });
    watcher->setFuture(QtConcurrent::run(&loadOntoCube, this->remoteBackendUrl,
                                         this->remoteBackendToken, this->remoteSessionId,
                                         this->filepath, this->remoteDatasetId,
                                         this->remoteDatasetWidth, this->remoteDatasetHeight,
                                         path));
}

void vtkWindowCube::registerExternalMap(const ext::Record &record, vtkImageData *image,
                                        const QString &unit, const QString &note, double coverage,
                                        const QString &blankNote)
{
    const QString key = ext::productKey(record.path);
    const QString id = this->scopedProductId(key);
    const bool again = m_externalMaps.contains(id);

    ExternalMap &em = m_externalMaps[id];
    em.record = record;
    em.image = image;
    em.unit = unit;
    em.placed.clear();   // layers made again on the new pixels, by refreshExternalContours()
    if (!again)
        em.colourIndex = int(m_externalMaps.size()) - 1;   // one colour per map
    else if (em.layer)
        em.layer->setInputData(image);   // the user's levels stay, on the new pixels

    QVariantMap params = ext::toParams(record);
    if (!unit.isEmpty())
        params.insert(u"Unit"_s, unit);
    params.insert(u"Grid"_s, u"%1 x %2 (the cube's)"_s.arg(this->remoteDatasetWidth)
                                      .arg(this->remoteDatasetHeight));
    if (coverage >= 0.0)
        params.insert(u"Covers"_s, u"%1% of the cube's field"_s.arg(coverage * 100.0, 0, 'f', 1));
    if (!blankNote.isEmpty())
        params.insert(u"Blank pixels"_s, blankNote);
    // What regenerates it: the route, with the cube as the reference. The map is
    // the dataset of the route's path (its id is the backend's, not recorded).
    ReplayStep step;
    step.route = u"/v1/astrometry/reproject/{dataset_id}"_s;
    step.request = { { u"reference_dataset_id"_s, this->remoteDatasetId },
                     { u"order"_s, record.order } };
    step.body = u"dataset_id in the path is the map opened from \"%1\"; the reference is this cube"_s
                        .arg(record.path);

    const QString shown =
            this->addImageProduct(ext::kind(), key, record.label, image, unit, params,
                                  u"Viridis"_s, /*symmetricRange=*/false, { step });
    // The map was asked for, so it has to be on screen: the layout grows (1 -> 2
    // -> 4) when no pane is free, as it does for a pinned spectrum, rather than
    // the map waiting in Session Data.
    if (const int slot = this->acquirePaneForProduct(shown, /*mayBorrow=*/false,
                                                     /*avoidActivePane=*/false);
        slot >= 0) {
        this->setActivePane(slot);
        this->refreshPaneChrome();
    }
    this->refreshExternalContours(/*renderNow=*/true);
    // Said, not only done: the blank pixels of the file carry no weight (plain
    // interpolation would have eaten the edge of a masked map).
    const QString said = note.isEmpty() ? blankNote
                                        : (blankNote.isEmpty() ? note : note + u" "_s + blankNote);
    if (!said.isEmpty())
        this->statusBar()->showMessage(said, 8000);
    if (!blankNote.isEmpty())
        DiagnosticsManager::instance()->publish(
                DiagnosticsLevel::Info, DiagnosticsCategory::Backend, QStringLiteral("ExternalMap"),
                u"%1: %2"_s.arg(record.label, blankNote));
}

vtkWindowCube::ExternalMap *vtkWindowCube::externalMap(const QString &productId)
{
    auto it = m_externalMaps.find(productId);
    return it == m_externalMaps.end() ? nullptr : &it.value();
}

void vtkWindowCube::startExternalMapContours(const QString &productId)
{
    ExternalMap *em = externalMap(productId);
    if (!em || !em->image)
        return;
    if (!em->layer) {
        // The set's own layer: it holds the levels and colours and is the source
        // of the contour lines to export; the views draw copies of it. Radio
        // contours are multiples of the noise, other images' are logarithmic
        // between percentiles: the image viewer's rule for a file loaded as
        // contours (ContourSettings.h). One colour per map.
        const double deg = std::abs(this->remoteDatasetCdelt[1]);
        vc::Settings style = vc::defaultSettings(ContourLayer::statsOf(em->image),
                                                 vc::isRadioUnit(em->unit), &em->styleNote);
        style.colourMode = vc::ColourMode::Single;
        style.colour = contourColour(em->colourIndex);
        em->layer = std::make_shared<ContourLayer>();
        em->layer->setInputData(em->image);
        em->layer->setPixelScale(1.0, std::isfinite(deg) ? deg * 3600.0 : 0.0);
        em->layer->setSettings(style);
    }
    em->contoursOn = true;
    this->refreshExternalContours(/*renderNow=*/true);
}

void vtkWindowCube::setExternalMapContoursShown(const QString &productId, bool on)
{
    ExternalMap *em = externalMap(productId);
    if (!em || !em->layer || em->contoursOn == on)
        return;
    em->contoursOn = on;
    this->refreshExternalContours(/*renderNow=*/true);
}

void vtkWindowCube::deleteExternalMapContours(const QString &productId)
{
    this->dropAddedMapContourSet(productId);
}

void vtkWindowCube::dropAddedMapContourSet(const QString &productId)
{
    ExternalMap *em = externalMap(productId);
    if (!em)
        return;
    // Every placed copy goes: the one on the map's own pane, those on the other
    // maps' panes and the one on the slice. Each is taken off its renderer first
    // and those views are drawn again, so no frame keeps the lines of a set that
    // is gone. The next start begins from the usual levels again.
    bool sliceHadCopy = false;
    std::array<bool, 4> paneHadCopy{ false, false, false, false };
    for (auto &placed : em->placed) {
        placed.second.layer->attach(nullptr);
        if (placed.first < 0)
            sliceHadCopy = true;
        else if (placed.first < 4)
            paneHadCopy[std::size_t(placed.first)] = true;
    }
    em->placed.clear();
    em->layer.reset();
    em->contoursOn = false;
    em->styleNote.clear();
    if (sliceHadCopy && this->sliceWin && this->slice2dVisible())
        this->sliceWin->Render();
    for (int i = 0; i < 4; ++i)
        if (paneHadCopy[std::size_t(i)] && m_paneViews[i] && m_slots[i].frame
            && m_slots[i].frame->isVisible())
            m_paneViews[i]->render();
    this->releaseContoursToolIfIdle(visivo::contours::Target::Kind::AddedMap, productId);
}

void vtkWindowCube::refreshExternalContours(bool renderNow)
{
    if (m_externalMaps.isEmpty())
        return;
    const double deg = std::abs(this->remoteDatasetCdelt[1]);
    const double arcsecPerPixel = std::isfinite(deg) ? deg * 3600.0 : 0.0;

    vtkRenderer *sliceRen = nullptr;
    if (this->sliceWin && this->sliceWin->GetRenderers())
        sliceRen = this->sliceWin->GetRenderers()->GetFirstRenderer();

    bool sliceChanged = false;
    std::array<bool, 4> paneChanged{ false, false, false, false };

    for (auto it = m_externalMaps.begin(); it != m_externalMaps.end(); ++it) {
        ExternalMap &em = it.value();
        const QString &id = it.key();
        const bool drawn = em.contoursOn && em.layer;

        // Draw (or hide) the map's contours in one view; true when it changed.
        const auto place = [&](int target, vtkRenderer *ren, bool show, const ext::Affine &at) {
            auto found = em.placed.find(target);
            if (!show) {
                if (found == em.placed.end() || !found->second.layer->visible())
                    return false;
                found->second.layer->setVisible(false);
                return true;
            }
            if (!ren)
                return false;
            if (found == em.placed.end()) {
                ExternalMap::Placed made;
                made.layer = std::make_shared<ContourLayer>();
                made.layer->attach(ren);
                made.layer->setInputData(em.image);
                made.layer->setPixelScale(1.0, arcsecPerPixel);
                made.layer->setSettings(em.layer->settings());
                found = em.placed.emplace(target, std::move(made)).first;
            }
            ExternalMap::Placed &placed = found->second;
            bool changed = !placed.layer->visible();
            if (!(at == placed.affine)) {
                vtkNew<vtkTransform> transform;
                transform->Translate(at.shiftX, at.shiftY, 0.0);
                transform->Scale(at.scaleX, at.scaleY, 1.0);
                placed.layer->setUserTransform(transform);
                placed.affine = at;
                changed = true;
            }
            placed.layer->setVisible(true);
            return changed;
        };

        // The slice's world is the cube's pixels, which the map has. Even a
        // slice that wears this very map as its background gets the lines: the
        // map's own pane is not the only view of its set.
        const bool onSlice = drawn;
        sliceChanged |= place(-1, sliceRen, onSlice, ext::Affine{});

        for (int i = 0; i < 4; ++i) {
            Pane2DView *pv = m_paneViews[i];
            if (!pv || !pv->renderer())
                continue;
            // Only the maps the regions can be drawn on (a moment, a line width,
            // another added map, this very map): they are on the cube's sky
            // grid, so the contours land on the same pixels.
            const bool show = drawn && this->isRegionMapPane(i);
            ext::Affine at;
            if (show) {
                const auto placement = this->regionPlacement(pv->renderer()->GetRenderWindow());
                if (placement)
                    at = ext::affineOf(*placement);
            }
            paneChanged[std::size_t(i)] |= place(i, pv->renderer(), show, at);
        }
    }

    if (sliceChanged || renderNow) {
        if (this->sliceWin && this->slice2dVisible())
            this->sliceWin->Render();
    }
    for (int i = 0; i < 4; ++i)
        if ((paneChanged[std::size_t(i)] || renderNow) && m_paneViews[i]
            && m_slots[i].frame && m_slots[i].frame->isVisible())
            m_paneViews[i]->render();
}

void vtkWindowCube::dropExternalMap(const QString &productId)
{
    auto it = m_externalMaps.find(productId);
    if (it == m_externalMaps.end())
        return;
    // Its set goes first (every copy off its view, the views drawn again), then
    // the map's record with its pixels.
    this->dropAddedMapContourSet(productId);
    m_externalMaps.erase(m_externalMaps.find(productId));
}
