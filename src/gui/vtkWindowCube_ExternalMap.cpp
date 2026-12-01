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
// Its contours can lie over the slice and over the other maps' panes: one
// ContourLayer per view, the same layer the image viewer's Load Contour from
// FITS and the slice's own contours use.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "ContourSettingsPanel.h"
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
#include <QDialog>
#include <QFutureWatcher>
#include <QMenu>
#include <QMenuBar>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QVBoxLayout>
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
    out.coverage = reprojected.finiteFraction;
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
            u"spectrum, a PV path drawn on it cuts the cube, and its contours can lie over "
            u"the slice and the other maps."_s);
    m_actAddExternalMap->setStatusTip(m_actAddExternalMap->toolTip());
    QObject::connect(m_actAddExternalMap, &QAction::triggered, this,
                     [this]() { this->addExternalMapsFromPicker(); });

    m_externalMapMenu = menu->addMenu(u"Contours of Added Maps"_s);
    // Rebuilt each time it opens: the maps come and go, and a row's own menu
    // can switch the contours too. Never while one of its entries is running.
    QObject::connect(m_externalMapMenu, &QMenu::aboutToShow, this,
                     [this]() { this->refreshExternalMapMenu(); });
    this->refreshExternalMapMenu();
}

void vtkWindowCube::addExternalMapsFromPicker()
{
    if (this->remoteDatasetId.isEmpty() || !this->remoteHasCelestialAxes()) {
        this->statusBar()->showMessage(
                u"Add 2-D Map needs a cube with a celestial WCS open on the backend."_s, 7000);
        return;
    }
    // On the heap and watched: the window can close while the picker is open,
    // and Qt then deletes its children.
    QPointer<vtkWindowCube> self(this);
    QPointer<RemoteFileBrowserDialog> dialog(
            new RemoteFileBrowserDialog(this->remoteBackendUrl, this->remoteBackendToken, this));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setPurpose(u"Add 2-D Map to Session"_s);
    dialog->setFileTypes({ visivo::FileType::Fits }, visivo::FileType::Fits, u"image-layer"_s);
    dialog->setAllowMultiple(true);
    const bool accepted = dialog->exec() == QDialog::Accepted;
    if (!self || !dialog || !accepted)
        return;
    const QStringList paths = dialog->selectedFilePaths();   // before the dialog is gone
    for (const QString &path : paths)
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
        this->registerExternalMap(result.record, result.image, result.unit, note, result.coverage);
    });
    watcher->setFuture(QtConcurrent::run(&loadOntoCube, this->remoteBackendUrl,
                                         this->remoteBackendToken, this->remoteSessionId,
                                         this->filepath, this->remoteDatasetId,
                                         this->remoteDatasetWidth, this->remoteDatasetHeight,
                                         path));
}

void vtkWindowCube::registerExternalMap(const ext::Record &record, vtkImageData *image,
                                        const QString &unit, const QString &note, double coverage)
{
    const QString key = ext::productKey(record.path);
    const QString id = this->scopedProductId(key);
    const bool again = m_externalMaps.contains(id);

    ExternalMap &em = m_externalMaps[id];
    em.record = record;
    em.image = image;
    em.placed.clear();   // layers made again on the new pixels, by refreshExternalContours()
    if (!again) {
        // Radio contours are multiples of the noise, other images' are
        // logarithmic between percentiles: the image viewer's rule for a file
        // loaded as contours (ContourSettings.h). One colour per map.
        em.style = vc::defaultSettings(ContourLayer::statsOf(image), vc::isRadioUnit(unit),
                                       &em.styleNote);
        em.style.colourMode = vc::ColourMode::Single;
        em.style.colour = contourColour(int(m_externalMaps.size()) - 1);
    }

    QVariantMap params = ext::toParams(record);
    if (!unit.isEmpty())
        params.insert(u"Unit"_s, unit);
    params.insert(u"Grid"_s, u"%1 x %2 (the cube's)"_s.arg(this->remoteDatasetWidth)
                                      .arg(this->remoteDatasetHeight));
    if (coverage >= 0.0)
        params.insert(u"Covers"_s, u"%1% of the cube's field"_s.arg(coverage * 100.0, 0, 'f', 1));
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
    if (!note.isEmpty())
        this->statusBar()->showMessage(note, 8000);
}

void vtkWindowCube::setExternalContours(const QString &productId, bool on)
{
    auto it = m_externalMaps.find(productId);
    if (it == m_externalMaps.end() || it->contoursOn == on)
        return;
    it->contoursOn = on;
    this->refreshExternalContours(/*renderNow=*/true);
    if (on && !it->styleNote.isEmpty())
        this->statusBar()->showMessage(
                it->styleNote.left(1).toUpper() + it->styleNote.mid(1), 8000);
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
                made.layer->setSettings(em.style);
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

        // The slice's world is the cube's pixels, which the map has. A slice
        // that wears this very map as its background would show it over itself.
        const bool onSlice = em.contoursOn && id != m_sliceBackdropProductId;
        sliceChanged |= place(-1, sliceRen, onSlice, ext::Affine{});

        for (int i = 0; i < 4; ++i) {
            Pane2DView *pv = m_paneViews[i];
            if (!pv || !pv->renderer())
                continue;
            // Only the maps the regions can be drawn on (a moment, a line width,
            // another added map): they are on the cube's sky grid, so the
            // contours land on the same pixels. Not on the map's own pane.
            const bool show = em.contoursOn && this->isRegionMapPane(i)
                    && m_slots[i].view.productId != id;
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

void vtkWindowCube::editExternalContourStyle(const QString &productId)
{
    auto it = m_externalMaps.find(productId);
    if (it == m_externalMaps.end())
        return;
    if (it->styleDialog) {
        it->styleDialog->show();
        it->styleDialog->raise();
        return;
    }
    auto *dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(u"Contours of %1"_s.arg(it->record.label));
    auto *layout = new QVBoxLayout(dialog);
    auto *panel = new ContourSettingsPanel(dialog);
    layout->addWidget(panel);
    panel->setSettings(it->style);
    it->styleDialog = dialog;

    // The levels are applied to every view the map is drawn in. The panel is the
    // source of truth, as in the slice's own contours.
    const auto apply = [this, productId, panel](bool estimate) {
        auto map = m_externalMaps.find(productId);
        if (map == m_externalMaps.end())
            return;
        vc::Settings s = panel->settings();
        if ((estimate || (s.levelMode == vc::LevelMode::Sigma && !(s.sigma > 0.0)))
            && map->image) {
            const double sigma = ContourLayer::noiseOf(map->image);
            if (sigma > 0.0)
                s.sigma = sigma;
            panel->setSettings(s);
        }
        map->style = s;
        QString problem;
        for (auto &placed : map->placed) {
            const QString said = placed.second.layer->setSettings(s);
            if (problem.isEmpty())
                problem = said;
        }
        panel->setProblem(problem);
        this->refreshExternalContours(/*renderNow=*/true);
    };
    QObject::connect(panel, &ContourSettingsPanel::changed, dialog,
                     [apply]() { apply(false); });
    QObject::connect(panel, &ContourSettingsPanel::estimateRequested, dialog,
                     [apply]() { apply(true); });
    // Showing the panel is asking for the contours: they appear as it opens.
    this->setExternalContours(productId, true);
    dialog->show();
}

void vtkWindowCube::refreshExternalMapMenu()
{
    if (!m_externalMapMenu)
        return;
    m_externalMapMenu->clear();
    QList<QString> ids = m_externalMaps.keys();
    std::sort(ids.begin(), ids.end(), [this](const QString &a, const QString &b) {
        return m_externalMaps[a].record.label < m_externalMaps[b].record.label;
    });
    for (const QString &id : std::as_const(ids)) {
        const ExternalMap &em = m_externalMaps[id];
        QMenu *map = m_externalMapMenu->addMenu(em.record.label);
        QAction *show = map->addAction(u"Show Contours"_s);
        show->setCheckable(true);
        show->setChecked(em.contoursOn);
        show->setToolTip(u"Draw this map's contours over the slice and over the maps that "
                         u"share the cube's sky grid."_s);
        QObject::connect(show, &QAction::triggered, this,
                         [this, id](bool on) { this->setExternalContours(id, on); });
        QObject::connect(map->addAction(u"Levels and Colour…"_s), &QAction::triggered, this,
                         [this, id]() { this->editExternalContourStyle(id); });
    }
    if (ids.isEmpty()) {
        QAction *none = m_externalMapMenu->addAction(u"No map added yet"_s);
        none->setEnabled(false);
    }
}

void vtkWindowCube::appendExternalMapActions(QMenu &menu, const QString &productId)
{
    const auto it = m_externalMaps.constFind(productId);
    if (it == m_externalMaps.constEnd())
        return;
    menu.addSeparator();
    QAction *show = menu.addAction(u"Contours over the Slice and the Other Maps"_s);
    show->setCheckable(true);
    show->setChecked(it->contoursOn);
    QObject::connect(show, &QAction::triggered, this,
                     [this, productId](bool on) { this->setExternalContours(productId, on); });
    QObject::connect(menu.addAction(u"Contour Levels and Colour…"_s), &QAction::triggered, this,
                     [this, productId]() { this->editExternalContourStyle(productId); });
}

void vtkWindowCube::dropExternalMap(const QString &productId)
{
    auto it = m_externalMaps.find(productId);
    if (it == m_externalMaps.end())
        return;
    if (it->styleDialog)
        it->styleDialog->close();
    // The layers take their actors off the views with them; the views redraw
    // without the lines.
    it->contoursOn = false;
    this->refreshExternalContours(/*renderNow=*/true);
    m_externalMaps.erase(it);
}
