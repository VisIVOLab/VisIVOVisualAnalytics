// The overlays of the image viewer as rows of Session Data (issue #861) —
// partial class of vtkWindowImage.
//
// A catalogue and each set of contours are drawn over the image and used to be
// reachable only from menus and the Inspector. They are rows now, like layers:
// a check box to show or hide, a swatch, a colour and Remove in the menu and on
// the Delete key. The window's own state stays the source of truth (the
// catalogue's QActions, the contour sets); this file writes it into the tree
// (OverlayTreeRows.h, SessionDataTree::setOverlays) and turns the tree's
// gestures back into the same calls the menus make, so there is one path.

#include "vtkWindowImage.h"

#include "ContourSettings.h"
#include "ContourSettingsPanel.h"
#include "ContourToolBlock.h"
#include "LayerListModel.h"   // src/, not src/gui/
#include "OverlayTreeRows.h"
#include "SessionDataTree.h"
#include "WorkspaceChrome.h"
#include "ui_vtkWindowImage.h"

#include <QAction>
#include "ColourSheet.h"
#include <QDockWidget>   // WorkspaceChrome.h holds a QPointer to one
#include <QMenu>
#include <QPointer>
#include <QStatusBar>

#include <vtkProperty.h>
#include <vtkRenderWindow.h>

#include <algorithm>

using namespace Qt::StringLiterals;
namespace vc = visivo::contours;
namespace vo = visivo::overlays;

namespace {
/// The colour of a set's lines when it has one for all of them.
QString singleColour(const vc::Settings &s)
{
    return s.colourMode == vc::ColourMode::Single ? s.colour : QString();
}
}   // namespace

void vtkWindowImage::setupSessionOverlays()
{
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                    : nullptr;
    if (!tree)
        return;
    tree->setProvenanceFollowsRegions(true);   // Provenance follows the selected region
    connect(tree, &SessionDataTree::overlayVisibilityRequested, this,
            &vtkWindowImage::setOverlaysVisible);
    connect(tree, &SessionDataTree::overlayContextMenuRequested, this,
            &vtkWindowImage::showOverlayMenu);
    connect(tree, &SessionDataTree::overlayActivated, this, &vtkWindowImage::activateOverlay);
    // The catalogue row the user selects is the overlay the table and the Tools entries act on.
    connect(tree, &SessionDataTree::overlaySelected, this, [this](const QString &key) {
        if (const CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(key);
            layer && layer->id != this->m_activeCatalogueId)
            this->setActiveCatalogue(layer->id);
        // A ruler or angle picked in Session Data takes the selection from the region: Delete
        // acts on the region first, so one left selected would be removed instead (#947).
        const int measId = visivo::meas::idOfKey(key);
        if (measId > 0 && this->m_measurements.find(measId) && this->m_regions.selectedId() != -1) {
            this->m_regions.select(-1);
            this->onRegionListChanged();
        }
    });
    // After the key event, as the tree sends it: removing a row rewrites the rows.
    connect(tree, &SessionDataTree::overlayRemoveRequested, this, &vtkWindowImage::removeOverlays);
    this->refreshOverlayRows();
}

void vtkWindowImage::refreshOverlayRows()
{
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                    : nullptr;
    if (!tree)
        return;
    vo::OverlayTreeView view;

    // One row per catalogue overlay (#889), each with its own name, colour and visibility.
    for (const auto &layer : this->m_catalogueLayers) {
        // Counted in sources, hidden or not: the bands of a VLKB source are one.
        view.rows.push_back(vo::catalogueRow(layer->id, layer->name, layer->sourceTotal(),
                                             layer->visible, layer->effectiveColour().name(),
                                             layer->perBand(), layer->hiddenSources()));
    }

    // The image's own contours, once started, then the sets of layers and files.
    if (this->m_contoursStarted && this->m_contourLayer && this->m_contourLayer->hasInput()) {
        const QString name = this->layers
                ? this->layers->data(this->layers->index(this->layers->getMasterIndex(), 0),
                                     Qt::DisplayRole).toString()
                : QString();
        view.rows.push_back(vo::contourRow(
                vo::ownContoursKey(), name.isEmpty() ? u"this image"_s : name, this->m_contoursVisible,
                singleColour(this->m_contourLayer->settings())));
    }
    for (const auto &ext : std::as_const(this->m_externalContourLayers)) {
        if (!ext.layer)
            continue;
        view.rows.push_back(vo::contourRow(vo::contourSetKey(ext.layer.get()), ext.label,
                                           ext.layer->visible(), singleColour(ext.layer->settings())));
    }
    // Rulers and angles that stay on the image (#884), then the notes and arrows (#891).
    for (const auto &m : this->m_measurements.items())
        view.rows.push_back(vo::measurementRow(m));
    for (const auto &a : std::as_const(this->m_annotations))
        view.rows.push_back(vo::annotationRow(a.id, a.type == Annotation::Arrow, a.number, a.text,
                                              a.visible, m_annotationsVisible,
                                              a.style.look.color));
    tree->setOverlays(view);
}

vc::Target vtkWindowImage::contourTargetOfKey(const QString &key) const
{
    vc::Target t;
    if (key == vo::ownContoursKey()) {
        t.master = true;
        t.hasSet = this->m_contoursStarted && this->m_contourLayer && this->m_contourLayer->hasInput();
        t.visible = this->m_contoursVisible;
        t.name = this->layers
                ? this->layers->data(this->layers->index(this->layers->getMasterIndex(), 0),
                                     Qt::DisplayRole).toString()
                : QString();
        return t;
    }
    for (int i = 0; i < this->m_externalContourLayers.size(); ++i) {
        const auto &ext = this->m_externalContourLayers.at(i);
        if (ext.layer && vo::contourSetKey(ext.layer.get()) == key) {
            t.setIndex = i;
            t.hasSet = true;
            t.visible = ext.layer->visible();
            t.name = ext.label;
            return t;
        }
    }
    return t;   // hasSet false: it was removed meanwhile
}

void vtkWindowImage::setOverlaysVisible(const QStringList &keys, bool visible)
{
    QList<int> measurements, annotations;
    for (const QString &key : keys) {
        if (vo::kindOfKey(key) == vo::Kind::Measurement) {
            measurements << visivo::meas::idOfKey(key);
            continue;
        }
        if (vo::kindOfKey(key) == vo::Kind::Annotation) {
            annotations << vo::annotationIdOfKey(key);
            continue;
        }
        if (vo::kindOfKey(key) == vo::Kind::Catalogue) {
            // The overlay owns it: the menu, the OVERLAYS block and this row follow it.
            if (CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(key);
                layer && layer->visible != visible)
                this->setCatalogueLayerVisible(*layer, visible);
            continue;
        }
        const vc::Target t = this->contourTargetOfKey(key);
        if (!t.hasSet)
            continue;
        if (t.master) {
            // The image's own contours are the Tools entry's state.
            if (this->m_actToggleContours)
                this->m_actToggleContours->setChecked(visible);
            else
                this->setContoursVisible(visible);
        } else if (t.setIndex >= 0 && t.setIndex < this->m_externalContourLayers.size()) {
            this->m_externalContourLayers.at(t.setIndex).layer->setVisible(visible);
        }
    }
    if (!measurements.isEmpty())
        this->setMeasurementsVisible(measurements, visible);
    // With the Annotations switch off a tick changes nothing on the image; it is ignored, and
    // the rows written below show them unticked again.
    if (!annotations.isEmpty() && m_annotationsVisible)
        this->setAnnotationRowsVisible(annotations, visible);
    this->refreshContourTargets();   // also rewrites the rows
    this->refreshOverlaysBlock();
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::chooseOverlayColour(const QString &key)
{
    QColor initial;
    if (vo::kindOfKey(key) == vo::Kind::Catalogue) {
        const CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(key);
        if (!layer)
            return;
        initial = layer->effectiveColour();
    } else {
        const vc::Target t = this->contourTargetOfKey(key);
        const ContourLayer *layer = t.master
                ? this->m_contourLayer.get()
                : (t.setIndex >= 0 && t.setIndex < this->m_externalContourLayers.size()
                           ? this->m_externalContourLayers.at(t.setIndex).layer.get()
                           : nullptr);
        if (!layer)
            return;
        initial = QColor(layer->settings().colour);
        if (!initial.isValid())
            initial = QColor(255, 102, 51);
    }
    // The dialog runs its own event loop: the overlay may be removed meanwhile, so
    // it is looked up again below by its key.
    const QPointer<vtkWindowImage> self(this);
    const QColor chosen = this->askOverlayColour(initial, u"Overlay Colour"_s);
    if (!self || !chosen.isValid())
        return;
    if (vo::kindOfKey(key) == vo::Kind::Catalogue) {
        if (CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(key))
            this->setCatalogueOverlayColour(*layer, chosen);
        return;
    }
    const vc::Target t = this->contourTargetOfKey(key);
    ContourLayer *layer = t.master
            ? this->m_contourLayer.get()
            : (t.setIndex >= 0 && t.setIndex < this->m_externalContourLayers.size()
                       ? this->m_externalContourLayers.at(t.setIndex).layer.get()
                       : nullptr);
    if (!layer)
        return;
    // One colour for every line: the set goes to the Single colour mode (the panel
    // offers the others), keeping its levels and style.
    vc::Settings s = layer->settings();
    s.colourMode = vc::ColourMode::Single;
    s.colour = chosen.name();
    const QString problem = layer->setSettings(s);
    if (!problem.isEmpty())
        this->statusBar()->showMessage(problem, 6000);
    this->refreshContourTargets();
    this->showEditedContourSet();   // the panel shows the colour mode it has now
    if (ui->vtk->renderWindow())
        ui->vtk->renderWindow()->Render();
}

void vtkWindowImage::removeOverlays(const QStringList &keys)
{
    QList<int> measurements, annotations;
    for (const QString &key : keys) {
        if (vo::kindOfKey(key) == vo::Kind::Measurement) {
            measurements << visivo::meas::idOfKey(key);
            continue;
        }
        if (vo::kindOfKey(key) == vo::Kind::Annotation) {
            annotations << vo::annotationIdOfKey(key);
            continue;
        }
        if (vo::kindOfKey(key) == vo::Kind::Catalogue) {
            // The same removal as Tools: the sources, labels and polylines go, and
            // the arrays are released (removeCatalogueLayer).
            if (const CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(key))
                this->removeCatalogueLayer(layer->id);
            continue;
        }
        // Looked up again for each: the sets move up when another goes.
        const vc::Target t = this->contourTargetOfKey(key);
        if (t.hasSet)
            this->removeContourSet(t);
    }
    if (!measurements.isEmpty())
        this->removeMeasurements(measurements);   // the actors go with them
    if (!annotations.isEmpty())
        this->removeAnnotations(annotations);
    this->refreshOverlayRows();
}

void vtkWindowImage::showOverlayMenu(const QString &key, const QPoint &globalPos)
{
    SessionDataTree *tree = this->m_workspaceChrome ? this->m_workspaceChrome->sessionTree()
                                                    : nullptr;
    if (!tree)
        return;
    // The right-clicked row, or the rows selected with it.
    QStringList keys = tree->selectedOverlayKeys();
    if (!keys.contains(key))
        keys = QStringList{ key };
    const vo::Kind kind = vo::kindOfKey(key);
    if (kind == vo::Kind::Measurement || kind == vo::Kind::Annotation) {
        this->showMarkMenu(key, keys, globalPos);
        return;
    }
    const bool catalogue = kind == vo::Kind::Catalogue;
    bool shown = false;
    bool labelsOn = false;
    const bool single = keys.size() == 1;
    bool byBand = false;
    if (catalogue) {
        const CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(key);
        if (!layer)
            return;
        shown = layer->visible;
        labelsOn = layer->labels;
        byBand = layer->perBand();
    } else {
        shown = this->contourTargetOfKey(key).visible;
    }

    QMenu menu;
    menu.setToolTipsVisible(true);
    QAction *toggle = menu.addAction(shown ? u"Hide"_s : u"Show"_s);
    // Sources drawn by band have no single colour to pick: the entry takes the user to the
    // band colours (the Inspector's Catalogue overlay block), where each band has its own.
    QAction *colour = menu.addAction(byBand ? u"Band Colours…"_s : u"Colour…"_s);
    colour->setEnabled(single);
    if (byBand)
        colour->setToolTip(u"The sources are coloured by band. Opens the Catalogue overlay block "
                           u"of the Inspector, where each band's colour is changed."_s);
    QAction *labels = nullptr;
    if (catalogue) {
        labels = menu.addAction(u"Show Labels"_s);
        labels->setCheckable(true);
        labels->setChecked(labelsOn);
    }
    QAction *edit = nullptr;
    if (!catalogue && keys.size() == 1)
        edit = menu.addAction(u"Edit Levels…"_s);
    menu.addSeparator();
    QAction *remove = menu.addAction(keys.size() == 1 ? u"Remove"_s : u"Remove %1 Overlays"_s.arg(keys.size()));
    remove->setToolTip(u"Take it off the image and free what it holds. A file on disk is never "
                       u"deleted."_s);

    const QPointer<vtkWindowImage> self(this);
    QAction *chosen = menu.exec(globalPos);
    if (!self || !chosen)
        return;
    if (chosen == toggle)
        this->setOverlaysVisible(keys, !shown);
    else if (chosen == colour) {
        if (byBand)
            this->activateOverlay(key);
        else
            this->chooseOverlayColour(key);
    } else if (labels && chosen == labels) {
        for (const QString &k : keys)
            if (CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(k))
                this->setCatalogueLayerLabels(*layer, !labelsOn);
    } else if (edit && chosen == edit)
        this->activateOverlay(key);
    else if (chosen == remove)
        this->removeOverlays(keys);
}

void vtkWindowImage::showMarkMenu(const QString &key, const QStringList &keys,
                                  const QPoint &globalPos)
{
    // A ruler, an angle, a note or an arrow: hide or show, move (a note or an arrow), remove.
    bool shown = true;
    const int measId = visivo::meas::idOfKey(key);
    const int annotId = vo::annotationIdOfKey(key);
    if (measId > 0) {
        if (const auto *m = this->m_measurements.find(measId))
            shown = m->visible;
    } else {
        for (const Annotation &a : std::as_const(this->m_annotations))
            if (a.id == annotId)
                shown = a.visible;
    }
    QMenu menu;
    menu.setToolTipsVisible(true);
    QAction *toggle = menu.addAction(shown ? u"Hide"_s : u"Show"_s);
    QAction *properties = nullptr;
    QAction *move = nullptr;
    if (measId > 0 && keys.size() == 1) {
        properties = menu.addAction(u"Properties…"_s);
        properties->setToolTip(u"Edit its colour, line, width and the size of its reading, in the "
                               u"Inspector."_s);
    }
    if (annotId > 0 && keys.size() == 1) {
        properties = menu.addAction(u"Properties…"_s);
        properties->setToolTip(u"Edit its text, colour, font, halo and, for an arrow, its width, "
                               u"line and head, in the Inspector."_s);
        move = menu.addAction(u"Move…"_s);
        move->setToolTip(u"Click where it goes now; Esc leaves it where it is."_s);
    }
    menu.addSeparator();
    QAction *remove = menu.addAction(keys.size() == 1 ? u"Remove"_s
                                                      : u"Remove %1 Rows"_s.arg(keys.size()));
    remove->setToolTip(u"Take it off the image."_s);

    const QPointer<vtkWindowImage> self(this);
    QAction *chosen = menu.exec(globalPos);
    if (!self || !chosen)
        return;
    if (chosen == toggle)
        this->setOverlaysVisible(keys, !shown);
    else if (properties && chosen == properties) {
        if (measId > 0)
            this->openMeasurementProperties(measId);
        else
            this->openAnnotationProperties(annotId);
    }
    else if (move && chosen == move)
        this->beginMoveAnnotation(annotId);
    else if (chosen == remove)
        this->removeOverlays(keys);
}

void vtkWindowImage::activateOverlay(const QString &key)
{
    const vo::Kind kind = vo::kindOfKey(key);
    if (kind == vo::Kind::Annotation) {
        this->openAnnotationProperties(vo::annotationIdOfKey(key));   // its words and style (#949)
        return;
    }
    if (kind == vo::Kind::Measurement) {
        this->openMeasurementProperties(visivo::meas::idOfKey(key));   // its colour and line (#964)
        return;
    }
    if (vo::kindOfKey(key) == vo::Kind::Catalogue) {
        // Its settings (labels, bands) are in the Inspector while the overlay is.
        if (const CatalogueOverlayLayer *layer = this->catalogueLayerOfKey(key))
            this->setActiveCatalogue(layer->id);
        this->refreshToolSettingsPanel(/*reveal=*/true);
        return;
    }
    // The panel of contours, standing on this set.
    if (!this->m_contourBlock)
        return;
    const vc::Target t = this->contourTargetOfKey(key);
    if (!t.hasSet)
        return;
    this->refreshContourTargets();
    const auto &targets = this->m_contourBlock->targets();
    for (int i = 0; i < targets.size(); ++i) {
        const vc::Target &candidate = targets.at(i);
        const bool match = t.master ? candidate.master
                                    : (candidate.hasSet && candidate.setIndex == t.setIndex);
        if (match) {
            this->m_contourBlock->setCurrentIndex(i);   // shows its settings
            break;
        }
    }
    if (this->m_contourSettingsBlock)
        this->claimToolSettings(u"Contours"_s, this->m_contourSettingsBlock);
}
